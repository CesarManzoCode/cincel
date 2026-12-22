/* Dead store elimination (vault/CONTRACT.md, section 4.3, step 5): a
 * non-volatile store, memset or memcpy is removed when what it writes can
 * never be read: on every path from it, the bytes are overwritten before
 * any access that may read them, or the function returns first and they
 * belong to a slot (whose lifetime ends with the function).
 *
 * The locations are those of opt.h. Each distinct (base, offset, size)
 * written by a removable instruction is an element; a backward data flow
 * analysis computes, before and after each instruction, the set of
 * elements that are dead in that sense (a must analysis: the meet over
 * successors is the intersection, and it starts from the full set so that
 * loops reach the greatest fixed point). Going backwards:
 *  - a store, memset or memcpy adds every element it covers entirely;
 *  - a load or the source of a memcpy removes every element it may
 *    overlap (volatile accesses included);
 *  - a call or va_list work removes every element except those of slots
 *    that do not escape;
 *  - a return leaves exactly the elements of slots, minus what an
 *    aggregate return reads; IR_UNREACHABLE leaves every element.
 * A write whose own element is in the set right after it is removed.
 *
 * Calculations left without uses are removed by ssa_dce afterwards. When
 * a function has more than DSE_MAX_ELEMS elements, or the bit sets would
 * need more than DSE_MAX_WORDS words, the analysis is done inside each
 * block only (every set starts empty at a jump), which is still sound.
 *
 * Determinism: elements and bases are numbered in program order, blocks
 * are visited in layout order. */
#include "opt.h"

#include <string.h>

#define DSE_MAX_ELEMS 8192
#define DSE_MAX_WORDS ((size_t)1 << 21)
#define READ_ALL ((int64_t)1 << 60)

typedef Vec(int) IntVec;

typedef struct Base {
    Loc loc;            /* off 0 */
    int survives_calls; /* a slot that does not escape */
    int is_slot;
    IntVec elems;
} Base;

typedef struct Elem {
    int base;
    int64_t off, size;
} Elem;

typedef struct Dse {
    IrFunc *f;
    IrInst **defs;
    int ndefs;
    unsigned char *escaped;
    Vec(Base) bases;
    Vec(Elem) elems;
    size_t words;
} Dse;

static int find_base(Dse *D, const Loc *l, int add)
{
    for (size_t k = 0; k < D->bases.len; k++)
        if (opt_same_base(&D->bases.data[k].loc, l))
            return (int)k;
    if (!add)
        return -1;
    Base b;
    memset(&b, 0, sizeof b);
    b.loc = *l;
    b.loc.off = 0;
    b.is_slot = l->kind == LOC_SLOT;
    b.survives_calls = b.is_slot && !D->escaped[l->slot];
    vec_push(&D->bases, b);
    return (int)D->bases.len - 1;
}

static int find_elem(Dse *D, const Loc *l, int64_t size, int add)
{
    int bi = find_base(D, l, add);
    if (bi < 0)
        return -1;
    Base *b = &D->bases.data[bi];
    for (size_t k = 0; k < b->elems.len; k++) {
        Elem *e = &D->elems.data[b->elems.data[k]];
        if (e->off == l->off && e->size == size)
            return b->elems.data[k];
    }
    if (!add)
        return -1;
    Elem e = {bi, l->off, size};
    vec_push(&D->elems, e);
    int id = (int)D->elems.len - 1;
    vec_push(&D->bases.data[bi].elems, id);
    return id;
}

/* The location and size a removable write covers; 0 if i is not one. */
static int write_of(Dse *D, IrInst *i, Loc *l, int64_t *size)
{
    switch (i->op) {
    case IR_STORE:
        if (i->vol)
            return 0;
        *size = ir_type_size(i->type);
        break;
    case IR_MEMSET: case IR_MEMCPY:
        if (i->vol || i->imm <= 0)
            return 0;
        *size = i->imm;
        break;
    default:
        return 0;
    }
    *l = opt_loc(D->defs, D->ndefs, i->a);
    return 1;
}

/* ---- bit sets ---- */

static void set_bit(uint64_t *s, int k)
{
    s[k >> 6] |= (uint64_t)1 << (k & 63);
}

static void clear_bit(uint64_t *s, int k)
{
    s[k >> 6] &= ~((uint64_t)1 << (k & 63));
}

static int test_bit(const uint64_t *s, int k)
{
    return (int)((s[k >> 6] >> (k & 63)) & 1);
}

static void set_all(Dse *D, uint64_t *s)
{
    memset(s, 0, sizeof(uint64_t) * D->words);
    for (size_t k = 0; k < D->elems.len; k++)
        set_bit(s, (int)k);
}

/* ---- transfer ---- */

static void gen(Dse *D, uint64_t *s, const Loc *l, int64_t size)
{
    int bi = find_base(D, l, 0);
    if (bi < 0)
        return;
    Base *b = &D->bases.data[bi];
    for (size_t k = 0; k < b->elems.len; k++) {
        Elem *e = &D->elems.data[b->elems.data[k]];
        if (e->off >= l->off && e->off + e->size <= l->off + size)
            set_bit(s, b->elems.data[k]);
    }
}

static void read_mem(Dse *D, uint64_t *s, const Loc *l, int64_t size)
{
    for (size_t bi = 0; bi < D->bases.len; bi++) {
        Base *b = &D->bases.data[bi];
        if (opt_same_base(&b->loc, l)) {
            for (size_t k = 0; k < b->elems.len; k++) {
                Elem *e = &D->elems.data[b->elems.data[k]];
                if (e->off < l->off + size && l->off < e->off + e->size)
                    clear_bit(s, b->elems.data[k]);
            }
            continue;
        }
        if (!opt_may_alias(&b->loc, READ_ALL, l, READ_ALL, D->escaped))
            continue;
        for (size_t k = 0; k < b->elems.len; k++)
            clear_bit(s, b->elems.data[k]);
    }
}

static void call_clobber(Dse *D, uint64_t *s)
{
    for (size_t bi = 0; bi < D->bases.len; bi++) {
        Base *b = &D->bases.data[bi];
        if (b->survives_calls)
            continue;
        for (size_t k = 0; k < b->elems.len; k++)
            clear_bit(s, b->elems.data[k]);
    }
}

static void at_return(Dse *D, uint64_t *s)
{
    memset(s, 0, sizeof(uint64_t) * D->words);
    for (size_t bi = 0; bi < D->bases.len; bi++) {
        Base *b = &D->bases.data[bi];
        if (!b->is_slot)
            continue;
        for (size_t k = 0; k < b->elems.len; k++)
            set_bit(s, b->elems.data[k]);
    }
}

/* Moves s from after i to before it; returns whether i is a removable
 * write that is dead (its element is in the set after it). */
static int transfer(Dse *D, IrInst *i, uint64_t *s)
{
    Loc l = {0};
    int64_t size = 0;
    int dead = 0;
    switch (i->op) {
    case IR_RET:
        at_return(D, s);
        if (i->a && (i->ctype || D->f->ret_mem)) {
            l = opt_loc(D->defs, D->ndefs, i->a);
            read_mem(D, s, &l, READ_ALL);
        }
        return 0;
    case IR_UNREACHABLE:
        set_all(D, s);
        return 0;
    case IR_LOAD:
        l = opt_loc(D->defs, D->ndefs, i->a);
        read_mem(D, s, &l, ir_type_size(i->type));
        return 0;
    case IR_STORE: case IR_MEMSET: case IR_MEMCPY:
        if (write_of(D, i, &l, &size)) {
            int e = find_elem(D, &l, size, 0);
            dead = e >= 0 && test_bit(s, e);
            gen(D, s, &l, size);
        }
        if (i->op == IR_MEMCPY) {
            Loc src = opt_loc(D->defs, D->ndefs, i->b);
            read_mem(D, s, &src, i->imm > 0 ? i->imm : READ_ALL);
        }
        return dead;
    case IR_CALL: case IR_VA_START: case IR_VA_ARG: case IR_VA_COPY:
        call_clobber(D, s);
        return 0;
    default:
        return 0;
    }
}

/* The set after the last instruction of b: the meet of the sets at the
 * start of its successors (in: by block id), or empty when the analysis
 * stays inside blocks. */
static void out_of(Dse *D, IrBlock *b, uint64_t *s, const uint64_t *in)
{
    if (!in) {
        memset(s, 0, sizeof(uint64_t) * D->words);
        return;
    }
    int m = ir_successors(b, NULL, 0);
    IrBlock **succ = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(m + 1));
    ir_successors(b, succ, m);
    set_all(D, s);
    for (int k = 0; k < m; k++)
        for (size_t w = 0; w < D->words; w++)
            s[w] &= in[(size_t)succ[k]->id * D->words + w];
}

static int remove_dead(Dse *D, IrBlock **block, int nb)
{
    D->words = (D->elems.len + 63) / 64;
    int global = D->elems.len < DSE_MAX_ELEMS && D->words * (size_t)nb <= DSE_MAX_WORDS;
    uint64_t *in = NULL;
    uint64_t *s = xcalloc(D->words, sizeof(uint64_t));
    if (global) {
        in = xmalloc(sizeof(uint64_t) * D->words * (size_t)nb);
        for (int id = 0; id < nb; id++)
            set_all(D, in + (size_t)id * D->words);
        for (int again = 1; again;) {
            again = 0;
            for (int id = nb - 1; id >= 0; id--) {
                IrBlock *b = block[id];
                out_of(D, b, s, in);
                for (IrInst *i = b->last; i; i = i->prev)
                    transfer(D, i, s);
                uint64_t *dst = in + (size_t)id * D->words;
                if (memcmp(dst, s, sizeof(uint64_t) * D->words)) {
                    memcpy(dst, s, sizeof(uint64_t) * D->words);
                    again = 1;
                }
            }
        }
    }
    int changed = 0;
    for (int id = 0; id < nb; id++) {
        IrBlock *b = block[id];
        out_of(D, b, s, in);
        IrInst *prev;
        for (IrInst *i = b->last; i; i = prev) {
            prev = i->prev;
            if (transfer(D, i, s)) {
                opt_unlink(b, i);
                changed = 1;
            }
        }
    }
    free(in);
    free(s);
    return changed;
}

int opt_dead_stores(IrFunc *f)
{
    if (!f->is_ssa)
        internal_error("function '%s': dead store elimination outside SSA", f->sym->name);
    Dse D;
    memset(&D, 0, sizeof D);
    D.f = f;
    D.defs = opt_defs(f);
    D.ndefs = f->nvregs;
    D.escaped = opt_escaped_slots(f, D.defs, D.ndefs);
    int nb = 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        b->id = nb++;
        for (IrInst *i = b->first; i; i = i->next) {
            Loc l = {0};
            int64_t size = 0;
            if (write_of(&D, i, &l, &size) && D.elems.len < DSE_MAX_ELEMS)
                find_elem(&D, &l, size, 1);
        }
    }
    IrBlock **block = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(nb + 1));
    for (IrBlock *b = f->blocks; b; b = b->next)
        block[b->id] = b;
    int changed = D.elems.len ? remove_dead(&D, block, nb) : 0;
    for (size_t k = 0; k < D.bases.len; k++)
        vec_free(&D.bases.data[k].elems);
    vec_free(&D.bases);
    vec_free(&D.elems);
    return changed;
}
