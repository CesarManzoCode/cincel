/* Sparse conditional constant propagation (vault/CONTRACT.md, section
 * 4.3, step 2), after Wegman and Zadeck: each SSA value is unknown (top),
 * a constant or varying (bottom), each control flow edge is executable or
 * not; values are evaluated only in executable blocks, a phi node meets
 * the values of its executable incoming edges only, and a branch on a
 * constant makes only its taken edge executable. At the fixed point every
 * value that is a constant becomes an IR_CONST or IR_FCONST in place, the
 * branches on constants become jumps, and the blocks never reached are
 * removed with their phi operands.
 *
 * Folding follows C on the IR types: integers wrap at the width of their
 * type, unsigned operations see the zero-extended bits, and nothing whose
 * result is undefined or traps is folded (division or remainder by zero,
 * the most negative i32 or i64 divided by -1, shift counts not below the
 * width, floating values out of the range of the integer they convert
 * to); those stay for run time. Floating values are folded like the front
 * end folds constant expressions (const.c): only +, -, *, / and
 * conversions, each exactly rounded by IEEE 754 in the precision of the
 * type through a volatile variable of that type, comparisons with NaN
 * unordered, negation and absolute value of everything but a NaN. No libm
 * function is involved (CONTRACT 2.9).
 *
 * An address of a slot, or of a symbol that is not weak, is never null:
 * comparing it for equality with the constant 0 folds.
 *
 * Determinism: worklists are vectors filled in layout and use order. */
#include "opt.h"

#include <string.h>

enum { TOP, CONST, BOTTOM };

typedef struct Val {
    int state;
    int64_t imm;
    long double f;
} Val;

typedef struct Edge {
    IrBlock *from, *to;
} Edge;

typedef Vec(IrBlock *) BlockVec;

typedef struct Sccp {
    IrFunc *f;
    int nv;
    Val *val;
    IrInst **defs;
    int *use_start;      /* users of v: users[use_start[v] .. use_start[v+1]) */
    IrInst **users;
    IrBlock **block;     /* by id */
    int nblocks;
    unsigned char *exec; /* by block id */
    BlockVec *exec_preds;/* by block id: executable incoming edges */
    Vec(Edge) flow;
    Vec(IrInst *) work;
} Sccp;

/* ---- floating point, as in const.c ---- */

static long double round_to(IrType t, long double x)
{
    if (t == IT_F32) {
        volatile float v = (float)x;
        return v;
    }
    if (t == IT_F64) {
        volatile double v = (double)x;
        return v;
    }
    return x;
}

static long double float_binary(IrOp op, IrType t, long double a, long double b)
{
    if (t == IT_F32) {
        volatile float x = (float)a, y = (float)b, r;
        switch (op) {
        case IR_FADD: r = x + y; break;
        case IR_FSUB: r = x - y; break;
        case IR_FMUL: r = x * y; break;
        default: r = x / y; break;
        }
        return r;
    }
    if (t == IT_F64) {
        volatile double x = (double)a, y = (double)b, r;
        switch (op) {
        case IR_FADD: r = x + y; break;
        case IR_FSUB: r = x - y; break;
        case IR_FMUL: r = x * y; break;
        default: r = x / y; break;
        }
        return r;
    }
    volatile long double x = a, y = b, r;
    switch (op) {
    case IR_FADD: r = x + y; break;
    case IR_FSUB: r = x - y; break;
    case IR_FMUL: r = x * y; break;
    default: r = x / y; break;
    }
    return r;
}

static int is_nan(long double x)
{
    return x != x;
}

/* 2^n, exactly. */
static long double power2(int n)
{
    long double p = 1;
    for (int k = 0; k < n; k++)
        p *= 2;
    return p;
}

/* ---- integers ---- */

static uint64_t mask_of(IrType t)
{
    int s = ir_type_size(t);
    return s >= 8 ? ~(uint64_t)0 : ((uint64_t)1 << (8 * s)) - 1;
}

static int bits_of(IrType t)
{
    return ir_type_size(t) * 8;
}

static int64_t min_of(IrType t)
{
    return ir_wrap(t, (int64_t)((uint64_t)1 << (bits_of(t) - 1)));
}

/* Folds an integer operation of type t; 0 if it must stay. */
static int fold_int(IrOp op, IrType t, int64_t a, int64_t b, int64_t *out)
{
    uint64_t ua = (uint64_t)a & mask_of(t), ub = (uint64_t)b & mask_of(t);
    int w = bits_of(t);
    int64_t r;
    switch (op) {
    case IR_ADD: r = (int64_t)((uint64_t)a + (uint64_t)b); break;
    case IR_SUB: r = (int64_t)((uint64_t)a - (uint64_t)b); break;
    case IR_MUL: r = (int64_t)((uint64_t)a * (uint64_t)b); break;
    case IR_SDIV: case IR_SREM:
        if (b == 0)
            return 0;
        if (b == -1) {
            /* i32 and i64 trap on the most negative value; narrower types
             * are divided in 32 bits and wrap */
            if (w >= 32 && a == min_of(t))
                return 0;
            r = op == IR_SDIV ? (int64_t)(0 - (uint64_t)a) : 0;
            break;
        }
        r = op == IR_SDIV ? a / b : a % b;
        break;
    case IR_UDIV:
        if (!ub)
            return 0;
        r = (int64_t)(ua / ub);
        break;
    case IR_UREM:
        if (!ub)
            return 0;
        r = (int64_t)(ua % ub);
        break;
    case IR_AND: r = a & b; break;
    case IR_OR: r = a | b; break;
    case IR_XOR: r = a ^ b; break;
    case IR_SHL: case IR_SAR: case IR_SHR:
        if (ub >= (uint64_t)w)
            return 0;
        if (op == IR_SHL)
            r = (int64_t)(ua << ub);
        else if (op == IR_SHR)
            r = (int64_t)(ua >> ub);
        else
            r = a < 0 ? ~(~a >> ub) : a >> ub;
        break;
    case IR_PADD: r = (int64_t)((uint64_t)a + (uint64_t)b); break;
    case IR_EQ: *out = ua == ub; return 1;
    case IR_NE: *out = ua != ub; return 1;
    case IR_SLT: *out = a < b; return 1;
    case IR_SLE: *out = a <= b; return 1;
    case IR_SGT: *out = a > b; return 1;
    case IR_SGE: *out = a >= b; return 1;
    case IR_ULT: *out = ua < ub; return 1;
    case IR_ULE: *out = ua <= ub; return 1;
    case IR_UGT: *out = ua > ub; return 1;
    case IR_UGE: *out = ua >= ub; return 1;
    default:
        return 0;
    }
    *out = ir_wrap(t, r);
    return 1;
}

static int is_int_binary(IrOp op)
{
    return (op >= IR_ADD && op <= IR_SHR) || op == IR_PADD || (op >= IR_EQ && op <= IR_UGE);
}

/* ---- lattice ---- */

static int same_const(IrType t, const Val *a, const Val *b)
{
    if (!ir_type_is_float(t))
        return a->imm == b->imm;
    unsigned char x[16] = {0}, y[16] = {0};
    ir_encode_float(x, t, a->f);
    ir_encode_float(y, t, b->f);
    return memcmp(x, y, sizeof x) == 0;
}

static void push_users(Sccp *S, int v)
{
    for (int k = S->use_start[v]; k < S->use_start[v + 1]; k++)
        vec_push(&S->work, S->users[k]);
}

static void set_val(Sccp *S, int v, Val n)
{
    Val *o = &S->val[v];
    if (o->state == BOTTOM || n.state == TOP)
        return;
    if (o->state == CONST) {
        if (n.state == CONST && same_const(S->f->vreg_types[v], o, &n))
            return;
        n.state = BOTTOM;
    }
    *o = n;
    push_users(S, v);
}

static Val bottom(void)
{
    Val v = {BOTTOM, 0, 0};
    return v;
}

static Val iconst(int64_t imm)
{
    Val v = {CONST, imm, 0};
    return v;
}

static Val fconst(long double f)
{
    Val v = {CONST, 0, f};
    return v;
}

static Val get(Sccp *S, int v)
{
    if (v <= 0 || v >= S->nv)
        return bottom();
    return S->val[v];
}

/* ---- control flow ---- */

static int edge_exec(Sccp *S, IrBlock *from, IrBlock *to)
{
    BlockVec *p = &S->exec_preds[to->id];
    for (size_t k = 0; k < p->len; k++)
        if (p->data[k] == from)
            return 1;
    return 0;
}

static void mark_edge(Sccp *S, IrBlock *from, IrBlock *to)
{
    if (edge_exec(S, from, to))
        return;
    vec_push(&S->exec_preds[to->id], from);
    vec_push(&S->flow, ((Edge){from, to}));
}

/* The target of a switch on constant c. */
static IrBlock *switch_target(IrInst *t, IrType ct, int64_t c)
{
    IrSwitch *sw = t->sw;
    uint64_t off = ((uint64_t)c - (uint64_t)sw->lo) & mask_of(ct);
    return off < (uint64_t)sw->n ? sw->targets[off] : sw->dflt;
}

static void visit_terminator(Sccp *S, IrBlock *b, IrInst *t)
{
    switch (t->op) {
    case IR_JMP:
        mark_edge(S, b, t->target);
        return;
    case IR_BR: {
        Val c = get(S, t->a);
        if (c.state == TOP)
            return;
        if (c.state == CONST) {
            mark_edge(S, b, c.imm ? t->target : t->target2);
            return;
        }
        mark_edge(S, b, t->target);
        mark_edge(S, b, t->target2);
        return;
    }
    case IR_SWITCH: {
        Val c = get(S, t->a);
        if (c.state == TOP)
            return;
        if (c.state == CONST) {
            mark_edge(S, b, switch_target(t, S->f->vreg_types[t->a], c.imm));
            return;
        }
        for (int64_t k = 0; k < t->sw->n; k++)
            mark_edge(S, b, t->sw->targets[k]);
        mark_edge(S, b, t->sw->dflt);
        return;
    }
    default:
        return;
    }
}

/* ---- evaluation ---- */

static int never_null(Sccp *S, int v)
{
    IrInst *d = v > 0 && v < S->nv ? S->defs[v] : NULL;
    if (!d)
        return 0;
    if (d->op == IR_SLOT_ADDR)
        return 1;
    return d->op == IR_GLOBAL_ADDR && !d->sym->is_weak && !d->sym->is_tls && d->imm == 0;
}

static Val eval_float(IrInst *i, Val a, Val b)
{
    IrType t = i->type;
    switch (i->op) {
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV:
        return fconst(float_binary(i->op, t, a.f, b.f));
    case IR_FNEG:
        if (is_nan(a.f))
            return bottom();
        return fconst(-a.f);
    case IR_FABS:
        if (is_nan(a.f))
            return bottom();
        if (a.f < 0)
            return fconst(-a.f);
        if (a.f == 0)
            return fconst(0.0L);
        return a;
    case IR_FEQ: return iconst(a.f == b.f);
    case IR_FNE: return iconst(a.f != b.f);
    case IR_FLT: return iconst(a.f < b.f);
    case IR_FLE: return iconst(a.f <= b.f);
    case IR_FGT: return iconst(a.f > b.f);
    case IR_FGE: return iconst(a.f >= b.f);
    default:
        return bottom();
    }
}

static Val eval_conversion(IrInst *i, Val a)
{
    IrType t = i->type, s = i->src_type;
    switch (i->op) {
    case IR_SEXT: return iconst(ir_wrap(t, ir_wrap(s, a.imm)));
    case IR_ZEXT: return iconst(ir_wrap(t, (int64_t)((uint64_t)a.imm & mask_of(s))));
    case IR_TRUNC: return iconst(ir_wrap(t, a.imm));
    case IR_PTOI: case IR_ITOP: return iconst(a.imm);
    case IR_SITOF: return fconst(round_to(t, (long double)ir_wrap(s, a.imm)));
    case IR_UITOF: return fconst(round_to(t, (long double)((uint64_t)a.imm & mask_of(s))));
    case IR_FEXT: case IR_FTRUNC: return fconst(round_to(t, a.f));
    case IR_FTOSI: {
        long double hi = power2(bits_of(t) - 1);
        if (!(a.f > -hi - 1 && a.f < hi))
            return bottom(); /* out of range or NaN: undefined, left to run time */
        return iconst(ir_wrap(t, (int64_t)a.f));
    }
    case IR_FTOUI: {
        long double hi = power2(bits_of(t));
        if (!(a.f > -1 && a.f < hi))
            return bottom();
        return iconst(ir_wrap(t, (int64_t)(uint64_t)a.f));
    }
    default:
        return bottom();
    }
}

static Val eval(Sccp *S, IrInst *i)
{
    switch (i->op) {
    case IR_CONST: return iconst(i->imm);
    case IR_FCONST: return fconst(i->fimm);
    case IR_COPY: return get(S, i->a);
    default: break;
    }
    int binary = is_int_binary(i->op) || (i->op >= IR_FADD && i->op <= IR_FDIV) ||
                 (i->op >= IR_FEQ && i->op <= IR_FGE);
    int unary = i->op == IR_NEG || i->op == IR_NOT || i->op == IR_FNEG || i->op == IR_FABS ||
                (i->op >= IR_SEXT && i->op <= IR_FTRUNC);
    if (!binary && !unary)
        return bottom();
    Val a = get(S, i->a);
    Val b = binary ? get(S, i->b) : iconst(0);
    if ((i->op == IR_EQ || i->op == IR_NE) && a.state != TOP && b.state != TOP) {
        /* an address that cannot be null against the null constant */
        if ((a.state == CONST && a.imm == 0 && never_null(S, i->b)) ||
            (b.state == CONST && b.imm == 0 && never_null(S, i->a)))
            return iconst(i->op == IR_NE);
    }
    if (a.state == TOP || b.state == TOP)
        return (Val){TOP, 0, 0};
    if (a.state == BOTTOM || b.state == BOTTOM)
        return bottom();
    if (i->op >= IR_SEXT && i->op <= IR_FTRUNC)
        return eval_conversion(i, a);
    if (ir_type_is_float(i->type) &&
        ((i->op >= IR_FADD && i->op <= IR_FABS) || (i->op >= IR_FEQ && i->op <= IR_FGE)))
        return eval_float(i, a, b);
    if (i->op == IR_NEG)
        return iconst(ir_wrap(i->type, (int64_t)(0 - (uint64_t)a.imm)));
    if (i->op == IR_NOT)
        return iconst(ir_wrap(i->type, ~a.imm));
    int64_t r;
    if (is_int_binary(i->op) && fold_int(i->op, i->type, a.imm, b.imm, &r))
        return iconst(r);
    return bottom();
}

static void visit_phi(Sccp *S, IrBlock *b, IrInst *i)
{
    Val m = {TOP, 0, 0};
    IrType t = S->f->vreg_types[i->dst];
    for (int k = 0; k < i->phi->n; k++) {
        if (!edge_exec(S, i->phi->preds[k], b))
            continue;
        Val v = get(S, i->phi->vals[k]);
        if (v.state == TOP)
            continue;
        if (v.state == BOTTOM || (m.state == CONST && !same_const(t, &m, &v))) {
            m = bottom();
            break;
        }
        m = v;
    }
    set_val(S, i->dst, m);
}

static void visit(Sccp *S, IrInst *i)
{
    IrBlock *b = S->block[i->mark];
    if (!S->exec[b->id])
        return;
    if (i->op == IR_PHI) {
        visit_phi(S, b, i);
        return;
    }
    if (ir_is_terminator(i->op)) {
        visit_terminator(S, b, i);
        return;
    }
    if (i->dst)
        set_val(S, i->dst, eval(S, i));
}

/* ---- setup ---- */

static void count_use(int *use, void *ctx)
{
    Sccp *S = ctx;
    if (*use > 0 && *use < S->nv)
        S->use_start[*use + 1]++;
}

typedef struct Fill {
    Sccp *S;
    int *pos;
    IrInst *inst;
} Fill;

static void fill_use(int *use, void *ctx)
{
    Fill *F = ctx;
    if (*use > 0 && *use < F->S->nv)
        F->S->users[F->pos[*use]++] = F->inst;
}

static void setup(Sccp *S, IrFunc *f)
{
    memset(S, 0, sizeof *S);
    S->f = f;
    S->nv = f->nvregs;
    int id = 0;
    for (IrBlock *b = f->blocks; b; b = b->next)
        b->id = id++;
    S->nblocks = id;
    S->block = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(id + 1));
    S->exec = arena_alloc(&fn_arena, (size_t)(id + 1));
    S->exec_preds = xcalloc((size_t)(id + 1), sizeof(BlockVec));
    for (IrBlock *b = f->blocks; b; b = b->next) {
        S->block[b->id] = b;
        for (IrInst *i = b->first; i; i = i->next)
            i->mark = b->id;
    }
    S->val = arena_alloc(&fn_arena, sizeof(Val) * (size_t)(S->nv + 1));
    for (int k = 0; k < f->nparams; k++)
        if (!f->params[k].by_mem && f->params[k].vreg > 0)
            S->val[f->params[k].vreg].state = BOTTOM;
    S->defs = opt_defs(f);
    S->use_start = arena_alloc(&fn_arena, sizeof(int) * (size_t)(S->nv + 2));
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next)
            ir_map_uses(i, count_use, S);
    for (int v = 0; v < S->nv; v++)
        S->use_start[v + 1] += S->use_start[v];
    S->users = arena_alloc(&fn_arena, sizeof(IrInst *) * (size_t)(S->use_start[S->nv] + 1));
    int *pos = arena_alloc(&fn_arena, sizeof(int) * (size_t)(S->nv + 1));
    memcpy(pos, S->use_start, sizeof(int) * (size_t)S->nv);
    Fill F = {S, pos, NULL};
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next) {
            F.inst = i;
            ir_map_uses(i, fill_use, &F);
        }
    /* A value with no definition (a parameter, or one the verifier would
     * reject) varies. */
    for (int v = 1; v < S->nv; v++)
        if (!S->defs[v])
            S->val[v].state = BOTTOM;
}

/* A branch of an executable block whose condition is still unknown at
 * the fixed point (which a value with a definition does not stay) takes
 * every way out, so that no block it reaches is dropped. Returns whether
 * it marked any edge. */
static int settle_unknown_branches(Sccp *S)
{
    size_t before = S->flow.len;
    for (IrBlock *b = S->f->blocks; b; b = b->next) {
        IrInst *t = b->last;
        if (!S->exec[b->id] || !t || (t->op != IR_BR && t->op != IR_SWITCH) ||
            get(S, t->a).state != TOP)
            continue;
        if (t->op == IR_BR) {
            mark_edge(S, b, t->target);
            mark_edge(S, b, t->target2);
        } else {
            for (int64_t k = 0; k < t->sw->n; k++)
                mark_edge(S, b, t->sw->targets[k]);
            mark_edge(S, b, t->sw->dflt);
        }
    }
    return S->flow.len > before;
}

static void propagate(Sccp *S)
{
    while (S->flow.len || S->work.len) {
        while (S->flow.len) {
            Edge e = S->flow.data[--S->flow.len];
            IrBlock *b = e.to;
            if (!S->exec[b->id]) {
                S->exec[b->id] = 1;
                for (IrInst *i = b->first; i; i = i->next)
                    visit(S, i);
            } else {
                for (IrInst *i = b->first; i && i->op == IR_PHI; i = i->next)
                    visit(S, i);
            }
        }
        while (S->work.len) {
            IrInst *i = S->work.data[--S->work.len];
            visit(S, i);
        }
    }
}

static void solve(Sccp *S)
{
    IrBlock *entry = S->f->entry;
    S->exec[entry->id] = 1;
    for (IrInst *i = entry->first; i; i = i->next)
        visit(S, i);
    do
        propagate(S);
    while (settle_unknown_branches(S));
}

/* ---- rewriting ---- */

/* Whether the edge from b to `to` is the only executable one out of b. */
static int only_edge(Sccp *S, IrBlock *b, IrBlock *to)
{
    int m = ir_successors(b, NULL, 0);
    IrBlock **succ = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(m + 1));
    ir_successors(b, succ, m);
    for (int k = 0; k < m; k++)
        if (succ[k] != to && edge_exec(S, b, succ[k]))
            return 0;
    return 1;
}

static int rewrite(Sccp *S)
{
    IrFunc *f = S->f;
    int changed = 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        if (!S->exec[b->id])
            continue;
        IrInst *after_phis = b->first;
        while (after_phis && after_phis->op == IR_PHI)
            after_phis = after_phis->next;
        IrInst *next;
        for (IrInst *i = b->first; i; i = next) {
            next = i->next;
            if (i->op == IR_PHI) {
                /* operands from edges never taken go away */
                IrPhi *p = i->phi;
                int m = 0;
                for (int k = 0; k < p->n; k++) {
                    if (!S->exec[p->preds[k]->id] || !edge_exec(S, p->preds[k], b)) {
                        changed = 1;
                        continue;
                    }
                    p->preds[m] = p->preds[k];
                    p->vals[m] = p->vals[k];
                    m++;
                }
                p->n = m;
            }
            if (i->dst && i->op != IR_CONST && i->op != IR_FCONST &&
                S->val[i->dst].state == CONST && !opt_has_side_effect(i)) {
                Val v = S->val[i->dst];
                IrType t = f->vreg_types[i->dst];
                if (i->op == IR_PHI) {
                    IrInst *c = ir_new_inst(IR_CONST, t);
                    c->dst = i->dst;
                    opt_make_const(c, t, v.imm, v.f);
                    opt_insert_before(b, after_phis, c);
                    opt_unlink(b, i);
                } else {
                    opt_make_const(i, t, v.imm, v.f);
                }
                changed = 1;
                continue;
            }
            if ((i->op == IR_BR || i->op == IR_SWITCH) && get(S, i->a).state == CONST) {
                Val c = get(S, i->a);
                IrBlock *to = i->op == IR_BR ? (c.imm ? i->target : i->target2)
                                             : switch_target(i, f->vreg_types[i->a], c.imm);
                if (!only_edge(S, b, to))
                    continue;
                i->op = IR_JMP;
                i->type = IT_VOID;
                i->a = 0;
                i->target = to;
                i->target2 = NULL;
                i->sw = NULL;
                changed = 1;
            }
        }
    }
    /* drop the blocks never executed */
    IrBlock head = {0};
    IrBlock *tail = &head;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        if (!S->exec[b->id]) {
            changed = 1;
            continue;
        }
        tail->next = b;
        tail = b;
    }
    tail->next = NULL;
    f->blocks = head.next;
    f->blocks_tail = tail;
    int id = 0;
    for (IrBlock *b = f->blocks; b; b = b->next)
        b->id = id++;
    f->nblocks = id;
    return changed;
}

int opt_sccp(IrFunc *f)
{
    if (!f->is_ssa)
        internal_error("function '%s': SCCP outside SSA", f->sym->name);
    Sccp S;
    setup(&S, f);
    solve(&S);
    int changed = rewrite(&S);
    for (int id = 0; id <= S.nblocks; id++)
        vec_free(&S.exec_preds[id]);
    free(S.exec_preds);
    vec_free(&S.flow);
    vec_free(&S.work);
    return changed;
}
