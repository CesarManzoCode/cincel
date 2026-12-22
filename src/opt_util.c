/* Shared pieces of the IR optimization passes; see opt.h. */
#include "opt.h"

#include <string.h>

void opt_unlink(IrBlock *b, IrInst *i)
{
    if (i->prev)
        i->prev->next = i->next;
    else
        b->first = i->next;
    if (i->next)
        i->next->prev = i->prev;
    else
        b->last = i->prev;
    i->prev = i->next = NULL;
}

void opt_insert_before(IrBlock *b, IrInst *at, IrInst *i)
{
    if (!at) {
        ir_append(b, i);
        return;
    }
    i->next = at;
    i->prev = at->prev;
    if (at->prev)
        at->prev->next = i;
    else
        b->first = i;
    at->prev = i;
}

IrInst **opt_defs(IrFunc *f)
{
    IrInst **def = arena_alloc(&fn_arena, sizeof(IrInst *) * (size_t)(f->nvregs + 1));
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next)
            if (i->dst > 0 && i->dst < f->nvregs)
                def[i->dst] = i;
    return def;
}

void opt_make_const(IrInst *i, IrType t, int64_t imm, long double fimm)
{
    int dst = i->dst;
    IrInst *prev = i->prev, *next = i->next;
    memset(i, 0, sizeof *i);
    i->prev = prev;
    i->next = next;
    i->dst = dst;
    i->type = t;
    if (ir_type_is_float(t)) {
        i->op = IR_FCONST;
        i->fimm = fimm;
    } else {
        i->op = IR_CONST;
        i->imm = ir_wrap(t, imm);
    }
}

int opt_has_side_effect(IrInst *i)
{
    if (ir_is_terminator(i->op))
        return 1;
    switch (i->op) {
    case IR_STORE: case IR_MEMCPY: case IR_MEMSET: case IR_CALL:
    case IR_VA_START: case IR_VA_ARG: case IR_VA_COPY:
    case IR_ALLOCA: case IR_SP_RESTORE:
        return 1;
    case IR_LOAD:
        return i->vol;
    default:
        return 0;
    }
}

/* ---- memory locations ---- */

Loc opt_loc(IrInst **defs, int ndefs, int addr)
{
    Loc l;
    memset(&l, 0, sizeof l);
    int v = addr;
    int64_t off = 0;
    /* The chain is acyclic in SSA; the bound only guards against an
     * unusual input. */
    for (int depth = 0; depth < 256; depth++) {
        IrInst *d = v > 0 && v < ndefs ? defs[v] : NULL;
        if (!d)
            break;
        if (d->op == IR_SLOT_ADDR) {
            l.kind = LOC_SLOT;
            l.slot = d->slot->id;
            l.off = off;
            return l;
        }
        if (d->op == IR_GLOBAL_ADDR) {
            l.kind = LOC_GLOBAL;
            l.sym = d->sym;
            l.off = (int64_t)((uint64_t)off + (uint64_t)d->imm);
            return l;
        }
        if (d->op == IR_COPY) {
            v = d->a;
            continue;
        }
        if (d->op == IR_PADD) {
            IrInst *c = d->b > 0 && d->b < ndefs ? defs[d->b] : NULL;
            if (c && c->op == IR_CONST) {
                off = (int64_t)((uint64_t)off + (uint64_t)c->imm);
                v = d->a;
                continue;
            }
        }
        break;
    }
    l.kind = LOC_PTR;
    l.ptr = v;
    l.off = off;
    return l;
}

typedef struct Esc {
    IrInst **defs;
    int ndefs;
    unsigned char *escaped;
    IrInst *inst;
} Esc;

static int is_const_value(Esc *e, int v)
{
    IrInst *d = v > 0 && v < e->ndefs ? e->defs[v] : NULL;
    return d && d->op == IR_CONST;
}

static void esc_use(int *use, void *ctx)
{
    Esc *e = ctx;
    IrInst *i = e->inst;
    Loc l = opt_loc(e->defs, e->ndefs, *use);
    if (l.kind != LOC_SLOT)
        return;
    int ok = 0;
    switch (i->op) {
    case IR_LOAD:
    case IR_MEMSET:
        ok = use == &i->a;
        break;
    case IR_STORE:
        ok = use == &i->a;
        break;
    case IR_MEMCPY:
        ok = use == &i->a || use == &i->b;
        break;
    case IR_PADD:
        /* the result is itself followed as an address of the slot */
        ok = use == &i->a && is_const_value(e, i->b);
        break;
    case IR_COPY:
        ok = 1;
        break;
    default:
        break;
    }
    if (!ok)
        e->escaped[l.slot] = 1;
}

unsigned char *opt_escaped_slots(IrFunc *f, IrInst **defs, int ndefs)
{
    Esc e = {defs, ndefs, arena_alloc(&fn_arena, (size_t)(f->nslots + 1)), NULL};
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next) {
            e.inst = i;
            ir_map_uses(i, esc_use, &e);
        }
    return e.escaped;
}

static int has_alias_attr(IrGlobal *g)
{
    if (!g->obj)
        return 0;
    for (Attr *a = g->obj->attrs; a; a = a->next)
        if (!strcmp(a->name, "alias"))
            return 1;
    return 0;
}

/* Two different symbols name different objects unless one is an alias
 * (of this unit) or both may be resolved elsewhere: an alias can only
 * name an object defined in its own unit, so a non-weak definition here
 * cannot be what a symbol of another unit aliases. */
static int globals_disjoint(IrGlobal *x, IrGlobal *y)
{
    if (has_alias_attr(x) || has_alias_attr(y))
        return 0;
    return (x->is_defined && !x->is_weak) || (y->is_defined && !y->is_weak);
}

int opt_same_base(const Loc *a, const Loc *b)
{
    if (a->kind != b->kind)
        return 0;
    switch (a->kind) {
    case LOC_SLOT: return a->slot == b->slot;
    case LOC_GLOBAL: return a->sym == b->sym;
    case LOC_PTR: return a->ptr == b->ptr;
    }
    return 0;
}

static int ranges_overlap(int64_t a, int64_t na, int64_t b, int64_t nb)
{
    return a < b + nb && b < a + na;
}

int opt_may_alias(const Loc *a, int64_t na, const Loc *b, int64_t nb,
                  const unsigned char *escaped)
{
    if (opt_same_base(a, b))
        return ranges_overlap(a->off, na, b->off, nb);
    if (a->kind == LOC_PTR || b->kind == LOC_PTR) {
        const Loc *o = a->kind == LOC_PTR ? b : a;
        if (o->kind == LOC_SLOT)
            return escaped[o->slot];
        return 1;
    }
    if (a->kind != b->kind)
        return 0;
    if (a->kind == LOC_SLOT)
        return 0;
    return !globals_disjoint(a->sym, b->sym);
}

int opt_contains(const Loc *out, int64_t nout, const Loc *in, int64_t nin)
{
    return opt_same_base(out, in) && in->off >= out->off && in->off + nin <= out->off + nout;
}
