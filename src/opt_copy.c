/* Copy propagation in SSA (vault/CONTRACT.md, section 4.3, step 3): the
 * uses of the result of IR_COPY read its operand instead, and a phi node
 * whose operands are all one value (or the phi itself, around a loop)
 * becomes that value; the copy or phi node goes away. In SSA a value has
 * one definition, so a copy can be bypassed everywhere: its operand is
 * defined before the copy, which dominates every use of the result. For a
 * phi node whose only other value is x, x reaches the phi on every
 * incoming edge, so its definition dominates the phi's block. A phi node
 * with the operands of an earlier one of its block, edge by edge, becomes
 * that earlier phi node.
 *
 * The scan repeats until nothing changes (removing one phi node can make
 * another one trivial), and visits blocks and instructions in layout
 * order. Copies of aggregates in memory are then removed where the two
 * slots already hold the same bytes, and forwarded to their readers (see
 * opt_remove_redundant_copies and opt_forward_aggregates below). Before
 * all that, copies between scalar variables in memory are propagated (see
 * propagate_memory_copies at the end). */
#include "opt.h"

#include <string.h>

int opt_forward_aggregates(IrFunc *f);
int opt_remove_redundant_copies(IrFunc *f);
static int propagate_memory_copies(IrFunc *f);

typedef Vec(int) IntVec_;

typedef struct Copies {
    int *to; /* by vreg: replacement, or 0 */
    int n;
} Copies;

static int resolve(const Copies *c, int v)
{
    while (v > 0 && v < c->n && c->to[v])
        v = c->to[v];
    return v;
}

static void resolve_use(int *use, void *ctx)
{
    *use = resolve(ctx, *use);
}

/* An earlier phi node of block b with the type and the operands of phi
 * node i, edge by edge: both hold the same value wherever b is entered.
 * The search looks at the first MAX_PHI_PAIRS phi nodes only. */
#define MAX_PHI_PAIRS 256

static IrInst *same_phi(IrFunc *f, IrBlock *b, IrInst *i)
{
    int seen = 0;
    for (IrInst *p = b->first; p && p != i && p->op == IR_PHI && seen < MAX_PHI_PAIRS;
         p = p->next, seen++) {
        if (p->phi->n != i->phi->n || f->vreg_types[p->dst] != f->vreg_types[i->dst])
            continue;
        int k = 0;
        while (k < i->phi->n && p->phi->preds[k] == i->phi->preds[k] &&
               p->phi->vals[k] == i->phi->vals[k])
            k++;
        if (k == i->phi->n)
            return p;
    }
    return NULL;
}

int opt_copy_prop(IrFunc *f)
{
    if (!f->is_ssa)
        internal_error("function '%s': copy propagation outside SSA", f->sym->name);
    Copies c;
    c.n = f->nvregs;
    c.to = arena_alloc(&fn_arena, sizeof(int) * (size_t)(c.n + 1));
    int any = propagate_memory_copies(f);
    for (int changed = 1; changed;) {
        changed = 0;
        for (IrBlock *b = f->blocks; b; b = b->next) {
            IrInst *next;
            for (IrInst *i = b->first; i; i = next) {
                next = i->next;
                ir_map_uses(i, resolve_use, &c);
                if (i->op == IR_COPY && i->a > 0 && i->dst != i->a &&
                    f->vreg_types[i->a] == f->vreg_types[i->dst]) {
                    c.to[i->dst] = i->a;
                    opt_unlink(b, i);
                    changed = 1;
                    continue;
                }
                if (i->op != IR_PHI)
                    continue;
                int x = 0, trivial = 1;
                for (int k = 0; k < i->phi->n && trivial; k++) {
                    int v = i->phi->vals[k];
                    if (v == i->dst)
                        continue;
                    if (!x)
                        x = v;
                    else if (x != v)
                        trivial = 0;
                }
                if (trivial && x > 0) {
                    c.to[i->dst] = x;
                    opt_unlink(b, i);
                    changed = 1;
                    continue;
                }
                IrInst *same = same_phi(f, b, i);
                if (same) {
                    c.to[i->dst] = same->dst;
                    opt_unlink(b, i);
                    changed = 1;
                }
            }
        }
        any |= changed;
    }
    if (any)
        for (IrBlock *b = f->blocks; b; b = b->next)
            for (IrInst *i = b->first; i; i = i->next)
                ir_map_uses(i, resolve_use, &c);
    any |= opt_remove_redundant_copies(f);
    any |= opt_forward_aggregates(f);
    return any;
}

/* ---- aggregate copies ---- */

/* Forwarding of aggregate copies, the copy propagation of memory: after
 * `memcpy d, s, n` that fills the whole of slot d, a later read of all of
 * d from its start (the source of another memcpy, a load, an aggregate
 * argument of a call, which the call reads before it starts) reads s
 * instead, as long as nothing in between may have written s or d. Only
 * reads in the same block are rewritten. The slot d must be reached only
 * through loads, stores, memcpys, memsets and aggregate arguments, so that
 * no pointer or call can write it unseen; s follows the memory model of
 * opt.h. The copy into d then has no reader left, and dead store
 * elimination removes it. */

typedef struct Fwd {
    IrInst **defs;
    int ndefs;
    unsigned char *copied_only; /* by slot: reached only by explicit accesses */
    IrInst *inst;
} Fwd;

static void fwd_scan_use(int *use, void *ctx)
{
    Fwd *w = ctx;
    IrInst *i = w->inst;
    Loc l = opt_loc(w->defs, w->ndefs, *use);
    if (l.kind != LOC_SLOT)
        return;
    int ok = 0;
    switch (i->op) {
    case IR_LOAD: case IR_STORE: case IR_MEMSET:
        ok = use == &i->a;
        break;
    case IR_MEMCPY:
        ok = use == &i->a || use == &i->b;
        break;
    case IR_PADD: {
        IrInst *c = i->b > 0 && i->b < w->ndefs ? w->defs[i->b] : NULL;
        ok = use == &i->a && c && c->op == IR_CONST;
        break;
    }
    case IR_COPY:
        ok = 1;
        break;
    case IR_CALL:
        for (int k = 0; k < i->call->nargs; k++)
            if (use == &i->call->args[k].val && i->call->args[k].by_mem)
                ok = 1;
        break;
    default:
        break;
    }
    if (!ok)
        w->copied_only[l.slot] = 0;
}

typedef struct FwdUse {
    Fwd *w;
    IrInst *at;
    int d;        /* slot copied into */
    int64_t n;
    int src;      /* value of the source address */
    int changed;
} FwdUse;

static int64_t read_size(IrInst *i, int *use)
{
    switch (i->op) {
    case IR_LOAD:
        return use == &i->a ? ir_type_size(i->type) : -1;
    case IR_MEMCPY:
        return use == &i->b ? i->imm : -1;
    case IR_CALL:
        for (int k = 0; k < i->call->nargs; k++)
            if (use == &i->call->args[k].val && i->call->args[k].by_mem)
                return type_size(i->call->args[k].ctype);
        return -1;
    default:
        return -1;
    }
}

static void fwd_rewrite_use(int *use, void *ctx)
{
    FwdUse *u = ctx;
    Loc l = opt_loc(u->w->defs, u->w->ndefs, *use);
    if (l.kind != LOC_SLOT || l.slot != u->d || l.off != 0)
        return;
    int64_t size = read_size(u->at, use);
    if (size <= 0 || size > u->n)
        return;
    *use = u->src;
    u->changed = 1;
}

/* Whether i may write some byte of [l, l+n); `escaped` is the escape table
 * of opt.h, with the slots reached only by explicit accesses cleared. */
static int may_write(Fwd *w, IrInst *i, const Loc *l, int64_t n, const unsigned char *escaped)
{
    Loc t;
    switch (i->op) {
    case IR_STORE:
        t = opt_loc(w->defs, w->ndefs, i->a);
        return opt_may_alias(&t, ir_type_size(i->type), l, n, escaped);
    case IR_MEMCPY: case IR_MEMSET:
        t = opt_loc(w->defs, w->ndefs, i->a);
        return i->imm <= 0 || opt_may_alias(&t, i->imm, l, n, escaped);
    case IR_CALL:
        if (i->call->ret_mem) {
            t = opt_loc(w->defs, w->ndefs, i->call->ret_mem);
            if (t.kind != LOC_SLOT || opt_may_alias(&t, INT32_MAX, l, n, escaped))
                return 1;
        }
        return l->kind != LOC_SLOT || escaped[l->slot];
    case IR_VA_START: case IR_VA_ARG: case IR_VA_COPY: case IR_ALLOCA: case IR_SP_RESTORE:
        return 1;
    default:
        return 0;
    }
}

int opt_forward_aggregates(IrFunc *f)
{
    Fwd w;
    w.defs = opt_defs(f);
    w.ndefs = f->nvregs;
    w.copied_only = arena_alloc(&fn_arena, (size_t)(f->nslots + 1));
    memset(w.copied_only, 1, (size_t)(f->nslots + 1));
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next) {
            w.inst = i;
            ir_map_uses(i, fwd_scan_use, &w);
        }
    unsigned char *escaped = opt_escaped_slots(f, w.defs, w.ndefs);
    for (int s = 0; s <= f->nslots; s++)
        if (w.copied_only[s])
            escaped[s] = 0;
    int64_t *slot_size = arena_alloc(&fn_arena, sizeof(int64_t) * (size_t)(f->nslots + 1));
    for (IrSlot *s = f->slots; s; s = s->next)
        slot_size[s->id] = s->size;

    int changed = 0;
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *m = b->first; m; m = m->next) {
            if (m->op != IR_MEMCPY || m->vol || m->imm <= 0)
                continue;
            Loc ld = opt_loc(w.defs, w.ndefs, m->a);
            Loc ls = opt_loc(w.defs, w.ndefs, m->b);
            if (ld.kind != LOC_SLOT || ld.off != 0 || !w.copied_only[ld.slot] ||
                slot_size[ld.slot] != m->imm || opt_same_base(&ld, &ls))
                continue;
            FwdUse u = {&w, NULL, ld.slot, m->imm, m->b, 0};
            for (IrInst *j = m->next; j; j = j->next) {
                if (j->op == IR_PHI)
                    continue;
                u.at = j;
                ir_map_uses(j, fwd_rewrite_use, &u);
                if (may_write(&w, j, &ld, m->imm, escaped) ||
                    may_write(&w, j, &ls, m->imm, escaped))
                    break;
            }
            changed |= u.changed;
        }
    return changed;
}

/* ---- redundant aggregate copies ---- */

/* Available copies of whole slots, a forward data flow over the blocks: a
 * fact {a, b} says that slots a and b, of the same size, hold the same
 * bytes, because one was copied whole into the other and neither has been
 * written since. A memcpy of b into a (or of a into b) where {a, b} holds
 * on every path is removed. Only slots reached solely by explicit accesses
 * (see opt_forward_aggregates) take part, so a write to one is always an
 * instruction whose address is known to be in it: a store, memcpy or
 * memset there, the result memory of a call, or va_list work. */

#define MAX_COPY_PAIRS 512

typedef struct Pairs {
    int n;
    int a[MAX_COPY_PAIRS], b[MAX_COPY_PAIRS];
    int words;
} Pairs;

static int pair_index(const Pairs *p, int x, int y)
{
    if (x > y) {
        int t = x;
        x = y;
        y = t;
    }
    for (int k = 0; k < p->n; k++)
        if (p->a[k] == x && p->b[k] == y)
            return k;
    return -1;
}

/* The slots of a whole-slot copy m, or 0 if m is not one. */
static int whole_copy(Fwd *w, const int64_t *slot_size, IrInst *m, int *x, int *y)
{
    if (m->op != IR_MEMCPY || m->vol || m->imm <= 0)
        return 0;
    Loc ld = opt_loc(w->defs, w->ndefs, m->a);
    Loc ls = opt_loc(w->defs, w->ndefs, m->b);
    if (ld.kind != LOC_SLOT || ls.kind != LOC_SLOT || ld.off || ls.off || ld.slot == ls.slot ||
        !w->copied_only[ld.slot] || !w->copied_only[ls.slot] ||
        slot_size[ld.slot] != m->imm || slot_size[ls.slot] != m->imm)
        return 0;
    *x = ld.slot;
    *y = ls.slot;
    return 1;
}

/* The slot an instruction may write, -1 if none of the tracked ones, -2
 * if it may write any of them. */
static int written_slot(Fwd *w, IrInst *i)
{
    int addr = 0;
    switch (i->op) {
    case IR_STORE: case IR_MEMCPY: case IR_MEMSET:
        addr = i->a;
        break;
    case IR_CALL:
        addr = i->call->ret_mem;
        break;
    case IR_VA_START: case IR_VA_ARG: case IR_VA_COPY:
        return -2;
    default:
        return -1;
    }
    if (!addr)
        return -1;
    Loc l = opt_loc(w->defs, w->ndefs, addr);
    if (l.kind == LOC_SLOT)
        return l.slot;
    return -1;
}

static void kill_slot(const Pairs *p, uint64_t *set, int s)
{
    for (int k = 0; k < p->n; k++)
        if (s == -2 || p->a[k] == s || p->b[k] == s)
            set[k / 64] &= ~((uint64_t)1 << (k % 64));
}

/* Applies i to set; returns 1 if i is a copy the set makes redundant. */
static int copy_transfer(Fwd *w, const int64_t *slot_size, const Pairs *p, uint64_t *set,
                         IrInst *i)
{
    int x, y;
    if (whole_copy(w, slot_size, i, &x, &y)) {
        int k = pair_index(p, x, y);
        if (k >= 0 && (set[k / 64] >> (k % 64) & 1))
            return 1;
        kill_slot(p, set, x);
        if (k >= 0)
            set[k / 64] |= (uint64_t)1 << (k % 64);
        return 0;
    }
    int s = written_slot(w, i);
    if (s != -1)
        kill_slot(p, set, s);
    return 0;
}

static void fwd_init(Fwd *w, IrFunc *f)
{
    w->defs = opt_defs(f);
    w->ndefs = f->nvregs;
    w->copied_only = arena_alloc(&fn_arena, (size_t)(f->nslots + 1));
    memset(w->copied_only, 1, (size_t)(f->nslots + 1));
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next) {
            w->inst = i;
            ir_map_uses(i, fwd_scan_use, w);
        }
}

int opt_remove_redundant_copies(IrFunc *f)
{
    Fwd w;
    fwd_init(&w, f);
    int64_t *slot_size = arena_alloc(&fn_arena, sizeof(int64_t) * (size_t)(f->nslots + 1));
    for (IrSlot *s = f->slots; s; s = s->next)
        slot_size[s->id] = s->size;
    Pairs *p = xcalloc(1, sizeof *p);
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next) {
            int x, y;
            if (!whole_copy(&w, slot_size, i, &x, &y) || pair_index(p, x, y) >= 0)
                continue;
            if (p->n == MAX_COPY_PAIRS) {
                free(p);
                return 0;
            }
            p->a[p->n] = x < y ? x : y;
            p->b[p->n] = x < y ? y : x;
            p->n++;
        }
    if (p->n == 0) {
        free(p);
        return 0;
    }
    int words = (p->n + 63) / 64;
    int nb = f->nblocks + 1;
    uint64_t *out = xcalloc((size_t)nb * (size_t)words, sizeof *out);
    uint64_t *in = xcalloc((size_t)words, sizeof *in);
    IrBlock **blocks = xcalloc((size_t)nb, sizeof *blocks);
    /* predecessors by block id, as lists of ids */
    IntVec_ *preds = xcalloc((size_t)nb, sizeof *preds);
    for (IrBlock *b = f->blocks; b; b = b->next) {
        blocks[b->id] = b;
        IrBlock *succ[2];
        int ns = b->last && b->last->op == IR_SWITCH ? 0 : ir_successors(b, succ, 2);
        if (b->last && b->last->op == IR_SWITCH) {
            IrSwitch *sw = b->last->sw;
            for (int64_t k = 0; k < sw->n; k++)
                vec_push(&preds[sw->targets[k]->id], b->id);
            vec_push(&preds[sw->dflt->id], b->id);
        }
        for (int k = 0; k < ns; k++)
            vec_push(&preds[succ[k]->id], b->id);
        if (b != f->entry)
            memset(out + (size_t)b->id * (size_t)words, 0xff, sizeof *out * (size_t)words);
    }
    for (int changed = 1; changed;) {
        changed = 0;
        for (IrBlock *b = f->blocks; b; b = b->next) {
            if (b == f->entry || preds[b->id].len == 0) {
                memset(in, 0, sizeof *in * (size_t)words);
            } else {
                memset(in, 0xff, sizeof *in * (size_t)words);
                for (size_t k = 0; k < preds[b->id].len; k++) {
                    uint64_t *po = out + (size_t)preds[b->id].data[k] * (size_t)words;
                    for (int q = 0; q < words; q++)
                        in[q] &= po[q];
                }
            }
            for (IrInst *i = b->first; i; i = i->next)
                copy_transfer(&w, slot_size, p, in, i);
            uint64_t *bo = out + (size_t)b->id * (size_t)words;
            if (memcmp(bo, in, sizeof *in * (size_t)words)) {
                memcpy(bo, in, sizeof *in * (size_t)words);
                changed = 1;
            }
        }
    }
    int removed = 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        if (b == f->entry || preds[b->id].len == 0) {
            memset(in, 0, sizeof *in * (size_t)words);
        } else {
            memset(in, 0xff, sizeof *in * (size_t)words);
            for (size_t k = 0; k < preds[b->id].len; k++) {
                uint64_t *po = out + (size_t)preds[b->id].data[k] * (size_t)words;
                for (int q = 0; q < words; q++)
                    in[q] &= po[q];
            }
        }
        IrInst *next;
        for (IrInst *i = b->first; i; i = next) {
            next = i->next;
            if (copy_transfer(&w, slot_size, p, in, i)) {
                opt_unlink(b, i);
                removed = 1;
            }
        }
    }
    for (int k = 0; k < nb; k++)
        vec_free(&preds[k]);
    free(preds);
    free(blocks);
    free(in);
    free(out);
    free(p);
    return removed;
}

/* ---- copies between scalar variables in memory ---- */

/* Copy propagation of variables that stay in memory (static and global
 * variables, slots whose address escapes): a forward data flow over the
 * blocks of facts {A, B, n}: the n bytes at locations A and B hold the
 * same value, because the value just stored to A is the one known to be
 * at B (stored there or loaded from there earlier in the block, or the
 * same constant) and neither has been written since. The fact holds at
 * the start of a block when it holds at the end of every predecessor,
 * whatever value the two locations hold on each path (`x = y` on both
 * branches of an if, with y set to a different value on each).
 *
 * Inside a block the value last stored to or loaded from each location is
 * known; a load of B where {A, B, n} holds and the value at A is known,
 * of the same type, becomes a copy of that value, which the scan above
 * then propagates. Only locations with a slot or a symbol as their base
 * take part; a write that may touch A or B (opt.h memory model: stores,
 * memcpy, memset, calls for symbols and escaped slots, va_list work, the
 * stack pointer) ends the fact and the known values it may touch. */

#define MAX_MEM_PAIRS 512
#define MAX_MEM_KNOWN 64

typedef struct MemPairs {
    int n;
    Loc a[MAX_MEM_PAIRS], b[MAX_MEM_PAIRS];
    int64_t size[MAX_MEM_PAIRS];
} MemPairs;

typedef struct MemKnown {
    Loc loc;
    IrType type;
    int val;
} MemKnown;

typedef struct MemFlow {
    IrFunc *f;
    Fwd w; /* defs and ndefs, for may_write */
    unsigned char *escaped;
    MemPairs *p;
    int collect; /* add generated facts to p instead of looking them up */
    MemKnown known[MAX_MEM_KNOWN];
    int nknown;
} MemFlow;

static int loc_eq(const Loc *x, const Loc *y)
{
    if (x->kind != y->kind || x->off != y->off)
        return 0;
    switch (x->kind) {
    case LOC_SLOT: return x->slot == y->slot;
    case LOC_GLOBAL: return x->sym == y->sym;
    default: return x->ptr == y->ptr;
    }
}

static int loc_before(const Loc *x, const Loc *y)
{
    if (x->kind != y->kind)
        return x->kind < y->kind;
    if (x->kind == LOC_SLOT && x->slot != y->slot)
        return x->slot < y->slot;
    if (x->kind == LOC_GLOBAL && x->sym != y->sym)
        return strcmp(x->sym->name, y->sym->name) < 0;
    return x->off < y->off;
}

static int mem_pair_index(const MemPairs *p, const Loc *x, const Loc *y, int64_t n)
{
    for (int k = 0; k < p->n; k++)
        if (p->size[k] == n && ((loc_eq(&p->a[k], x) && loc_eq(&p->b[k], y)) ||
                                (loc_eq(&p->a[k], y) && loc_eq(&p->b[k], x))))
            return k;
    return -1;
}

/* Whether vregs u and v hold the same value: one vreg, or two constants
 * of one type and value. */
static int same_value(MemFlow *m, int u, int v)
{
    if (u == v)
        return u > 0;
    if (u <= 0 || v <= 0 || u >= m->w.ndefs || v >= m->w.ndefs)
        return 0;
    IrInst *du = m->w.defs[u], *dv = m->w.defs[v];
    if (!du || !dv || du->op != dv->op || du->type != dv->type)
        return 0;
    if (du->op == IR_CONST)
        return du->imm == dv->imm;
    if (du->op == IR_FCONST)
        return memcmp(&du->fimm, &dv->fimm, sizeof du->fimm) == 0;
    return 0;
}

static int tracked_loc(const Loc *l)
{
    return l->kind == LOC_SLOT || l->kind == LOC_GLOBAL;
}

/* Ends the facts and known values that i may write. */
static void mem_kill(MemFlow *m, uint64_t *set, IrInst *i)
{
    switch (i->op) {
    case IR_STORE: case IR_MEMCPY: case IR_MEMSET: case IR_CALL: case IR_VA_START:
    case IR_VA_ARG: case IR_VA_COPY: case IR_ALLOCA: case IR_SP_RESTORE:
        break;
    default:
        return;
    }
    if (set)
        for (int k = 0; k < m->p->n; k++)
            if ((set[k / 64] >> (k % 64) & 1) &&
                (may_write(&m->w, i, &m->p->a[k], m->p->size[k], m->escaped) ||
                 may_write(&m->w, i, &m->p->b[k], m->p->size[k], m->escaped)))
                set[k / 64] &= ~((uint64_t)1 << (k % 64));
    int n = 0;
    for (int k = 0; k < m->nknown; k++)
        if (!may_write(&m->w, i, &m->known[k].loc, ir_type_size(m->known[k].type),
                       m->escaped))
            m->known[n++] = m->known[k];
    m->nknown = n;
}

static void mem_learn(MemFlow *m, Loc l, IrType t, int val)
{
    if (m->nknown == MAX_MEM_KNOWN)
        return;
    m->known[m->nknown].loc = l;
    m->known[m->nknown].type = t;
    m->known[m->nknown].val = val;
    m->nknown++;
}

/* Applies i to set (NULL while collecting); returns the value a load i
 * may be replaced with, or 0. */
static int mem_transfer(MemFlow *m, uint64_t *set, IrInst *i)
{
    if (i->op == IR_LOAD && !i->vol) {
        Loc l = opt_loc(m->w.defs, m->w.ndefs, i->a);
        if (!tracked_loc(&l))
            return 0;
        int64_t n = ir_type_size(i->type);
        for (int k = 0; k < m->nknown; k++)
            if (loc_eq(&m->known[k].loc, &l) && m->known[k].type == i->type)
                return 0; /* value numbering reuses it */
        if (set)
            for (int k = 0; k < m->nknown; k++) {
                MemKnown *e = &m->known[k];
                int q = e->type == i->type ? mem_pair_index(m->p, &e->loc, &l, n) : -1;
                if (q >= 0 && (set[q / 64] >> (q % 64) & 1) &&
                    m->f->vreg_types[e->val] == i->type) {
                    int v = e->val;
                    mem_learn(m, l, i->type, i->dst);
                    return v;
                }
            }
        mem_learn(m, l, i->type, i->dst);
        return 0;
    }
    if (i->op == IR_STORE && !i->vol) {
        Loc l = opt_loc(m->w.defs, m->w.ndefs, i->a);
        mem_kill(m, set, i);
        if (!tracked_loc(&l))
            return 0;
        int64_t n = ir_type_size(i->type);
        for (int k = 0; k < m->nknown; k++) {
            MemKnown *e = &m->known[k];
            if (e->type != i->type || loc_eq(&e->loc, &l) || !same_value(m, e->val, i->b))
                continue;
            int q = mem_pair_index(m->p, &e->loc, &l, n);
            if (m->collect && q < 0 && m->p->n < MAX_MEM_PAIRS) {
                q = m->p->n++;
                int first = loc_before(&e->loc, &l);
                m->p->a[q] = first ? e->loc : l;
                m->p->b[q] = first ? l : e->loc;
                m->p->size[q] = n;
            }
            if (set && q >= 0)
                set[q / 64] |= (uint64_t)1 << (q % 64);
        }
        mem_learn(m, l, i->type, i->b);
        return 0;
    }
    mem_kill(m, set, i);
    return 0;
}

/* Runs block b from the facts at the end of its predecessors. Without
 * `rewrite`, stores the facts at its end in out and returns whether they
 * changed; with it, turns the loads it can into copies and returns
 * whether it did. */
static int mem_block(MemFlow *m, IrBlock *b, uint64_t *in, uint64_t *out, int words,
                     const IntVec_ *preds, int rewrite)
{
    if (b == m->f->entry || preds[b->id].len == 0) {
        memset(in, 0, sizeof *in * (size_t)words);
    } else {
        memset(in, 0xff, sizeof *in * (size_t)words);
        for (size_t k = 0; k < preds[b->id].len; k++) {
            uint64_t *po = out + (size_t)preds[b->id].data[k] * (size_t)words;
            for (int q = 0; q < words; q++)
                in[q] &= po[q];
        }
    }
    m->nknown = 0;
    int changed = 0;
    for (IrInst *i = b->first; i; i = i->next) {
        int v = mem_transfer(m, in, i);
        if (v && rewrite) {
            /* the load reads the value known at the paired location */
            i->op = IR_COPY;
            i->a = v;
            i->b = 0;
            changed = 1;
        }
    }
    if (rewrite)
        return changed;
    uint64_t *bo = out + (size_t)b->id * (size_t)words;
    if (memcmp(bo, in, sizeof *in * (size_t)words) == 0)
        return 0;
    memcpy(bo, in, sizeof *in * (size_t)words);
    return 1;
}

static int propagate_memory_copies(IrFunc *f)
{
    MemFlow *m = xcalloc(1, sizeof *m);
    m->f = f;
    m->w.defs = opt_defs(f);
    m->w.ndefs = f->nvregs;
    m->escaped = opt_escaped_slots(f, m->w.defs, m->w.ndefs);
    m->p = xcalloc(1, sizeof *m->p);
    m->collect = 1;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        m->nknown = 0;
        for (IrInst *i = b->first; i; i = i->next)
            mem_transfer(m, NULL, i);
    }
    m->collect = 0;
    int nb = f->nblocks + 1;
    int words = (m->p->n + 63) / 64;
    if (m->p->n == 0 || nb < 2) {
        free(m->p);
        free(m);
        return 0;
    }
    uint64_t *out = xcalloc((size_t)nb * (size_t)words, sizeof *out);
    uint64_t *in = xcalloc((size_t)words, sizeof *in);
    IntVec_ *preds = xcalloc((size_t)nb, sizeof *preds);
    for (IrBlock *b = f->blocks; b; b = b->next) {
        if (b->last && b->last->op == IR_SWITCH) {
            IrSwitch *sw = b->last->sw;
            for (int64_t k = 0; k < sw->n; k++)
                vec_push(&preds[sw->targets[k]->id], b->id);
            vec_push(&preds[sw->dflt->id], b->id);
        } else {
            IrBlock *succ[2];
            int ns = ir_successors(b, succ, 2);
            for (int k = 0; k < ns; k++)
                vec_push(&preds[succ[k]->id], b->id);
        }
        if (b != f->entry)
            memset(out + (size_t)b->id * (size_t)words, 0xff, sizeof *out * (size_t)words);
    }
    int changed = 0;
    for (int again = 1; again;) {
        again = 0;
        for (IrBlock *b = f->blocks; b; b = b->next)
            again |= mem_block(m, b, in, out, words, preds, 0);
    }
    for (IrBlock *b = f->blocks; b; b = b->next)
        changed |= mem_block(m, b, in, out, words, preds, 1);
    for (int k = 0; k < nb; k++)
        vec_free(&preds[k]);
    free(preds);
    free(in);
    free(out);
    free(m->p);
    free(m);
    return changed;
}
