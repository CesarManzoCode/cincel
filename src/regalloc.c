/* Register allocation for -O1 (vault/CONTRACT.md, sections 2.7, 2.9, 4.2
 * and 4.3, step 7): graph coloring after Chaitin and Briggs, with the
 * iterated conservative coalescing of George and Appel, over the MIR that
 * x86.c selects.
 *
 * Nodes 0 .. R_NUM-1 of the interference graph are the physical registers
 * (precolored); node R_NUM + v is virtual register v. General and vector
 * registers are two classes that never interfere: 14 general registers
 * (all but %rsp and %rbp) and the 16 vector registers. x87 virtual
 * registers keep their memory homes. The fixed registers come from the
 * physical operands and the implicit uses and defs of each instruction
 * (arguments and results, %rdx:%rax of a division, %cl of a variable
 * shift, the string moves, every caller-saved register at a call), so a
 * value live across a call interferes with all of those and ends in a
 * callee-saved register or in a spill slot.
 *
 * Each round:
 *  1. liveness by backward data flow; the bit sets per block cover only
 *     the nodes read before written in some block, so temporaries local to
 *     a block take no bit;
 *  2. the interference graph: edges between virtual registers in a hash
 *     set, edges with physical registers in a mask per node, and adjacency
 *     lists for both; a move does not make its two sides interfere;
 *  3. simplify, coalesce, freeze and potential spill as in Appel's
 *     iterated coalescing: Briggs's test for two virtual registers,
 *     George's or else Briggs's for a virtual and a physical one; the
 *     potential spill is the node of least cost per degree, its cost being
 *     its references weighted by 10 per level of loop depth;
 *  4. optimistic selection, which prefers the register of a move partner
 *     and then caller-saved registers.
 * Actual spills are rewritten to %rbp slots (MB_SPILL, laid out and shared
 * by x86_layout_frame): as a memory operand where the instruction takes
 * one, otherwise through a new temporary loaded before and stored after;
 * then another round runs, until every node is colored. Temporaries of
 * spill code have a cost above any other node and are spilled last.
 *
 * Afterwards the moves of a register to itself that coalescing leaves are
 * removed and the callee-saved registers used go to saved_regs; the rest
 * of step 8 is mir_peephole (opt_peep.c), which runs next. Lists follow the MIR and node numbers, never
 * addresses, so the result is deterministic. All data but the MIR is on
 * the heap and freed after each round. */
#include "mir.h"

#include <string.h>

#define NP R_NUM /* node of virtual register v: NP + v */
#define K_GPR 14
#define K_XMM 16
#define GPR_ALLOC (0xffffu & ~(REG_BIT(R_RSP) | REG_BIT(R_RBP)))
#define XMM_ALLOC 0xffff0000u
#define CALLEE_SAVED                                                            \
    (REG_BIT(R_RBX) | REG_BIT(R_R12) | REG_BIT(R_R13) | REG_BIT(R_R14) | REG_BIT(R_R15))
/* Rounds of spilling before a function falls back to a stack slot per
 * virtual register (LIMITATIONS.md). */
#define MAX_ROUNDS 32
/* Briggs's test between a virtual and a physical register walks the
 * neighbors of the physical one; beyond this many only George's runs. */
#define BRIGGS_PRECOLORED_LIMIT 4096
#define COST_MAX ((uint64_t)1 << 42)
#define COST_TEMP ((uint64_t)1 << 41)
#define DEGREE_CAP (1 << 20)
#define MAX_REFS 48

typedef Vec(int) IntVec;

enum {
    NS_UNUSED, NS_PRECOLORED, NS_INITIAL, NS_SIMPLIFY, NS_FREEZE, NS_SPILL,
    NS_SPILLED, NS_COALESCED, NS_COLORED, NS_STACK
};

enum { MV_WORKLIST, MV_ACTIVE, MV_COALESCED, MV_CONSTRAINED, MV_FROZEN };

typedef struct Move {
    int src, dst;     /* nodes */
    uint64_t weight;  /* of its block */
    unsigned char state;
} Move;

/* An entry of the potential spill heap, with the cost and degree its node
 * had when pushed. */
typedef struct SpillCand {
    uint64_t cost;
    int degree;
    int node;
} SpillCand;

/* The control flow graph of the MIR, which spill code does not change. */
typedef struct Cfg {
    int n;
    MBlock **block;   /* by position in the layout; 0 is the entry */
    int *pos_of;      /* MBlock id -> position */
    IntVec *succ, *pred;
    int *order;       /* postorder of the reachable blocks, then the rest */
    uint64_t *weight; /* 10 to the loop depth, at most 10^6 */
} Cfg;

typedef struct RA {
    MFunc *mf;
    Cfg *g;
    int nnodes;
    unsigned char *state;
    unsigned char *cls;  /* 0: general, 1: vector */
    int *degree;
    int *alias;
    int *color;
    unsigned *forbid;    /* physical registers a virtual one interferes with */
    uint64_t *cost;
    IntVec *adj;
    IntVec *moves;       /* moves of a virtual register's node */
    uint64_t *eset;      /* edges between virtual registers: lo << 32 | hi */
    size_t ecap, ecount;
    Vec(Move) mv;
    IntVec move_work, simplify, freeze, select;
    Vec(SpillCand) spill;
    int *mark;
    int stamp;
    int nspilled;
    unsigned char *temp; /* per virtual register: made by spill code */
    int temp_cap;
} RA;

static RA A;

static int kof(int n)
{
    return A.cls[n] ? K_XMM : K_GPR;
}

static uint64_t cost_add(uint64_t a, uint64_t b)
{
    return a + b > COST_MAX ? COST_MAX : a + b;
}

static int is_temp(int v)
{
    return v < A.temp_cap && A.temp[v];
}

static void mark_temp(int v)
{
    if (v >= A.temp_cap) {
        int cap = A.temp_cap ? A.temp_cap : 64;
        while (cap <= v)
            cap *= 2;
        A.temp = xrealloc(A.temp, (size_t)cap);
        memset(A.temp + A.temp_cap, 0, (size_t)(cap - A.temp_cap));
        A.temp_cap = cap;
    }
    A.temp[v] = 1;
}

static MOperand spill_mem(int v)
{
    MOperand o = {0};
    o.kind = MO_MEM;
    o.base_kind = MB_SPILL;
    o.base = v;
    o.index = -1;
    o.scale = 1;
    return o;
}

static void unlink_inst(MBlock *b, MInst *i)
{
    if (i->prev)
        i->prev->next = i->next;
    else
        b->first = i->next;
    if (i->next)
        i->next->prev = i->prev;
    else
        b->last = i->prev;
}

/* ---- control flow and loop depth ---- */

static void cfg_build(MFunc *mf, Cfg *g)
{
    int n = 0;
    for (MBlock *b = mf->blocks; b; b = b->next)
        n++;
    size_t sz = (size_t)(n ? n : 1);
    g->n = n;
    g->block = xmalloc(sizeof(MBlock *) * sz);
    g->pos_of = xmalloc(sizeof(int) * (size_t)(mf->nblocks + 1));
    g->succ = xcalloc(sz, sizeof(IntVec));
    g->pred = xcalloc(sz, sizeof(IntVec));
    g->order = xmalloc(sizeof(int) * sz);
    g->weight = xmalloc(sizeof(uint64_t) * sz);
    int k = 0;
    for (MBlock *b = mf->blocks; b; b = b->next) {
        if (b->id < 0 || b->id > mf->nblocks)
            internal_error("function '%s': block %d out of range", mf->name, b->id);
        g->block[k] = b;
        g->pos_of[b->id] = k++;
    }
    for (k = 0; k < n; k++) {
        MBlock *b = g->block[k];
        for (MInst *i = b->first; i; i = i->next) {
            if (i->op == M_JMP || i->op == M_JCC)
                vec_push(&g->succ[k], g->pos_of[i->target->id]);
            if (i->op == M_JMP_IND && i->table)
                for (int64_t t = 0; t < i->table->n; t++)
                    vec_push(&g->succ[k], g->pos_of[i->table->targets[t]->id]);
        }
        MInst *last = b->last;
        int ends = last && (last->op == M_JMP || last->op == M_JMP_IND || last->op == M_RET ||
                            last->op == M_UD2);
        if (!ends && k + 1 < n)
            vec_push(&g->succ[k], k + 1);
        for (size_t s = 0; s < g->succ[k].len; s++)
            vec_push(&g->pred[g->succ[k].data[s]], k);
    }

    /* Depth-first search from the entry: postorder, and the back edges,
     * each of which closes a loop. */
    unsigned char *seen = xcalloc(sz, 1); /* 1: on the stack, 2: done */
    int *stack = xmalloc(sizeof(int) * sz);
    size_t *next = xmalloc(sizeof(size_t) * sz);
    IntVec back_tail = {0}, back_head = {0};
    int sp = 0, no = 0;
    if (n) {
        seen[0] = 1;
        stack[sp] = 0;
        next[sp++] = 0;
    }
    while (sp) {
        int v = stack[sp - 1];
        if (next[sp - 1] < g->succ[v].len) {
            int s = g->succ[v].data[next[sp - 1]++];
            if (!seen[s]) {
                seen[s] = 1;
                stack[sp] = s;
                next[sp++] = 0;
            } else if (seen[s] == 1) {
                vec_push(&back_tail, v);
                vec_push(&back_head, s);
            }
        } else {
            seen[v] = 2;
            g->order[no++] = v;
            sp--;
        }
    }
    for (k = 0; k < n; k++)
        if (!seen[k])
            g->order[no++] = k;

    /* Loop depth: one level per natural loop (the blocks that reach the
     * tail of a back edge without passing its header) that holds a block. */
    int *depth = xcalloc(sz, sizeof(int));
    int *owner = xmalloc(sizeof(int) * sz);
    for (k = 0; k < n; k++)
        owner[k] = -1;
    IntVec body = {0};
    for (size_t e = 0; e < back_head.len; e++) {
        int h = back_head.data[e];
        if (owner[h] == h)
            continue; /* this header's loop is already counted */
        body.len = 0;
        owner[h] = h;
        vec_push(&body, h);
        for (size_t f = e; f < back_head.len; f++) {
            if (back_head.data[f] != h)
                continue;
            int t = back_tail.data[f];
            if (owner[t] == h)
                continue;
            owner[t] = h;
            vec_push(&body, t);
            size_t from = body.len - 1;
            while (from < body.len) {
                int x = body.data[from++];
                for (size_t p = 0; p < g->pred[x].len; p++) {
                    int y = g->pred[x].data[p];
                    if (owner[y] != h) {
                        owner[y] = h;
                        vec_push(&body, y);
                    }
                }
            }
        }
        for (size_t j = 0; j < body.len; j++)
            depth[body.data[j]]++;
    }
    for (k = 0; k < n; k++) {
        uint64_t w = 1;
        for (int d = 0; d < depth[k] && d < 6; d++)
            w *= 10;
        g->weight[k] = w;
    }
    vec_free(&body);
    vec_free(&back_tail);
    vec_free(&back_head);
    free(owner);
    free(depth);
    free(next);
    free(stack);
    free(seen);
}

static void cfg_free(Cfg *g)
{
    for (int k = 0; k < g->n; k++) {
        vec_free(&g->succ[k]);
        vec_free(&g->pred[k]);
    }
    free(g->succ);
    free(g->pred);
    free(g->block);
    free(g->pos_of);
    free(g->order);
    free(g->weight);
}

/* ---- references of an instruction ---- */

typedef struct Refs {
    int use[MAX_REFS], nuse;
    int def[MAX_REFS], ndef;
} Refs;

/* The node of physical register r, or -1 for %rsp and %rbp, which are
 * never allocated. */
static int preg_node(int r)
{
    return r == R_RSP || r == R_RBP ? -1 : r;
}

static void ref_add(int *list, int *n, int node)
{
    if (node >= 0)
        list[(*n)++] = node;
}

static void inst_refs(MInst *i, Refs *r)
{
    r->nuse = r->ndef = 0;
    for (int pos = 0; pos < 2; pos++) {
        MOperand *o = &i->ops[pos];
        int node;
        if (o->kind == MO_VREG) {
            node = NP + o->reg;
        } else if (o->kind == MO_PREG) {
            node = preg_node(o->reg);
        } else {
            if (o->kind == MO_MEM && o->base_kind == MB_VREG)
                ref_add(r->use, &r->nuse, NP + o->base);
            if (o->kind == MO_MEM && o->base_kind == MB_PREG) {
                ref_add(r->use, &r->nuse, preg_node(o->base));
                if (o->index >= 0)
                    ref_add(r->use, &r->nuse, preg_node(o->index));
            }
            continue;
        }
        int use, def;
        mir_operand_roles(i, pos, &use, &def);
        if (use)
            ref_add(r->use, &r->nuse, node);
        if (def)
            ref_add(r->def, &r->ndef, node);
    }
    for (int p = 0; p < R_NUM; p++) {
        if (i->uses & REG_BIT(p))
            ref_add(r->use, &r->nuse, preg_node(p));
        if (i->defs & REG_BIT(p))
            ref_add(r->def, &r->ndef, preg_node(p));
    }
}

/* The node of a register operand that a move copies whole: a physical
 * register, or a virtual one of exactly the size moved (a narrower move
 * would leave the two registers different). */
static int move_operand(MOperand *o, int size)
{
    if (o->kind == MO_PREG)
        return preg_node(o->reg);
    if (o->kind == MO_VREG && A.mf->vreg_size[o->reg] == size)
        return NP + o->reg;
    return -1;
}

/* Whether i copies one register into another of its class, at least one
 * of them virtual: a candidate for coalescing. */
static int move_nodes(MInst *i, int *src, int *dst)
{
    if (i->op != M_MOV && i->op != M_FMOV)
        return 0;
    int s = move_operand(&i->ops[0], i->size);
    int d = move_operand(&i->ops[1], i->size);
    if (s < 0 || d < 0 || s == d || (s < NP && d < NP) || A.cls[s] != A.cls[d])
        return 0;
    *src = s;
    *dst = d;
    return 1;
}

/* ---- the graph ---- */

static size_t edge_hash(uint64_t key)
{
    uint64_t x = key * 0x9e3779b97f4a7c15u;
    return (size_t)(x ^ (x >> 29));
}

static uint64_t edge_key(int a, int b)
{
    return a < b ? ((uint64_t)a << 32) | (uint64_t)b : ((uint64_t)b << 32) | (uint64_t)a;
}

static int edge_has(int a, int b)
{
    if (!A.ecap)
        return 0;
    uint64_t key = edge_key(a, b);
    size_t mask = A.ecap - 1;
    for (size_t h = edge_hash(key) & mask; A.eset[h]; h = (h + 1) & mask)
        if (A.eset[h] == key)
            return 1;
    return 0;
}

/* Keys are never 0: both nodes are virtual registers, above R_NUM. */
static void edge_put(uint64_t *set, size_t cap, uint64_t key)
{
    size_t mask = cap - 1;
    size_t h = edge_hash(key) & mask;
    while (set[h])
        h = (h + 1) & mask;
    set[h] = key;
}

static int edge_insert(int a, int b)
{
    if (edge_has(a, b))
        return 0;
    if ((A.ecount + 1) * 2 > A.ecap) {
        size_t cap = A.ecap ? A.ecap * 2 : 1024;
        uint64_t *set = xcalloc(cap, sizeof(uint64_t));
        for (size_t h = 0; h < A.ecap; h++)
            if (A.eset[h])
                edge_put(set, cap, A.eset[h]);
        free(A.eset);
        A.eset = set;
        A.ecap = cap;
    }
    edge_put(A.eset, A.ecap, edge_key(a, b));
    A.ecount++;
    return 1;
}

static int interferes(int a, int b)
{
    if (a == b || A.cls[a] != A.cls[b])
        return 0;
    if (a < NP && b < NP)
        return 1;
    if (a < NP)
        return (A.forbid[b] & REG_BIT(a)) != 0;
    if (b < NP)
        return (A.forbid[a] & REG_BIT(b)) != 0;
    return edge_has(a, b);
}

static void add_edge(int a, int b)
{
    if (a == b || A.cls[a] != A.cls[b] || (a < NP && b < NP))
        return;
    if (a < NP || b < NP) {
        int p = a < NP ? a : b, v = a < NP ? b : a;
        if (A.forbid[v] & REG_BIT(p))
            return;
        A.forbid[v] |= REG_BIT(p);
    } else if (!edge_insert(a, b)) {
        return;
    }
    vec_push(&A.adj[a], b);
    A.degree[a]++;
    vec_push(&A.adj[b], a);
    A.degree[b]++;
}

/* A node still in the graph: neither simplified nor merged into another. */
static int in_graph(int n)
{
    return A.state[n] != NS_STACK && A.state[n] != NS_COALESCED;
}

static int get_alias(int n)
{
    while (A.state[n] == NS_COALESCED)
        n = A.alias[n];
    return n;
}

/* ---- one round ---- */

static void round_init(void)
{
    MFunc *mf = A.mf;
    int n = NP + mf->nvregs;
    size_t sz = (size_t)n;
    A.nnodes = n;
    A.state = xcalloc(sz, 1);
    A.cls = xcalloc(sz, 1);
    A.degree = xcalloc(sz, sizeof(int));
    A.alias = xmalloc(sizeof(int) * sz);
    A.color = xmalloc(sizeof(int) * sz);
    A.forbid = xcalloc(sz, sizeof(unsigned));
    A.cost = xcalloc(sz, sizeof(uint64_t));
    A.adj = xcalloc(sz, sizeof(IntVec));
    A.moves = xcalloc(sz, sizeof(IntVec));
    A.mark = xcalloc(sz, sizeof(int));
    A.stamp = 0;
    A.nspilled = 0;
    for (int p = 0; p < NP; p++) {
        A.state[p] = NS_PRECOLORED;
        A.cls[p] = REG_IS_XMM(p) ? 1 : 0;
        A.alias[p] = p;
        A.color[p] = p;
        /* every other register of the class is a neighbor */
        A.degree[p] = preg_node(p) < 0 ? 0 : kof(p) - 1;
    }
    for (int v = 0; v < mf->nvregs; v++) {
        int x = NP + v;
        A.state[x] = NS_UNUSED;
        A.cls[x] = mf->vreg_cls[v] == VC_XMM ? 1 : 0;
        A.alias[x] = x;
        A.color[x] = -1;
        A.cost[x] = is_temp(v) ? COST_TEMP : 0;
    }
}

static void round_free(void)
{
    for (int x = 0; x < A.nnodes; x++) {
        vec_free(&A.adj[x]);
        vec_free(&A.moves[x]);
    }
    free(A.state);
    free(A.cls);
    free(A.degree);
    free(A.alias);
    free(A.color);
    free(A.forbid);
    free(A.cost);
    free(A.adj);
    free(A.moves);
    free(A.mark);
    free(A.eset);
    A.eset = NULL;
    A.ecap = A.ecount = 0;
    vec_free(&A.mv);
    vec_free(&A.move_work);
    vec_free(&A.simplify);
    vec_free(&A.freeze);
    vec_free(&A.select);
    vec_free(&A.spill);
}

/* A set of nodes with constant-time insertion, removal and clearing, and
 * iteration in an order that depends only on the operations done. */
typedef struct NodeSet {
    int *dense, *sparse;
    int n;
} NodeSet;

static int ns_has(NodeSet *s, int x)
{
    int k = s->sparse[x];
    return k < s->n && s->dense[k] == x;
}

static void ns_add(NodeSet *s, int x)
{
    if (ns_has(s, x))
        return;
    s->sparse[x] = s->n;
    s->dense[s->n++] = x;
}

static void ns_del(NodeSet *s, int x)
{
    if (!ns_has(s, x))
        return;
    int k = s->sparse[x], last = s->dense[--s->n];
    s->dense[k] = last;
    s->sparse[last] = k;
}

/* Liveness, the interference graph, the moves and the spill costs. */
static void build(void)
{
    Cfg *g = A.g;
    int nb = g->n, nn = A.nnodes;
    size_t nsz = (size_t)nn;
    Refs r;

    /* The nodes read before being written in some block: the only ones
     * that can be live across a block boundary. */
    int *gidx = xmalloc(sizeof(int) * nsz);
    int *gnode = xmalloc(sizeof(int) * nsz);
    int *defd = xmalloc(sizeof(int) * nsz);
    for (int x = 0; x < nn; x++)
        gidx[x] = defd[x] = -1;
    int ng = 0;
    for (int k = 0; k < nb; k++) {
        for (MInst *i = g->block[k]->first; i; i = i->next) {
            inst_refs(i, &r);
            for (int j = 0; j < r.nuse; j++) {
                int u = r.use[j];
                if (defd[u] != k && gidx[u] < 0) {
                    gidx[u] = ng;
                    gnode[ng++] = u;
                }
            }
            for (int j = 0; j < r.ndef; j++)
                defd[r.def[j]] = k;
        }
    }

    size_t words = (size_t)(ng + 63) / 64;
    if (!words)
        words = 1;
    size_t total = (size_t)(nb ? nb : 1) * words;
    uint64_t *ue = xcalloc(total, sizeof(uint64_t));
    uint64_t *kill = xcalloc(total, sizeof(uint64_t));
    uint64_t *in = xcalloc(total, sizeof(uint64_t));
    uint64_t *out = xcalloc(total, sizeof(uint64_t));
    for (int k = 0; k < nb; k++) {
        uint64_t *bu = ue + (size_t)k * words, *bk = kill + (size_t)k * words;
        int stamp = nb + k; /* distinct from the block numbers above */
        for (MInst *i = g->block[k]->first; i; i = i->next) {
            inst_refs(i, &r);
            for (int j = 0; j < r.nuse; j++) {
                int u = r.use[j];
                if (gidx[u] >= 0 && defd[u] != stamp)
                    bu[gidx[u] / 64] |= (uint64_t)1 << (gidx[u] % 64);
            }
            for (int j = 0; j < r.ndef; j++) {
                int d = r.def[j];
                defd[d] = stamp;
                if (gidx[d] >= 0)
                    bk[gidx[d] / 64] |= (uint64_t)1 << (gidx[d] % 64);
            }
        }
    }
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int o = 0; o < nb; o++) {
            int k = g->order[o];
            uint64_t *bo = out + (size_t)k * words, *bi = in + (size_t)k * words;
            uint64_t *bu = ue + (size_t)k * words, *bk = kill + (size_t)k * words;
            memset(bo, 0, words * sizeof(uint64_t));
            for (size_t s = 0; s < g->succ[k].len; s++) {
                uint64_t *si = in + (size_t)g->succ[k].data[s] * words;
                for (size_t w = 0; w < words; w++)
                    bo[w] |= si[w];
            }
            for (size_t w = 0; w < words; w++) {
                uint64_t nv = bu[w] | (bo[w] & ~bk[w]);
                if (nv != bi[w]) {
                    bi[w] = nv;
                    changed = 1;
                }
            }
        }
    }

    /* Backward over each block from its live-out set: a def interferes
     * with everything live after it, except that the source of a move does
     * not interfere with its destination (Chaitin). */
    NodeSet live;
    live.dense = xmalloc(sizeof(int) * nsz);
    live.sparse = xcalloc(nsz, sizeof(int));
    for (int k = 0; k < nb; k++) {
        live.n = 0;
        uint64_t *bo = out + (size_t)k * words;
        for (size_t w = 0; w < words; w++) {
            if (!bo[w])
                continue;
            for (int j = 0; j < 64; j++)
                if ((bo[w] >> j) & 1)
                    ns_add(&live, gnode[w * 64 + (size_t)j]);
        }
        uint64_t weight = g->weight[k];
        for (MInst *i = g->block[k]->last; i; i = i->prev) {
            inst_refs(i, &r);
            for (int j = 0; j < r.nuse + r.ndef; j++) {
                int x = j < r.nuse ? r.use[j] : r.def[j - r.nuse];
                if (x < NP)
                    continue;
                if (A.state[x] == NS_UNUSED)
                    A.state[x] = NS_INITIAL;
                A.cost[x] = cost_add(A.cost[x], weight);
            }
            int s, d;
            if (move_nodes(i, &s, &d)) {
                ns_del(&live, s);
                Move m = {s, d, weight, MV_WORKLIST};
                int id = (int)A.mv.len;
                vec_push(&A.mv, m);
                if (s >= NP)
                    vec_push(&A.moves[s], id);
                if (d >= NP)
                    vec_push(&A.moves[d], id);
            }
            for (int j = 0; j < r.ndef; j++)
                ns_add(&live, r.def[j]);
            for (int j = 0; j < r.ndef; j++)
                for (int l = 0; l < live.n; l++)
                    add_edge(live.dense[l], r.def[j]);
            for (int j = 0; j < r.ndef; j++)
                ns_del(&live, r.def[j]);
            for (int j = 0; j < r.nuse; j++)
                ns_add(&live, r.use[j]);
        }
    }
    free(live.dense);
    free(live.sparse);
    free(ue);
    free(kill);
    free(in);
    free(out);
    free(defd);
    free(gnode);
    free(gidx);
}

/* ---- worklists ---- */

static int cand_before(const SpillCand *a, const SpillCand *b)
{
    uint64_t l = a->cost * (uint64_t)b->degree, r = b->cost * (uint64_t)a->degree;
    if (l != r)
        return l < r;
    return a->node < b->node;
}

static SpillCand cand_of(int n)
{
    SpillCand c;
    c.cost = A.cost[n];
    c.degree = A.degree[n] > DEGREE_CAP ? DEGREE_CAP : A.degree[n];
    if (c.degree < 1)
        c.degree = 1;
    c.node = n;
    return c;
}

static void spill_push(int n)
{
    SpillCand c = cand_of(n);
    vec_push(&A.spill, c);
    size_t k = A.spill.len - 1;
    while (k > 0) {
        size_t p = (k - 1) / 2;
        if (!cand_before(&A.spill.data[k], &A.spill.data[p]))
            break;
        SpillCand t = A.spill.data[k];
        A.spill.data[k] = A.spill.data[p];
        A.spill.data[p] = t;
        k = p;
    }
}

static SpillCand spill_pop(void)
{
    SpillCand top = A.spill.data[0];
    A.spill.data[0] = A.spill.data[--A.spill.len];
    size_t k = 0, n = A.spill.len;
    for (;;) {
        size_t l = 2 * k + 1, r = l + 1, m = k;
        if (l < n && cand_before(&A.spill.data[l], &A.spill.data[m]))
            m = l;
        if (r < n && cand_before(&A.spill.data[r], &A.spill.data[m]))
            m = r;
        if (m == k)
            break;
        SpillCand t = A.spill.data[k];
        A.spill.data[k] = A.spill.data[m];
        A.spill.data[m] = t;
        k = m;
    }
    return top;
}

static void set_state(int n, int state)
{
    A.state[n] = (unsigned char)state;
    if (state == NS_SIMPLIFY)
        vec_push(&A.simplify, n);
    else if (state == NS_FREEZE)
        vec_push(&A.freeze, n);
    else if (state == NS_SPILL)
        spill_push(n);
}

/* The last entry of a stack whose node is still in `state`; entries left
 * behind when a node changed lists are dropped here. */
static int take(IntVec *v, int state)
{
    while (v->len) {
        int n = vec_pop(v);
        if (A.state[n] == state)
            return n;
    }
    return -1;
}

static int take_move(void)
{
    while (A.move_work.len) {
        int m = vec_pop(&A.move_work);
        if (A.mv.data[m].state == MV_WORKLIST)
            return m;
    }
    return -1;
}

/* The potential spill of least cost per degree; an entry whose node
 * changed since it was pushed goes back with its current values. */
static int take_spill(void)
{
    while (A.spill.len) {
        SpillCand c = spill_pop();
        if (A.state[c.node] != NS_SPILL)
            continue;
        SpillCand now = cand_of(c.node);
        if (now.cost != c.cost || now.degree != c.degree) {
            spill_push(c.node);
            continue;
        }
        return c.node;
    }
    return -1;
}

static int move_live(int m)
{
    return A.mv.data[m].state == MV_ACTIVE || A.mv.data[m].state == MV_WORKLIST;
}

static int move_related(int n)
{
    for (size_t k = 0; k < A.moves[n].len; k++)
        if (move_live(A.moves[n].data[k]))
            return 1;
    return 0;
}

static void enable_moves(int n)
{
    for (size_t k = 0; k < A.moves[n].len; k++) {
        int m = A.moves[n].data[k];
        if (A.mv.data[m].state == MV_ACTIVE) {
            A.mv.data[m].state = MV_WORKLIST;
            vec_push(&A.move_work, m);
        }
    }
}

static Move *move_order_base;

/* Ascending weight, so that the heaviest moves are popped first; among
 * equal weights the first recorded is popped first. */
static int move_order(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    uint64_t wx = move_order_base[x].weight, wy = move_order_base[y].weight;
    if (wx != wy)
        return wx < wy ? -1 : 1;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void make_worklists(void)
{
    for (size_t m = 0; m < A.mv.len; m++)
        vec_push(&A.move_work, (int)m);
    move_order_base = A.mv.data;
    if (A.move_work.len > 1)
        qsort(A.move_work.data, A.move_work.len, sizeof(int), move_order);
    for (int x = NP; x < A.nnodes; x++) {
        if (A.state[x] != NS_INITIAL)
            continue;
        if (A.degree[x] >= kof(x))
            set_state(x, NS_SPILL);
        else if (move_related(x))
            set_state(x, NS_FREEZE);
        else
            set_state(x, NS_SIMPLIFY);
    }
}

/* ---- simplify, coalesce, freeze, spill ---- */

static void decrement_degree(int m)
{
    int d = A.degree[m]--;
    if (m < NP || d != kof(m) || A.state[m] != NS_SPILL)
        return;
    enable_moves(m);
    for (size_t k = 0; k < A.adj[m].len; k++) {
        int t = A.adj[m].data[k];
        if (t >= NP && in_graph(t))
            enable_moves(t);
    }
    set_state(m, move_related(m) ? NS_FREEZE : NS_SIMPLIFY);
}

static void simplify(int n)
{
    A.state[n] = NS_STACK;
    vec_push(&A.select, n);
    for (size_t k = 0; k < A.adj[n].len; k++) {
        int t = A.adj[n].data[k];
        if (in_graph(t))
            decrement_degree(t);
    }
}

static void add_worklist(int u)
{
    if (u >= NP && A.state[u] == NS_FREEZE && !move_related(u) && A.degree[u] < kof(u))
        set_state(u, NS_SIMPLIFY);
}

/* George: merging v into physical register u is safe if every neighbor of
 * v already interferes with u, is precolored, or has insignificant degree. */
static int george(int u, int v)
{
    for (size_t k = 0; k < A.adj[v].len; k++) {
        int t = A.adj[v].data[k];
        if (!in_graph(t))
            continue;
        if (!(t < NP || A.degree[t] < kof(t) || interferes(t, u)))
            return 0;
    }
    return 1;
}

static int briggs_count(int t, int pre, int K, int *count)
{
    if (!in_graph(t) || A.mark[t] == A.stamp)
        return 0;
    A.mark[t] = A.stamp;
    /* a precolored neighbor stays in the graph: significant when merging
     * two virtual registers; by its degree when merging into a register */
    int significant = t < NP && !pre ? 1 : A.degree[t] >= K;
    return significant && ++*count >= K;
}

/* Briggs: the merged node has fewer than K neighbors of significant
 * degree. For a physical u its implicit neighbors, the other registers of
 * the class, count too. */
static int briggs(int u, int v)
{
    int pre = u < NP, K = kof(v), count = 0;
    if (pre && A.adj[u].len + A.adj[v].len > BRIGGS_PRECOLORED_LIMIT)
        return 0;
    A.stamp++;
    A.mark[u] = A.mark[v] = A.stamp;
    for (size_t k = 0; k < A.adj[u].len; k++)
        if (briggs_count(A.adj[u].data[k], pre, K, &count))
            return 0;
    for (size_t k = 0; k < A.adj[v].len; k++)
        if (briggs_count(A.adj[v].data[k], pre, K, &count))
            return 0;
    if (pre)
        for (int p = 0; p < NP; p++)
            if (p != u && preg_node(p) >= 0 && A.cls[p] == A.cls[u] &&
                briggs_count(p, pre, K, &count))
                return 0;
    return 1;
}

static void combine(int u, int v)
{
    A.state[v] = NS_COALESCED; /* its freeze or spill entry goes stale */
    A.alias[v] = u;
    if (u >= NP) {
        for (size_t k = 0; k < A.moves[v].len; k++)
            vec_push(&A.moves[u], A.moves[v].data[k]);
        A.cost[u] = cost_add(A.cost[u], A.cost[v]);
    }
    enable_moves(v);
    for (size_t k = 0; k < A.adj[v].len; k++) {
        int t = A.adj[v].data[k];
        if (!in_graph(t))
            continue;
        add_edge(t, u);
        decrement_degree(t);
    }
    if (u >= NP && A.degree[u] >= kof(u) && A.state[u] == NS_FREEZE)
        set_state(u, NS_SPILL);
}

static void coalesce(int m)
{
    Move *mv = &A.mv.data[m];
    int x = get_alias(mv->src), y = get_alias(mv->dst);
    int u = y < NP ? y : x, v = y < NP ? x : y;
    if (u == v) {
        mv->state = MV_COALESCED;
        add_worklist(u);
    } else if (v < NP || interferes(u, v)) {
        mv->state = MV_CONSTRAINED;
        add_worklist(u);
        add_worklist(v);
    } else if (u < NP ? george(u, v) || briggs(u, v) : briggs(u, v)) {
        mv->state = MV_COALESCED;
        combine(u, v);
        add_worklist(u);
    } else {
        mv->state = MV_ACTIVE;
    }
}

static void freeze_moves(int u)
{
    for (size_t k = 0; k < A.moves[u].len; k++) {
        int m = A.moves[u].data[k];
        if (!move_live(m))
            continue;
        int x = get_alias(A.mv.data[m].src), y = get_alias(A.mv.data[m].dst);
        int v = y == get_alias(u) ? x : y;
        A.mv.data[m].state = MV_FROZEN;
        if (v >= NP && A.state[v] == NS_FREEZE && !move_related(v) && A.degree[v] < kof(v))
            set_state(v, NS_SIMPLIFY);
    }
}

static void freeze(int u)
{
    set_state(u, NS_SIMPLIFY);
    freeze_moves(u);
}

static void select_spill(int n)
{
    set_state(n, NS_SIMPLIFY);
    freeze_moves(n);
}

/* ---- selection ---- */

/* Caller-saved registers first: a callee-saved one costs a push and a pop. */
static const MReg color_order[] = {
    R_RAX, R_RCX, R_RDX, R_RSI, R_RDI, R_R8, R_R9, R_R10, R_R11,
    R_RBX, R_R12, R_R13, R_R14, R_R15,
    R_XMM0, R_XMM1, R_XMM2, R_XMM3, R_XMM4, R_XMM5, R_XMM6, R_XMM7,
    R_XMM8, R_XMM9, R_XMM10, R_XMM11, R_XMM12, R_XMM13, R_XMM14, R_XMM15};

static int color_of_node(int n)
{
    n = get_alias(n);
    if (n < NP)
        return n;
    return A.state[n] == NS_COLORED ? A.color[n] : -1;
}

static int pick_color(int n, unsigned ok)
{
    /* the register of a move partner, so that the move disappears */
    for (size_t k = 0; k < A.moves[n].len; k++) {
        Move *m = &A.mv.data[A.moves[n].data[k]];
        int a = get_alias(m->src), b = get_alias(m->dst);
        int other = a == n ? b : a;
        if (other == n)
            continue;
        int c = color_of_node(other);
        if (c >= 0 && (ok & REG_BIT(c)))
            return c;
    }
    for (size_t k = 0; k < sizeof color_order / sizeof color_order[0]; k++)
        if (ok & REG_BIT(color_order[k]))
            return color_order[k];
    UNREACHABLE();
}

static void assign_colors(void)
{
    while (A.select.len) {
        int n = vec_pop(&A.select);
        unsigned ok = A.cls[n] ? XMM_ALLOC : GPR_ALLOC;
        for (size_t k = 0; k < A.adj[n].len; k++) {
            int c = color_of_node(A.adj[n].data[k]);
            if (c >= 0)
                ok &= ~REG_BIT(c);
        }
        if (!ok) {
            A.state[n] = NS_SPILLED;
            A.nspilled++;
        } else {
            A.state[n] = NS_COLORED;
            A.color[n] = pick_color(n, ok);
        }
    }
}

/* ---- rewriting ---- */

/* The register of virtual register v once colored. */
static int vreg_color(int v)
{
    int c = color_of_node(NP + v);
    if (c < 0)
        internal_error("function '%s': virtual register %d has no register", A.mf->name, v);
    return c;
}

static void apply_colors(void)
{
    for (MBlock *b = A.mf->blocks; b; b = b->next) {
        for (MInst *i = b->first; i; i = i->next) {
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                if (o->kind == MO_VREG) {
                    o->kind = MO_PREG;
                    o->reg = vreg_color(o->reg);
                } else if (o->kind == MO_MEM && o->base_kind == MB_VREG) {
                    o->base_kind = MB_PREG;
                    o->base = vreg_color(o->base);
                    o->index = -1;
                }
            }
        }
    }
}

/* The virtual register whose slot holds v if v was spilled (the
 * representative of its coalesced group), else 0. */
static int spilled_slot(int v)
{
    int n = get_alias(NP + v);
    return n >= NP && A.state[n] == NS_SPILLED ? n - NP : 0;
}

typedef struct SpillTemp {
    int slot, temp, load, store;
} SpillTemp;

static int spill_temp(SpillTemp *t, int *nt, int slot)
{
    for (int k = 0; k < *nt; k++)
        if (t[k].slot == slot)
            return k;
    MFunc *mf = A.mf;
    int v = mir_new_vreg(mf, mf->vreg_size[slot], (MVClass)mf->vreg_cls[slot]);
    mark_temp(v);
    t[*nt].slot = slot;
    t[*nt].temp = v;
    t[*nt].load = t[*nt].store = 0;
    return (*nt)++;
}

static MInst *slot_move(int slot, int temp, int load)
{
    MFunc *mf = A.mf;
    MInst *m = mir_new_inst(mf->vreg_cls[slot] == VC_XMM ? M_FMOV : M_MOV, mf->vreg_size[slot]);
    MOperand r = {0};
    r.kind = MO_VREG;
    r.reg = temp;
    r.index = -1;
    m->ops[0] = load ? spill_mem(slot) : r;
    m->ops[1] = load ? r : spill_mem(slot);
    return m;
}

/* Every reference to a spilled register becomes its slot: directly where
 * the instruction takes a memory operand, otherwise a temporary loaded
 * before the instruction (if read) and stored after it (if written). A
 * move inside one spilled group disappears. */
static void rewrite_spills(void)
{
    for (MBlock *b = A.mf->blocks; b; b = b->next) {
        MInst *next;
        for (MInst *i = b->first; i; i = next) {
            next = i->next;
            if ((i->op == M_MOV || i->op == M_FMOV) && i->ops[0].kind == MO_VREG &&
                i->ops[1].kind == MO_VREG) {
                int s = spilled_slot(i->ops[0].reg);
                if (s && s == spilled_slot(i->ops[1].reg)) {
                    unlink_inst(b, i);
                    continue;
                }
            }
            SpillTemp t[4];
            int nt = 0;
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                if (o->kind != MO_MEM || o->base_kind != MB_VREG)
                    continue;
                int s = spilled_slot(o->base);
                if (!s)
                    continue;
                int k = spill_temp(t, &nt, s);
                t[k].load = 1;
                o->base = t[k].temp;
            }
            int has_mem = i->ops[0].kind == MO_MEM || i->ops[1].kind == MO_MEM;
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                if (o->kind != MO_VREG)
                    continue;
                int s = spilled_slot(o->reg);
                if (!s)
                    continue;
                if (!has_mem && mir_memory_allowed(i, pos)) {
                    *o = spill_mem(s);
                    has_mem = 1;
                    continue;
                }
                int use, def;
                mir_operand_roles(i, pos, &use, &def);
                int k = spill_temp(t, &nt, s);
                t[k].load |= use;
                t[k].store |= def;
                o->reg = t[k].temp;
            }
            MInst *after = i;
            for (int k = 0; k < nt; k++) {
                if (t[k].load)
                    mir_insert_before(b, i, slot_move(t[k].slot, t[k].temp, 1));
                if (t[k].store) {
                    MInst *st = slot_move(t[k].slot, t[k].temp, 0);
                    mir_insert_after(b, after, st);
                    after = st;
                }
            }
        }
    }
}

/* x87 values live in their memory homes, as at -O0. */
static void x87_homes(MFunc *mf)
{
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            for (int pos = 0; pos < 2; pos++)
                if (i->ops[pos].kind == MO_VREG && mf->vreg_cls[i->ops[pos].reg] == VC_X87)
                    i->ops[pos] = spill_mem(i->ops[pos].reg);
}

/* Removes the moves of a register to itself and records the callee-saved
 * registers in use. A move of 4 bytes is removed too: it would clear the
 * upper half, but no instruction reads more bytes of a virtual register
 * than its size, and selection writes an explicit zero extension where it
 * needs one. */
static void finish(MFunc *mf)
{
    unsigned used = 0;
    for (MBlock *b = mf->blocks; b; b = b->next) {
        MInst *next;
        for (MInst *i = b->first; i; i = next) {
            next = i->next;
            if ((i->op == M_MOV || i->op == M_FMOV) && i->ops[0].kind == MO_PREG &&
                i->ops[1].kind == MO_PREG && i->ops[0].reg == i->ops[1].reg) {
                unlink_inst(b, i);
                continue;
            }
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                if (o->kind == MO_PREG)
                    used |= REG_BIT(o->reg);
                if (o->kind == MO_MEM && o->base_kind == MB_PREG) {
                    used |= REG_BIT(o->base);
                    if (o->index >= 0)
                        used |= REG_BIT(o->index);
                }
            }
        }
    }
    mf->saved_regs = used & CALLEE_SAVED;
}

void regalloc(MFunc *mf)
{
    memset(&A, 0, sizeof A);
    A.mf = mf;
    x87_homes(mf);
    Cfg g;
    cfg_build(mf, &g);
    A.g = &g;
    for (int round = 0;; round++) {
        if (round == MAX_ROUNDS) {
            x86_spill_all(mf);
            break;
        }
        round_init();
        build();
        make_worklists();
        for (;;) {
            int x;
            if ((x = take(&A.simplify, NS_SIMPLIFY)) >= 0)
                simplify(x);
            else if ((x = take_move()) >= 0)
                coalesce(x);
            else if ((x = take(&A.freeze, NS_FREEZE)) >= 0)
                freeze(x);
            else if ((x = take_spill()) >= 0)
                select_spill(x);
            else
                break;
        }
        assign_colors();
        if (!A.nspilled) {
            apply_colors();
            round_free();
            finish(mf);
            break;
        }
        rewrite_spills();
        round_free();
    }
    cfg_free(&g);
    free(A.temp);
    memset(&A, 0, sizeof A);
}
