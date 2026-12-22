/* Value numbering inside each block (vault/CONTRACT.md, section 4.3, step
 * 4): local common subexpression elimination of pure instructions and of
 * loads.
 *
 * Pure instructions (constants, addresses, integer and floating
 * arithmetic, comparisons, conversions) are keyed by operation, types,
 * operands (in a fixed order for the commutative integer operations) and
 * immediates; a second instruction with the key of an earlier one in the
 * same block is removed and its uses read the earlier result, which
 * dominates them. Division is included: the second division of the same
 * operands runs only after the first did.
 *
 * Loads. The block keeps a log of what memory is known to hold, newest
 * last: a value stored or loaded at a location (opt.h), a memcpy from one
 * location to another, a range written with unknown contents (memset, a
 * volatile store) and calls (which may write every escaped slot, every
 * symbol and everything reachable through a pointer, but not a slot that
 * does not escape). A non-volatile load walks the log backwards: an entry
 * of the same location, size and type gives its value; a memcpy whose
 * destination contains the load sends the search to the matching place of
 * its source; anything else that may overlap stops the search. A load
 * found this way is removed; one that is not is logged so that the next
 * load of the location reuses it. Volatile accesses are never removed
 * and are never the source of a value: a volatile store only clobbers.
 * The backward walk looks at a bounded number of entries
 * (VN_MEMORY_WINDOW), after which it gives up.
 *
 * Determinism: the table is never iterated and the log is in program
 * order; symbols hash by name. */
#include "opt.h"

#include <string.h>

#define VN_MEMORY_WINDOW 512

typedef struct Key {
    IrOp op;
    IrType type, src_type;
    int a, b;
    int64_t imm, imm2;
    int slot;            /* slot id or -1 */
    IrGlobal *sym;
    unsigned char fbits[16];
} Key;

typedef struct Entry {
    Key key;
    int val;
    unsigned stamp;
} Entry;

typedef struct Table {
    Entry *e;
    size_t cap;   /* power of two */
    size_t used;
    unsigned stamp; /* entries of another stamp are empty */
} Table;

enum { MEM_VAL, MEM_COPY, MEM_CLOBBER, MEM_CALL };

typedef struct MemEntry {
    int kind;
    Loc loc;      /* MEM_COPY: destination */
    int64_t size;
    IrType type;
    int val;
    Loc src;      /* MEM_COPY */
} MemEntry;

typedef struct Vn {
    IrFunc *f;
    IrInst **defs;
    int ndefs;
    unsigned char *escaped;
    int *to;      /* replacements by vreg */
    Table t;
    Vec(MemEntry) mem;
} Vn;

static int is_pure(IrOp op)
{
    switch (op) {
    case IR_CONST: case IR_FCONST: case IR_SLOT_ADDR: case IR_GLOBAL_ADDR:
        return 1;
    default:
        break;
    }
    if (op >= IR_ADD && op <= IR_PADD)
        return 1;
    if (op >= IR_FADD && op <= IR_FABS)
        return 1;
    if (op >= IR_EQ && op <= IR_FGE)
        return 1;
    return op >= IR_SEXT && op <= IR_FTRUNC;
}

static int is_commutative(IrOp op)
{
    switch (op) {
    case IR_ADD: case IR_MUL: case IR_AND: case IR_OR: case IR_XOR: case IR_EQ: case IR_NE:
        return 1;
    default:
        return 0;
    }
}

static void make_key(IrInst *i, Key *k)
{
    memset(k, 0, sizeof *k);
    k->op = i->op;
    k->type = i->type;
    k->src_type = i->src_type;
    k->a = i->a;
    k->b = i->b;
    if (is_commutative(i->op) && k->a > k->b) {
        k->a = i->b;
        k->b = i->a;
    }
    k->imm = i->imm;
    k->imm2 = i->imm2;
    k->slot = i->op == IR_SLOT_ADDR ? i->slot->id : -1;
    k->sym = i->op == IR_GLOBAL_ADDR ? i->sym : NULL;
    if (i->op == IR_FCONST)
        ir_encode_float(k->fbits, i->type, i->fimm);
}

static int key_equal(const Key *x, const Key *y)
{
    return x->op == y->op && x->type == y->type && x->src_type == y->src_type &&
           x->a == y->a && x->b == y->b && x->imm == y->imm && x->imm2 == y->imm2 &&
           x->slot == y->slot && x->sym == y->sym &&
           memcmp(x->fbits, y->fbits, sizeof x->fbits) == 0;
}

static uint64_t mix(uint64_t h, uint64_t x)
{
    h ^= x + 0x9e3779b97f4a7c15u + (h << 6) + (h >> 2);
    return h;
}

static uint64_t key_hash(const Key *k)
{
    uint64_t h = (uint64_t)k->op;
    h = mix(h, (uint64_t)k->type);
    h = mix(h, (uint64_t)k->src_type);
    h = mix(h, (uint64_t)(uint32_t)k->a);
    h = mix(h, (uint64_t)(uint32_t)k->b);
    h = mix(h, (uint64_t)k->imm);
    h = mix(h, (uint64_t)k->imm2);
    h = mix(h, (uint64_t)(uint32_t)k->slot);
    if (k->sym)
        for (const char *s = k->sym->name; *s; s++)
            h = mix(h, (unsigned char)*s);
    for (int j = 0; j < 16; j++)
        h = mix(h, k->fbits[j]);
    return h;
}

static void table_reset(Table *t)
{
    t->stamp++;
    t->used = 0;
}

static void table_grow(Table *t)
{
    size_t old_cap = t->cap;
    Entry *old = t->e;
    t->cap = old_cap ? old_cap * 2 : 64;
    t->e = xcalloc(t->cap, sizeof(Entry));
    t->used = 0;
    for (size_t k = 0; k < old_cap; k++) {
        if (old[k].stamp != t->stamp)
            continue;
        size_t j = key_hash(&old[k].key) & (t->cap - 1);
        while (t->e[j].stamp == t->stamp)
            j = (j + 1) & (t->cap - 1);
        t->e[j] = old[k];
        t->used++;
    }
    free(old);
}

/* The value of an earlier instruction with key k, or 0 after recording
 * val for it. */
static int table_find_or_add(Table *t, const Key *k, int val)
{
    if ((t->used + 1) * 2 > t->cap)
        table_grow(t);
    size_t j = key_hash(k) & (t->cap - 1);
    while (t->e[j].stamp == t->stamp) {
        if (key_equal(&t->e[j].key, k))
            return t->e[j].val;
        j = (j + 1) & (t->cap - 1);
    }
    t->e[j].key = *k;
    t->e[j].val = val;
    t->e[j].stamp = t->stamp;
    t->used++;
    return 0;
}

/* ---- replacements ---- */

static int resolve(Vn *V, int v)
{
    while (v > 0 && v < V->ndefs && V->to[v])
        v = V->to[v];
    return v;
}

static void resolve_use(int *use, void *ctx)
{
    *use = resolve(ctx, *use);
}

/* ---- memory ---- */

static void log_mem(Vn *V, int kind, Loc loc, int64_t size, IrType type, int val)
{
    MemEntry m;
    memset(&m, 0, sizeof m);
    m.kind = kind;
    m.loc = loc;
    m.size = size;
    m.type = type;
    m.val = val;
    vec_push(&V->mem, m);
}

static int same_loc(const Loc *a, const Loc *b)
{
    return opt_same_base(a, b) && a->off == b->off;
}

/* The value the memory at q (size bytes, of type t) is known to hold, or
 * 0. */
static int known_value(Vn *V, Loc q, int64_t size, IrType t)
{
    size_t stop = V->mem.len > VN_MEMORY_WINDOW ? V->mem.len - VN_MEMORY_WINDOW : 0;
    for (size_t k = V->mem.len; k-- > stop;) {
        MemEntry *m = &V->mem.data[k];
        switch (m->kind) {
        case MEM_VAL:
            if (same_loc(&m->loc, &q) && m->size == size && m->type == t)
                return m->val;
            if (opt_may_alias(&m->loc, m->size, &q, size, V->escaped))
                return 0;
            break;
        case MEM_COPY:
            if (!opt_may_alias(&m->loc, m->size, &q, size, V->escaped))
                break;
            if (!opt_contains(&m->loc, m->size, &q, size))
                return 0;
            {
                int64_t delta = q.off - m->loc.off;
                q = m->src;
                q.off += delta;
            }
            break;
        case MEM_CLOBBER:
            if (opt_may_alias(&m->loc, m->size, &q, size, V->escaped))
                return 0;
            break;
        case MEM_CALL:
            if (q.kind == LOC_SLOT && !V->escaped[q.slot])
                break;
            return 0;
        }
    }
    return 0;
}

static Loc loc_of(Vn *V, int addr)
{
    return opt_loc(V->defs, V->ndefs, addr);
}

/* Updates the log for i; returns whether i was removed. */
static int memory_inst(Vn *V, IrBlock *b, IrInst *i)
{
    switch (i->op) {
    case IR_LOAD: {
        if (i->vol)
            return 0;
        Loc l = loc_of(V, i->a);
        int64_t size = ir_type_size(i->type);
        int v = known_value(V, l, size, i->type);
        if (v && V->f->vreg_types[v] == i->type) {
            V->to[i->dst] = v;
            opt_unlink(b, i);
            return 1;
        }
        log_mem(V, MEM_VAL, l, size, i->type, i->dst);
        return 0;
    }
    case IR_STORE: {
        Loc l = loc_of(V, i->a);
        int64_t size = ir_type_size(i->type);
        if (i->vol)
            log_mem(V, MEM_CLOBBER, l, size, i->type, 0);
        else
            log_mem(V, MEM_VAL, l, size, i->type, i->b);
        return 0;
    }
    case IR_MEMCPY: {
        Loc d = loc_of(V, i->a);
        if (i->vol) {
            log_mem(V, MEM_CLOBBER, d, i->imm, IT_VOID, 0);
            return 0;
        }
        log_mem(V, MEM_COPY, d, i->imm, IT_VOID, 0);
        vec_last(&V->mem).src = loc_of(V, i->b);
        return 0;
    }
    case IR_MEMSET:
        log_mem(V, MEM_CLOBBER, loc_of(V, i->a), i->imm, IT_VOID, 0);
        return 0;
    case IR_CALL: case IR_VA_START: case IR_VA_ARG: case IR_VA_COPY: case IR_SP_RESTORE:
        log_mem(V, MEM_CALL, loc_of(V, 0), 0, IT_VOID, 0);
        return 0;
    default:
        return 0;
    }
}

int opt_value_number(IrFunc *f)
{
    if (!f->is_ssa)
        internal_error("function '%s': value numbering outside SSA", f->sym->name);
    Vn V;
    memset(&V, 0, sizeof V);
    V.f = f;
    V.defs = opt_defs(f);
    V.ndefs = f->nvregs;
    V.escaped = opt_escaped_slots(f, V.defs, V.ndefs);
    V.to = arena_alloc(&fn_arena, sizeof(int) * (size_t)(f->nvregs + 1));
    int changed = 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        table_reset(&V.t);
        V.mem.len = 0;
        IrInst *next;
        for (IrInst *i = b->first; i; i = next) {
            next = i->next;
            ir_map_uses(i, resolve_use, &V);
            if (memory_inst(&V, b, i)) {
                changed = 1;
                continue;
            }
            if (!i->dst || !is_pure(i->op))
                continue;
            Key k;
            make_key(i, &k);
            int old = table_find_or_add(&V.t, &k, i->dst);
            if (old && old != i->dst && f->vreg_types[old] == f->vreg_types[i->dst]) {
                V.to[i->dst] = old;
                opt_unlink(b, i);
                changed = 1;
            }
        }
    }
    if (changed)
        for (IrBlock *b = f->blocks; b; b = b->next)
            for (IrInst *i = b->first; i; i = i->next)
                ir_map_uses(i, resolve_use, &V);
    free(V.t.e);
    vec_free(&V.mem);
    return changed;
}
