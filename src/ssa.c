/* The SSA passes of -O1 (vault/CONTRACT.md, sections 4.2 and 4.3):
 * promotion of scalar slots to SSA registers, dead code elimination,
 * simplification of the control flow graph, the way back out of SSA and
 * the SSA verifier.
 *
 * Promotion. A slot is promoted when every use of every address taken of
 * it (IR_SLOT_ADDR) is the address operand of a non-volatile load or store
 * of one scalar type whose size is the size of the slot, its object is not
 * volatile, and it is not an aggregate parameter (placed by the prologue).
 * Dominators come from the iterative algorithm of Cooper, Harvey and
 * Kennedy over the reverse postorder; dominance frontiers from the join
 * points walking up from each predecessor to the immediate dominator. Phi
 * nodes are placed on the iterated dominance frontier of the blocks that
 * store a variable, only where the variable is live on entry (pruned SSA:
 * liveness flows backwards from the blocks that read it before writing
 * it). Renaming walks the dominator tree keeping the current value of each
 * variable and an undo log; loads become that value and stores and the
 * address computations disappear. A read with no store on some path reads
 * zero: one constant per type at the start of the entry block.
 *
 * Leaving SSA. Each edge into a block with phi nodes from a block with
 * other successors is split (this covers the critical edges);
 * the phi nodes of a block become, on each incoming edge, one parallel
 * copy (all sources read before any destination is written), which is
 * sequentialized: a copy whose destination no other pending copy reads is
 * emitted first; when only cycles remain, one destination is saved in a
 * fresh register and its readers read the copy. Splitting solves the lost
 * copy problem and the parallel copy the swap problem.
 *
 * Determinism (section 2.8): blocks are visited in layout order or in
 * reverse postorder computed with successors in terminator order, slots in
 * id order, and nothing is indexed by address. Scratch memory lives in
 * fn_arena or in vectors freed before returning. */
#include "ir.h"

#include <string.h>

/* ---- instruction lists ---- */

static void unlink_inst(IrBlock *b, IrInst *i)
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

static void insert_before(IrBlock *b, IrInst *at, IrInst *i)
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

/* Renumbers the blocks in layout order and fixes the tail and count. */
static void renumber_blocks(IrFunc *f)
{
    int id = 0;
    IrBlock *tail = NULL;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        b->id = id++;
        tail = b;
    }
    f->blocks_tail = tail;
    f->nblocks = id;
}

/* ---- control flow graph ---- */

typedef struct Cfg {
    int n;               /* blocks, numbered 0 .. n-1 in layout order */
    IrBlock **block;     /* by id */
    IrBlock ***succs;    /* distinct successors, in terminator order */
    int *nsuccs;
    IrBlock ***preds;    /* distinct predecessors, in layout order */
    int *npreds;
    IrBlock **rpo;       /* reverse postorder from the entry */
    int nrpo;
    int *rpo_index;      /* by id; -1 if unreachable */
    int *idom;           /* by id: id of the immediate dominator (entry: itself) */
    int **children;      /* dominator tree, children in reverse postorder */
    int *nchildren;
    int *pre, *post;     /* dominator tree preorder and postorder numbers */
} Cfg;

/* Builds blocks, successors and predecessors; ids must be in layout order. */
static void cfg_edges(Cfg *g, IrFunc *f)
{
    renumber_blocks(f);
    int n = f->nblocks;
    memset(g, 0, sizeof *g);
    g->n = n;
    g->block = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(n + 1));
    g->succs = arena_alloc(&fn_arena, sizeof(IrBlock **) * (size_t)(n + 1));
    g->nsuccs = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    g->preds = arena_alloc(&fn_arena, sizeof(IrBlock **) * (size_t)(n + 1));
    g->npreds = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    int *seen = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    for (IrBlock *b = f->blocks; b; b = b->next) {
        g->block[b->id] = b;
        seen[b->id] = -1;
    }
    for (IrBlock *b = f->blocks; b; b = b->next) {
        int m = ir_successors(b, NULL, 0);
        IrBlock **all = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(m + 1));
        ir_successors(b, all, m);
        IrBlock **out = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(m + 1));
        int k = 0;
        for (int j = 0; j < m; j++) {
            if (seen[all[j]->id] == b->id)
                continue;
            seen[all[j]->id] = b->id;
            out[k++] = all[j];
            g->npreds[all[j]->id]++;
        }
        g->succs[b->id] = out;
        g->nsuccs[b->id] = k;
    }
    for (int id = 0; id < n; id++) {
        g->preds[id] = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(g->npreds[id] + 1));
        g->npreds[id] = 0;
    }
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (int k = 0; k < g->nsuccs[b->id]; k++) {
            IrBlock *s = g->succs[b->id][k];
            g->preds[s->id][g->npreds[s->id]++] = b;
        }
}

typedef struct DfsFrame {
    IrBlock *b;
    int next;
} DfsFrame;

/* Reverse postorder of the blocks reachable from the entry. */
static void cfg_rpo(Cfg *g, IrFunc *f)
{
    int n = g->n;
    g->rpo = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(n + 1));
    g->rpo_index = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    unsigned char *visited = arena_alloc(&fn_arena, (size_t)(n + 1));
    IrBlock **post = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(n + 1));
    int npost = 0;
    Vec(DfsFrame) stack = {0};
    visited[f->entry->id] = 1;
    vec_push(&stack, ((DfsFrame){f->entry, 0}));
    while (stack.len) {
        DfsFrame *top = &vec_last(&stack);
        IrBlock *b = top->b;
        if (top->next < g->nsuccs[b->id]) {
            IrBlock *s = g->succs[b->id][top->next++];
            if (!visited[s->id]) {
                visited[s->id] = 1;
                vec_push(&stack, ((DfsFrame){s, 0}));
            }
            continue;
        }
        post[npost++] = b;
        stack.len--;
    }
    vec_free(&stack);
    for (int id = 0; id < n; id++)
        g->rpo_index[id] = -1;
    g->nrpo = npost;
    for (int k = 0; k < npost; k++) {
        g->rpo[k] = post[npost - 1 - k];
        g->rpo_index[g->rpo[k]->id] = k;
    }
}

static int intersect(Cfg *g, int a, int b)
{
    while (a != b) {
        while (g->rpo_index[a] > g->rpo_index[b])
            a = g->idom[a];
        while (g->rpo_index[b] > g->rpo_index[a])
            b = g->idom[b];
    }
    return a;
}

/* Immediate dominators (Cooper, Harvey and Kennedy, "A Simple, Fast
 * Dominance Algorithm"), the dominator tree and its numbering. */
static void cfg_dominators(Cfg *g, IrFunc *f)
{
    int n = g->n;
    int entry = f->entry->id;
    g->idom = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    for (int id = 0; id < n; id++)
        g->idom[id] = -1;
    g->idom[entry] = entry;
    for (int changed = 1; changed;) {
        changed = 0;
        for (int k = 1; k < g->nrpo; k++) {
            IrBlock *b = g->rpo[k];
            int nd = -1;
            for (int p = 0; p < g->npreds[b->id]; p++) {
                int q = g->preds[b->id][p]->id;
                if (g->idom[q] < 0)
                    continue;
                nd = nd < 0 ? q : intersect(g, q, nd);
            }
            if (nd != g->idom[b->id]) {
                g->idom[b->id] = nd;
                changed = 1;
            }
        }
    }

    g->nchildren = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    g->children = arena_alloc(&fn_arena, sizeof(int *) * (size_t)(n + 1));
    for (int k = 1; k < g->nrpo; k++)
        g->nchildren[g->idom[g->rpo[k]->id]]++;
    for (int id = 0; id < n; id++) {
        g->children[id] = arena_alloc(&fn_arena, sizeof(int) * (size_t)(g->nchildren[id] + 1));
        g->nchildren[id] = 0;
    }
    for (int k = 1; k < g->nrpo; k++) {
        int b = g->rpo[k]->id, d = g->idom[b];
        g->children[d][g->nchildren[d]++] = b;
    }

    g->pre = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    g->post = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    int clock = 0;
    Vec(DfsFrame) stack = {0};
    g->pre[entry] = clock++;
    vec_push(&stack, ((DfsFrame){f->entry, 0}));
    while (stack.len) {
        DfsFrame *top = &vec_last(&stack);
        int b = top->b->id;
        if (top->next < g->nchildren[b]) {
            int c = g->children[b][top->next++];
            g->pre[c] = clock++;
            vec_push(&stack, ((DfsFrame){g->block[c], 0}));
            continue;
        }
        g->post[b] = clock++;
        stack.len--;
    }
    vec_free(&stack);
}

/* Whether block a dominates block b (both reachable). */
static int dominates(Cfg *g, int a, int b)
{
    return g->pre[a] <= g->pre[b] && g->post[b] <= g->post[a];
}

/* ---- phi nodes ---- */

static int is_phi(IrInst *i)
{
    return i && i->op == IR_PHI;
}

static int phi_index(IrInst *phi, IrBlock *pred)
{
    for (int k = 0; k < phi->phi->n; k++)
        if (phi->phi->preds[k] == pred)
            return k;
    return -1;
}

/* Drops the operands of the phi nodes of `b` that come from `pred`. */
static void phi_remove_pred(IrBlock *b, IrBlock *pred)
{
    for (IrInst *i = b->first; is_phi(i); i = i->next) {
        IrPhi *p = i->phi;
        int m = 0;
        for (int k = 0; k < p->n; k++) {
            if (p->preds[k] == pred)
                continue;
            p->preds[m] = p->preds[k];
            p->vals[m] = p->vals[k];
            m++;
        }
        p->n = m;
    }
}

static void phi_replace_pred(IrBlock *b, IrBlock *from, IrBlock *to)
{
    for (IrInst *i = b->first; is_phi(i); i = i->next)
        for (int k = 0; k < i->phi->n; k++)
            if (i->phi->preds[k] == from)
                i->phi->preds[k] = to;
}

/* Makes every edge of the terminator of `b` to `from` go to `to`;
 * returns whether there was one. */
static int replace_target(IrBlock *b, IrBlock *from, IrBlock *to)
{
    IrInst *t = b->last;
    int n = 0;
    if ((t->op == IR_JMP || t->op == IR_BR) && t->target == from) {
        t->target = to;
        n++;
    }
    if (t->op == IR_BR && t->target2 == from) {
        t->target2 = to;
        n++;
    }
    if (t->op == IR_SWITCH) {
        for (int64_t k = 0; k < t->sw->n; k++)
            if (t->sw->targets[k] == from) {
                t->sw->targets[k] = to;
                n++;
            }
        if (t->sw->dflt == from) {
            t->sw->dflt = to;
            n++;
        }
    }
    return n > 0;
}

/* Turns the terminator of `b` into a jump to `to`. */
static void make_jump(IrBlock *b, IrBlock *to)
{
    IrInst *t = b->last;
    t->op = IR_JMP;
    t->type = IT_VOID;
    t->a = 0;
    t->target = to;
    t->target2 = NULL;
    t->sw = NULL;
}

/* ---- value replacement ---- */

typedef struct Repl {
    int *to; /* by vreg: replacement, or 0 */
    int n;
    int any;
} Repl;

static void repl_init(Repl *r, IrFunc *f)
{
    r->n = f->nvregs;
    r->to = arena_alloc(&fn_arena, sizeof(int) * (size_t)(r->n + 1));
    r->any = 0;
}

static int repl_resolve(const Repl *r, int v)
{
    while (v > 0 && v < r->n && r->to[v])
        v = r->to[v];
    return v;
}

static void repl_set(Repl *r, int from, int to)
{
    r->to[from] = to;
    r->any = 1;
}

static void repl_use(int *use, void *ctx)
{
    *use = repl_resolve(ctx, *use);
}

static void repl_apply(Repl *r, IrFunc *f)
{
    if (!r->any)
        return;
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next)
            ir_map_uses(i, repl_use, r);
    memset(r->to, 0, sizeof(int) * (size_t)(r->n + 1));
    r->any = 0;
}

/* ---- promotion ---- */

typedef Vec(int) IntVec;

typedef struct Var {
    IrSlot *slot;
    IrType type;
    IntVec defs; /* blocks that store it, in layout order */
    IntVec uses; /* blocks that read it before storing it */
} Var;

typedef struct Undo {
    int var;
    int old;
} Undo;

typedef struct Promote {
    IrFunc *f;
    Cfg g;
    Var *vars;
    int nvars;
    int *var_of_slot;   /* by slot id: variable, or -1 */
    int *var_of_addr;   /* by vreg: variable whose address it is, or -1 */
    int naddr;          /* vregs covered by var_of_addr */
    int *cur;           /* by variable: current value, 0 if none */
    Vec(Undo) undo;
    int undef[IT_F80 + 1];
    Repl repl;
} Promote;

static int addr_var(Promote *P, int v)
{
    return v > 0 && v < P->naddr ? P->var_of_addr[v] : -1;
}

/* Slot candidates: 0 unknown, 1 promotable so far with `type`, -1 not. */
typedef struct SlotUse {
    int state;
    IrType type;
} SlotUse;

static void escape_use(int *use, void *ctx)
{
    void **c = ctx;
    Promote *P = c[0];
    SlotUse *su = c[1];
    int *slot_of_addr = c[2];
    int v = *use;
    if (v > 0 && v < P->naddr && slot_of_addr[v] >= 0)
        su[slot_of_addr[v]].state = -1;
}

static void note_access(SlotUse *su, IrType t, int vol)
{
    if (su->state < 0)
        return;
    if (vol || (su->state == 1 && su->type != t)) {
        su->state = -1;
        return;
    }
    su->state = 1;
    su->type = t;
}

/* Chooses the variables to promote. */
static void find_vars(Promote *P)
{
    IrFunc *f = P->f;
    P->naddr = f->nvregs;
    int *slot_of_addr = arena_alloc(&fn_arena, sizeof(int) * (size_t)(P->naddr + 1));
    for (int v = 0; v < P->naddr; v++)
        slot_of_addr[v] = -1;
    SlotUse *su = arena_alloc(&fn_arena, sizeof(SlotUse) * (size_t)(f->nslots + 1));
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next)
            if (i->op == IR_SLOT_ADDR)
                slot_of_addr[i->dst] = i->slot->id;
    void *ctx[3] = {P, su, slot_of_addr};
    for (IrBlock *b = f->blocks; b; b = b->next) {
        for (IrInst *i = b->first; i; i = i->next) {
            if (i->op == IR_LOAD && slot_of_addr[i->a] >= 0) {
                note_access(&su[slot_of_addr[i->a]], i->type, i->vol);
                continue;
            }
            if (i->op == IR_STORE && slot_of_addr[i->a] >= 0) {
                note_access(&su[slot_of_addr[i->a]], i->type, i->vol);
                int b2 = i->b;
                if (b2 > 0 && b2 < P->naddr && slot_of_addr[b2] >= 0)
                    su[slot_of_addr[b2]].state = -1; /* an address stored */
                continue;
            }
            ir_map_uses(i, escape_use, ctx);
        }
    }
    for (int k = 0; k < f->nparams; k++)
        if (f->params[k].by_mem)
            su[f->params[k].slot->id].state = -1;

    P->var_of_slot = arena_alloc(&fn_arena, sizeof(int) * (size_t)(f->nslots + 1));
    P->vars = arena_alloc(&fn_arena, sizeof(Var) * (size_t)(f->nslots + 1));
    for (IrSlot *s = f->slots; s; s = s->next) {
        SlotUse *u = &su[s->id];
        int ok = u->state == 1 && ir_type_size(u->type) == s->size &&
                 !(s->var && s->var->type && (s->var->type->quals & Q_VOLATILE));
        P->var_of_slot[s->id] = ok ? P->nvars : -1;
        if (ok) {
            Var *v = &P->vars[P->nvars++];
            v->slot = s;
            v->type = u->type;
        }
    }
    P->var_of_addr = arena_alloc(&fn_arena, sizeof(int) * (size_t)(P->naddr + 1));
    for (int v = 0; v < P->naddr; v++)
        P->var_of_addr[v] = slot_of_addr[v] >= 0 ? P->var_of_slot[slot_of_addr[v]] : -1;
}

/* Blocks that store each variable and blocks that read it first. */
static void find_def_use(Promote *P)
{
    int *last = arena_alloc(&fn_arena, sizeof(int) * (size_t)(P->nvars + 1));
    int *used = arena_alloc(&fn_arena, sizeof(int) * (size_t)(P->nvars + 1));
    for (int v = 0; v < P->nvars; v++)
        last[v] = used[v] = -1;
    for (IrBlock *b = P->f->blocks; b; b = b->next) {
        for (IrInst *i = b->first; i; i = i->next) {
            if (i->op != IR_LOAD && i->op != IR_STORE)
                continue;
            int v = addr_var(P, i->a);
            if (v < 0)
                continue;
            if (i->op == IR_STORE) {
                if (last[v] != b->id) {
                    last[v] = b->id;
                    vec_push(&P->vars[v].defs, b->id);
                }
            } else if (last[v] != b->id && used[v] != b->id) {
                used[v] = b->id;
                vec_push(&P->vars[v].uses, b->id);
            }
        }
    }
}

static IntVec *dominance_frontiers(Cfg *g)
{
    IntVec *df = xcalloc((size_t)(g->n + 1), sizeof(IntVec));
    int *stamp = arena_alloc(&fn_arena, sizeof(int) * (size_t)(g->n + 1));
    for (int id = 0; id < g->n; id++)
        stamp[id] = -1;
    for (int k = 0; k < g->nrpo; k++) {
        int b = g->rpo[k]->id;
        if (g->npreds[b] < 2)
            continue;
        for (int p = 0; p < g->npreds[b]; p++) {
            int runner = g->preds[b][p]->id;
            if (g->rpo_index[runner] < 0)
                continue;
            while (runner != g->idom[b]) {
                /* every predecessor of b is walked before the next b, so
                 * stamp holding b means b is already in the frontier */
                if (stamp[runner] != b) {
                    vec_push(&df[runner], b);
                    stamp[runner] = b;
                }
                runner = g->idom[runner];
            }
        }
    }
    return df;
}

static IrInst *new_phi(IrFunc *f, IrType t, IrBlock **preds, int n)
{
    IrInst *i = ir_new_inst(IR_PHI, t);
    i->dst = ir_new_vreg(f, t);
    i->phi = arena_alloc(&fn_arena, sizeof(IrPhi));
    i->phi->n = n;
    i->phi->preds = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(n + 1));
    i->phi->vals = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    memcpy(i->phi->preds, preds, sizeof(IrBlock *) * (size_t)n);
    return i;
}

/* Pruned phi placement on the iterated dominance frontier. */
static void place_phis(Promote *P)
{
    Cfg *g = &P->g;
    int n = g->n;
    IntVec *df = dominance_frontiers(g);
    int *live = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    int *def = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    int *has_phi = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    int *queued = arena_alloc(&fn_arena, sizeof(int) * (size_t)(n + 1));
    IrInst **last_phi = arena_alloc(&fn_arena, sizeof(IrInst *) * (size_t)(n + 1));
    for (int id = 0; id < n; id++)
        live[id] = def[id] = has_phi[id] = queued[id] = -1;
    IntVec work = {0};
    for (int v = 0; v < P->nvars; v++) {
        Var *var = &P->vars[v];
        for (size_t k = 0; k < var->defs.len; k++)
            def[var->defs.data[k]] = v;
        /* live on entry: backwards from the upward-exposed reads */
        work.len = 0;
        for (size_t k = 0; k < var->uses.len; k++) {
            live[var->uses.data[k]] = v;
            vec_push(&work, var->uses.data[k]);
        }
        while (work.len) {
            int b = vec_pop(&work);
            for (int p = 0; p < g->npreds[b]; p++) {
                int q = g->preds[b][p]->id;
                if (live[q] == v || def[q] == v)
                    continue;
                live[q] = v;
                vec_push(&work, q);
            }
        }
        work.len = 0;
        for (size_t k = 0; k < var->defs.len; k++) {
            queued[var->defs.data[k]] = v;
            vec_push(&work, var->defs.data[k]);
        }
        /* The worklist is processed from a fixed initial order, so the
         * set of phis is the same each run; their order inside a block
         * is the variable order. */
        while (work.len) {
            int x = vec_pop(&work);
            for (size_t k = 0; k < df[x].len; k++) {
                int y = df[x].data[k];
                if (has_phi[y] == v || live[y] != v)
                    continue;
                has_phi[y] = v;
                IrBlock *yb = g->block[y];
                IrInst *phi = new_phi(P->f, var->type, g->preds[y], g->npreds[y]);
                phi->slot = var->slot; /* marks the variable until renaming ends */
                IrInst *after = last_phi[y];
                insert_before(yb, after ? after->next : yb->first, phi);
                last_phi[y] = phi;
                if (queued[y] != v) {
                    queued[y] = v;
                    vec_push(&work, y);
                }
            }
        }
    }
    vec_free(&work);
    for (int id = 0; id < n; id++)
        vec_free(&df[id]);
    free(df);
}

/* The value of a read with no store before it: zero of type t. */
static int undef_value(Promote *P, IrType t)
{
    if (P->undef[t])
        return P->undef[t];
    IrInst *i;
    if (ir_type_is_float(t)) {
        i = ir_new_inst(IR_FCONST, t);
        i->fimm = 0;
    } else {
        i = ir_new_inst(IR_CONST, t);
    }
    i->dst = ir_new_vreg(P->f, t);
    IrBlock *e = P->f->entry;
    IrInst *at = e->first;
    while (is_phi(at))
        at = at->next;
    insert_before(e, at, i);
    P->undef[t] = i->dst;
    return i->dst;
}

static int current(Promote *P, int v)
{
    return P->cur[v] ? P->cur[v] : undef_value(P, P->vars[v].type);
}

static void set_current(Promote *P, int v, int val)
{
    vec_push(&P->undo, ((Undo){v, P->cur[v]}));
    P->cur[v] = val;
}

static void rename_block(Promote *P, IrBlock *b)
{
    Cfg *g = &P->g;
    IrInst *next;
    for (IrInst *i = b->first; i; i = next) {
        next = i->next;
        if (i->op == IR_PHI) {
            if (i->slot)
                set_current(P, P->var_of_slot[i->slot->id], i->dst);
            continue;
        }
        ir_map_uses(i, repl_use, &P->repl);
        if (i->op == IR_SLOT_ADDR && P->var_of_slot[i->slot->id] >= 0) {
            unlink_inst(b, i);
            continue;
        }
        if (i->op == IR_LOAD) {
            int v = addr_var(P, i->a);
            if (v >= 0) {
                repl_set(&P->repl, i->dst, current(P, v));
                unlink_inst(b, i);
            }
            continue;
        }
        if (i->op == IR_STORE) {
            int v = addr_var(P, i->a);
            if (v >= 0) {
                set_current(P, v, i->b);
                unlink_inst(b, i);
            }
        }
    }
    for (int k = 0; k < g->nsuccs[b->id]; k++) {
        IrBlock *s = g->succs[b->id][k];
        int idx = -1;
        for (IrInst *i = s->first; is_phi(i); i = i->next) {
            if (!i->slot)
                continue;
            if (idx < 0)
                idx = phi_index(i, b);
            i->phi->vals[idx] = current(P, P->var_of_slot[i->slot->id]);
        }
    }
}

/* Renaming in preorder of the dominator tree, undoing each block's
 * definitions when its subtree is done. */
static void rename_vars(Promote *P)
{
    Cfg *g = &P->g;
    P->cur = arena_alloc(&fn_arena, sizeof(int) * (size_t)(P->nvars + 1));
    typedef struct Frame {
        int b;
        int next;
        size_t mark;
    } Frame;
    Vec(Frame) stack = {0};
    int entry = P->f->entry->id;
    vec_push(&stack, ((Frame){entry, 0, P->undo.len}));
    rename_block(P, g->block[entry]);
    while (stack.len) {
        Frame *top = &vec_last(&stack);
        if (top->next < g->nchildren[top->b]) {
            int c = g->children[top->b][top->next++];
            vec_push(&stack, ((Frame){c, 0, P->undo.len}));
            rename_block(P, g->block[c]);
            continue;
        }
        while (P->undo.len > top->mark) {
            Undo u = vec_pop(&P->undo);
            P->cur[u.var] = u.old;
        }
        stack.len--;
    }
    vec_free(&stack);
    vec_free(&P->undo);
}

/* Removes the slots for which `drop` is set and renumbers the rest. */
static void drop_slots(IrFunc *f, const unsigned char *drop)
{
    IrSlot head = {0};
    IrSlot *tail = &head;
    int id = 0;
    for (IrSlot *s = f->slots; s; s = s->next) {
        if (drop[s->id])
            continue;
        tail->next = s;
        tail = s;
    }
    tail->next = NULL;
    for (IrSlot *s = head.next; s; s = s->next)
        s->id = id++;
    f->slots = head.next;
    f->slots_tail = head.next ? tail : NULL;
    f->nslots = id;
}

/* A fresh entry block when the first block is a jump target: the entry
 * of an SSA function has no predecessors. */
static void ensure_entry_without_preds(IrFunc *f)
{
    int has_pred = 0;
    for (IrBlock *b = f->blocks; b && !has_pred; b = b->next) {
        int m = ir_successors(b, NULL, 0);
        IrBlock **all = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(m + 1));
        ir_successors(b, all, m);
        for (int k = 0; k < m; k++)
            if (all[k] == f->entry)
                has_pred = 1;
    }
    if (!has_pred)
        return;
    IrBlock *e = ir_new_block(f);
    IrInst *j = ir_new_inst(IR_JMP, IT_VOID);
    j->target = f->entry;
    ir_append(e, j);
    e->placed = 1;
    e->next = f->blocks;
    f->blocks = e;
    f->entry = e;
    renumber_blocks(f);
}

int ssa_build(IrFunc *f)
{
    ensure_entry_without_preds(f);
    Promote P;
    memset(&P, 0, sizeof P);
    P.f = f;
    f->is_ssa = 1;
    find_vars(&P);
    if (P.nvars == 0)
        return 0;
    cfg_edges(&P.g, f);
    cfg_rpo(&P.g, f);
    cfg_dominators(&P.g, f);
    find_def_use(&P);
    repl_init(&P.repl, f);
    place_phis(&P);
    rename_vars(&P);
    for (int v = 0; v < P.nvars; v++) {
        vec_free(&P.vars[v].defs);
        vec_free(&P.vars[v].uses);
    }
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; is_phi(i); i = i->next)
            i->slot = NULL;
    /* On a second promotion the phi nodes already there were skipped by
     * renaming: their operands that read a removed load now read its
     * value. */
    repl_apply(&P.repl, f);
    unsigned char *drop = arena_alloc(&fn_arena, (size_t)(f->nslots + 1));
    for (IrSlot *s = f->slots; s; s = s->next)
        drop[s->id] = P.var_of_slot[s->id] >= 0;
    drop_slots(f, drop);
    return P.nvars;
}

/* ---- dead code elimination ---- */

static int has_side_effect(IrInst *i)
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

typedef struct Dce {
    IrInst **def;
    int ndef;
    Vec(IrInst *) work;
} Dce;

static void dce_use(int *use, void *ctx)
{
    Dce *d = ctx;
    int v = *use;
    if (v <= 0 || v >= d->ndef || !d->def[v])
        return;
    IrInst *i = d->def[v];
    if (!i->mark) {
        i->mark = 1;
        vec_push(&d->work, i);
    }
}

int ssa_dce(IrFunc *f)
{
    if (!f->is_ssa)
        internal_error("function '%s': dead code elimination outside SSA", f->sym->name);
    Dce d = {0};
    d.ndef = f->nvregs;
    d.def = arena_alloc(&fn_arena, sizeof(IrInst *) * (size_t)(d.ndef + 1));
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next) {
            i->mark = 0;
            if (i->dst)
                d.def[i->dst] = i;
        }
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next)
            if (has_side_effect(i)) {
                i->mark = 1;
                vec_push(&d.work, i);
            }
    while (d.work.len) {
        IrInst *i = vec_pop(&d.work);
        ir_map_uses(i, dce_use, &d);
    }
    vec_free(&d.work);

    int changed = 0;
    unsigned char *used = arena_alloc(&fn_arena, (size_t)(f->nslots + 1));
    for (IrBlock *b = f->blocks; b; b = b->next) {
        IrInst *next;
        for (IrInst *i = b->first; i; i = next) {
            next = i->next;
            if (!i->mark) {
                unlink_inst(b, i);
                changed = 1;
                continue;
            }
            i->mark = 0;
            if (i->op == IR_SLOT_ADDR)
                used[i->slot->id] = 1;
        }
    }
    for (int k = 0; k < f->nparams; k++)
        if (f->params[k].by_mem)
            used[f->params[k].slot->id] = 1;
    unsigned char *drop = arena_alloc(&fn_arena, (size_t)(f->nslots + 1));
    for (IrSlot *s = f->slots; s; s = s->next) {
        drop[s->id] = !used[s->id];
        changed |= drop[s->id];
    }
    drop_slots(f, drop);
    return changed;
}

/* ---- control flow simplification ---- */

/* Branches on constants and with a single destination become jumps. */
static int fold_branches(IrFunc *f)
{
    IrInst **def = arena_alloc(&fn_arena, sizeof(IrInst *) * (size_t)(f->nvregs + 1));
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next)
            if (i->dst)
                def[i->dst] = i;
    int changed = 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        IrInst *t = b->last;
        IrBlock *to = NULL;
        IrInst *c = t->a > 0 ? def[t->a] : NULL;
        int known = c && c->op == IR_CONST;
        if (t->op == IR_BR) {
            if (t->target == t->target2)
                to = t->target;
            else if (known)
                to = c->imm ? t->target : t->target2;
        } else if (t->op == IR_SWITCH) {
            IrSwitch *sw = t->sw;
            int same = 1;
            for (int64_t k = 0; k < sw->n; k++)
                if (sw->targets[k] != sw->dflt)
                    same = 0;
            if (same) {
                to = sw->dflt;
            } else if (known) {
                uint64_t off = (uint64_t)c->imm - (uint64_t)sw->lo;
                if (c->type == IT_I32)
                    off = (uint32_t)off;
                to = off < (uint64_t)sw->n ? sw->targets[off] : sw->dflt;
            }
        }
        if (!to)
            continue;
        int m = ir_successors(b, NULL, 0);
        IrBlock **all = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)(m + 1));
        ir_successors(b, all, m);
        for (int k = 0; k < m; k++) {
            int dup = all[k] == to;
            for (int j = 0; j < k && !dup; j++)
                dup = all[j] == all[k];
            if (!dup)
                phi_remove_pred(all[k], b);
        }
        make_jump(b, to);
        changed = 1;
    }
    return changed;
}

/* Removes unreachable blocks and their phi operands. */
static int remove_unreachable(IrFunc *f)
{
    Cfg g;
    cfg_edges(&g, f);
    cfg_rpo(&g, f);
    if (g.nrpo == g.n)
        return 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        if (g.rpo_index[b->id] >= 0)
            continue;
        for (int k = 0; k < g.nsuccs[b->id]; k++)
            phi_remove_pred(g.succs[b->id][k], b);
    }
    IrBlock head = {0};
    IrBlock *tail = &head;
    for (IrBlock *b = f->blocks; b; b = b->next)
        if (g.rpo_index[b->id] >= 0) {
            tail->next = b;
            tail = b;
        }
    tail->next = NULL;
    f->blocks = head.next;
    renumber_blocks(f);
    return 1;
}

/* Phi nodes with one operand become that operand. */
static int remove_single_phis(IrFunc *f, Repl *r)
{
    int changed = 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        IrInst *next;
        for (IrInst *i = b->first; is_phi(i); i = next) {
            next = i->next;
            if (i->phi->n != 1)
                continue;
            repl_set(r, i->dst, repl_resolve(r, i->phi->vals[0]));
            unlink_inst(b, i);
            changed = 1;
        }
    }
    return changed;
}

/* Edges to a block that only jumps elsewhere go straight there, when the
 * destination has no phi nodes. */
static int thread_jumps(IrFunc *f)
{
    Cfg g;
    cfg_edges(&g, f);
    int changed = 0;
    for (IrBlock *j = f->blocks; j; j = j->next) {
        if (j == f->entry || j->first != j->last || j->last->op != IR_JMP)
            continue;
        IrBlock *t = j->last->target;
        if (t == j || is_phi(t->first))
            continue;
        for (int p = 0; p < g.npreds[j->id]; p++) {
            IrBlock *pb = g.preds[j->id][p];
            if (pb != j && replace_target(pb, j, t))
                changed = 1;
        }
    }
    return changed;
}

/* A block ending in a jump to a block with no other predecessor absorbs
 * it. */
static int merge_blocks(IrFunc *f, Repl *r)
{
    Cfg g;
    cfg_edges(&g, f);
    unsigned char *gone = arena_alloc(&fn_arena, (size_t)(g.n + 1));
    int changed = 0;
    for (IrBlock *a = f->blocks; a; a = a->next) {
        if (gone[a->id])
            continue;
        for (;;) {
            IrInst *t = a->last;
            if (t->op != IR_JMP)
                break;
            IrBlock *b = t->target;
            if (b == a || b == f->entry || g.npreds[b->id] != 1)
                break;
            IrInst *next;
            for (IrInst *i = b->first; is_phi(i); i = next) {
                next = i->next;
                repl_set(r, i->dst, repl_resolve(r, i->phi->vals[0]));
                unlink_inst(b, i);
            }
            unlink_inst(a, t);
            for (IrInst *i = b->first; i; i = next) {
                next = i->next;
                unlink_inst(b, i);
                ir_append(a, i);
            }
            for (int k = 0; k < g.nsuccs[b->id]; k++)
                phi_replace_pred(g.succs[b->id][k], b, a);
            /* a takes b's successors; their predecessor counts stay */
            g.succs[a->id] = g.succs[b->id];
            g.nsuccs[a->id] = g.nsuccs[b->id];
            gone[b->id] = 1;
            changed = 1;
        }
    }
    if (!changed)
        return 0;
    IrBlock head = {0};
    IrBlock *tail = &head;
    for (IrBlock *b = f->blocks; b; b = b->next)
        if (!gone[b->id]) {
            tail->next = b;
            tail = b;
        }
    tail->next = NULL;
    f->blocks = head.next;
    renumber_blocks(f);
    return 1;
}

int ssa_simplify_cfg(IrFunc *f)
{
    Repl r;
    repl_init(&r, f);
    int any = 0;
    for (int changed = 1; changed;) {
        changed = 0;
        changed |= fold_branches(f);
        changed |= remove_unreachable(f);
        changed |= remove_single_phis(f, &r);
        repl_apply(&r, f);
        changed |= thread_jumps(f);
        changed |= remove_unreachable(f);
        changed |= merge_blocks(f, &r);
        repl_apply(&r, f);
        any |= changed;
    }
    renumber_blocks(f);
    return any;
}

/* ---- leaving SSA ---- */

static void emit_copy(IrFunc *f, IrBlock *b, int dst, int src)
{
    IrInst *c = ir_new_inst(IR_COPY, f->vreg_types[dst]);
    c->dst = dst;
    c->a = src;
    insert_before(b, b->last, c);
}

/* Emits the parallel copy dst[k] = src[k] before the terminator of b. */
static void sequentialize(IrFunc *f, IrBlock *b, int *dst, int *src, int n)
{
    unsigned char *pending = arena_alloc(&fn_arena, (size_t)(n + 1));
    int left = 0;
    for (int k = 0; k < n; k++) {
        pending[k] = dst[k] != src[k];
        left += pending[k];
    }
    while (left) {
        int progress = 0;
        for (int k = 0; k < n; k++) {
            if (!pending[k])
                continue;
            int read = 0;
            for (int j = 0; j < n && !read; j++)
                read = pending[j] && j != k && src[j] == dst[k];
            if (read)
                continue;
            emit_copy(f, b, dst[k], src[k]);
            pending[k] = 0;
            left--;
            progress = 1;
        }
        if (progress || !left)
            continue;
        /* only cycles remain: save one destination and redirect its readers */
        int k = 0;
        while (!pending[k])
            k++;
        int t = ir_new_vreg(f, f->vreg_types[dst[k]]);
        emit_copy(f, b, t, dst[k]);
        for (int j = 0; j < n; j++)
            if (pending[j] && src[j] == dst[k])
                src[j] = t;
    }
}

static IrBlock *split_edge(IrFunc *f, IrBlock *from, IrBlock *to)
{
    IrBlock *s = ir_new_block(f);
    IrInst *j = ir_new_inst(IR_JMP, IT_VOID);
    j->target = to;
    ir_append(s, j);
    s->placed = 1;
    s->next = from->next;
    from->next = s;
    replace_target(from, to, s);
    phi_replace_pred(to, from, s);
    return s;
}

void ssa_destroy(IrFunc *f)
{
    Cfg g;
    cfg_edges(&g, f);
    int nb = g.n;
    for (int id = 0; id < nb; id++) {
        IrBlock *b = g.block[id];
        if (!is_phi(b->first))
            continue;
        int nphi = 0;
        for (IrInst *i = b->first; is_phi(i); i = i->next)
            nphi++;
        int *dst = arena_alloc(&fn_arena, sizeof(int) * (size_t)(nphi + 1));
        int *src = arena_alloc(&fn_arena, sizeof(int) * (size_t)(nphi + 1));
        for (int p = 0; p < g.npreds[id]; p++) {
            IrBlock *pred = g.preds[id][p];
            IrBlock *at = pred;
            /* Copies at the end of a block that branches elsewhere too
             * would clobber the phi results on the other way out (the
             * lost copy problem): such an edge gets a block of its own. */
            if (g.nsuccs[pred->id] > 1)
                at = split_edge(f, pred, b);
            else if (pred->last->op != IR_JMP)
                make_jump(pred, b); /* every edge of it goes to b */
            int k = 0;
            for (IrInst *i = b->first; is_phi(i); i = i->next, k++) {
                int idx = phi_index(i, at);
                if (idx < 0)
                    internal_error("function '%s': phi without an operand for an edge",
                                   f->sym->name);
                dst[k] = i->dst;
                src[k] = i->phi->vals[idx];
            }
            sequentialize(f, at, dst, src, nphi);
        }
        while (is_phi(b->first))
            unlink_inst(b, b->first);
    }
    renumber_blocks(f);
    f->is_ssa = 0;
    f->multi_def = 1;
}

/* ---- verifier ---- */

typedef struct SsaCheck {
    IrFunc *f;
    Cfg g;
    int *def_block; /* by vreg: block id, -1 for a parameter */
    int *def_pos;   /* by vreg: position in its block */
    IrBlock *block;
    IrInst *inst;
    int pos;
} SsaCheck;

static _Noreturn void sfail(SsaCheck *c, const char *msg)
{
    internal_error("SSA verifier: function '%s', block .b%d, %s: %s", c->f->sym->name,
                   c->block ? c->block->id : -1, c->inst ? ir_op_name(c->inst->op) : "-", msg);
}

/* Whether the definition of v is available at position pos of block b
 * (pos -1: at the end of b). */
static int available(SsaCheck *c, int v, int b, int pos)
{
    int db = c->def_block[v];
    if (db < 0)
        return 1;
    if (db == b)
        return pos < 0 || c->def_pos[v] < pos;
    return dominates(&c->g, db, b);
}

static void check_use(int *use, void *ctx)
{
    SsaCheck *c = ctx;
    if (!available(c, *use, c->block->id, c->pos))
        sfail(c, "use not dominated by its definition");
}

void ssa_verify(IrFunc *f)
{
    if (!f->is_ssa)
        internal_error("SSA verifier: function '%s' is not in SSA form", f->sym->name);
    ir_verify_func(f);
    SsaCheck c;
    memset(&c, 0, sizeof c);
    c.f = f;
    cfg_edges(&c.g, f);
    cfg_rpo(&c.g, f);
    if (c.g.nrpo != c.g.n)
        sfail(&c, "unreachable block");
    if (c.g.npreds[f->entry->id])
        sfail(&c, "the entry block has predecessors");
    cfg_dominators(&c.g, f);
    c.def_block = arena_alloc(&fn_arena, sizeof(int) * (size_t)(f->nvregs + 1));
    c.def_pos = arena_alloc(&fn_arena, sizeof(int) * (size_t)(f->nvregs + 1));
    for (int v = 0; v < f->nvregs; v++)
        c.def_block[v] = -1;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        int pos = 0;
        for (IrInst *i = b->first; i; i = i->next, pos++)
            if (i->dst) {
                c.def_block[i->dst] = b->id;
                c.def_pos[i->dst] = pos;
            }
    }
    for (IrBlock *b = f->blocks; b; b = b->next) {
        c.block = b;
        int pos = 0;
        for (IrInst *i = b->first; i; i = i->next, pos++) {
            c.inst = i;
            c.pos = pos;
            if (i->op != IR_PHI) {
                ir_map_uses(i, check_use, &c);
                continue;
            }
            if (i->phi->n != c.g.npreds[b->id])
                sfail(&c, "phi operands do not match the predecessors");
            for (int k = 0; k < i->phi->n; k++) {
                IrBlock *p = i->phi->preds[k];
                int found = 0;
                for (int q = 0; q < c.g.npreds[b->id]; q++)
                    found += c.g.preds[b->id][q] == p;
                if (!found || phi_index(i, p) != k)
                    sfail(&c, "phi operand for a block that is not a predecessor, or twice");
                if (!available(&c, i->phi->vals[k], p->id, -1))
                    sfail(&c, "phi operand not available at the end of its predecessor");
            }
        }
    }
}
