/* Values that need no register of their own, for -O1 (vault/CONTRACT.md,
 * section 4.3, steps 6 and 7): runs on the MIR after selection and before
 * register allocation.
 *
 * Selection gives every IR constant, every address of a local symbol or
 * frame object and every address read from the GOT a virtual register,
 * and value numbering shares one such register among all the uses in a
 * function. A virtual register with a single definition of one of these
 * forms can be computed again anywhere, at no more cost than a move:
 *
 *   mov $imm, v                  imm without a symbol, fitting 32 bits
 *   lea sym+d(%rip), v           a local symbol
 *   lea frame+d, v               a frame object
 *   mov sym@GOTPCREL(%rip), v    the address of a symbol from the GOT
 *   mov/movsd .LCF..(%rip), v    a constant of .rodata, in a general or
 *                                vector register
 *
 * Each use of v becomes, in this order of preference: the immediate, where
 * the instruction reads a source that may be one; the constant of .rodata
 * itself, where a move to a register or an SSE operation reads it; the memory operand
 * sym+d(%rip) or frame+d with the displacements added, where v is the base
 * of a memory operand; the GOT slot itself as the source of a move to a
 * register, or a lea of the address as a move of v to a register; and
 * otherwise a fresh virtual register defined by a copy of the definition
 * right before the use. The definition goes when nothing reads v any more.
 *
 * So these values never stay live across a call or a loop, where they
 * would hold a callee-saved register or a spill slot; a store to a static
 * variable is a single instruction; and a global read again after a call
 * costs one load of its GOT slot, as at -O0. */
#include "mir.h"

#include <string.h>

typedef enum RKind {
    RK_NONE,
    RK_CONST, /* mov $imm, v */
    RK_ADDR,  /* lea sym+d(%rip) or frame+d, v */
    RK_GOT,   /* mov sym@GOTPCREL(%rip), v */
    RK_LCONST /* mov or movsd of a constant of .rodata (a local label), v */
} RKind;

typedef Vec(int) FoldVec;

typedef struct VInfo {
    int ndefs;
    int nuses;
    MInst *def;
    MBlock *def_block;
} VInfo;

static int fits32(int64_t v)
{
    return v >= INT32_MIN && v <= INT32_MAX;
}

/* `v` truncated to `size` bytes and sign-extended back: the immediate that
 * an instruction of that size encodes for the low bytes of v. */
static int64_t wrap(int64_t v, int size)
{
    switch (size) {
    case 1: return (int8_t)v;
    case 2: return (int16_t)v;
    case 4: return (int32_t)v;
    default: return v;
    }
}

/* Whether operand 0 of i may be an immediate. */
static int imm_source(MInst *i)
{
    switch (i->op) {
    case M_MOV: case M_ADD: case M_SUB: case M_AND: case M_OR: case M_XOR:
    case M_CMP: case M_TEST:
        return 1;
    case M_IMUL:
        return i->ops[1].kind != MO_MEM;
    case M_PUSH:
        return i->size == 8;
    default:
        return 0;
    }
}

static void count(MFunc *mf, VInfo *vi)
{
    memset(vi, 0, sizeof *vi * (size_t)mf->nvregs);
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                if (o->kind == MO_MEM && o->base_kind == MB_VREG) {
                    vi[o->base].nuses++;
                    continue;
                }
                if (o->kind != MO_VREG)
                    continue;
                int use, def;
                mir_operand_roles(i, pos, &use, &def);
                if (use)
                    vi[o->reg].nuses++;
                if (def) {
                    vi[o->reg].ndefs++;
                    vi[o->reg].def = i;
                    vi[o->reg].def_block = b;
                }
            }
}

static RKind kind_of(MFunc *mf, VInfo *v, int reg)
{
    MInst *d = v->def;
    if (v->ndefs != 1 || d->ops[1].kind != MO_VREG || d->ops[1].reg != reg ||
        mf->vreg_cls[reg] == VC_X87 || d->uses || d->defs)
        return RK_NONE;
    MOperand *s = &d->ops[0];
    if ((d->op == M_MOV || d->op == M_FMOV) && s->kind == MO_MEM && s->base_kind == MB_LABEL &&
        s->index < 0)
        return RK_LCONST;
    if (mf->vreg_cls[reg] != VC_GPR)
        return RK_NONE;
    if (d->op == M_MOV && s->kind == MO_IMM && !s->sym && fits32(s->imm))
        return RK_CONST;
    if (d->op == M_LEA && d->size == 8 && s->kind == MO_MEM && s->index < 0 &&
        (s->base_kind == MB_SYM || s->base_kind == MB_FRAME))
        return RK_ADDR;
    if (d->op == M_MOV && d->size == 8 && s->kind == MO_MEM && s->base_kind == MB_GOT)
        return RK_GOT;
    return RK_NONE;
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

/* A copy of definition `d` into a fresh virtual register, inserted before
 * `at`; returns the register. */
static int remat(MFunc *mf, MBlock *b, MInst *at, MInst *d)
{
    int t = mir_new_vreg(mf, mf->vreg_size[d->ops[1].reg], (MVClass)mf->vreg_cls[d->ops[1].reg]);
    MInst *c = mir_new_inst(d->op, d->size);
    c->ops[0] = d->ops[0];
    c->ops[1] = d->ops[1];
    c->ops[1].reg = t;
    mir_insert_before(b, at, c);
    return t;
}

/* Rewrites operand `pos` of i, a use of v (kind k). */
static void fold_use(MFunc *mf, MBlock *b, MInst *i, int pos, VInfo *v, RKind k)
{
    MOperand *o = &i->ops[pos];
    MInst *d = v->def;
    if (o->kind == MO_MEM) {
        if (k == RK_ADDR && fits32(d->ops[0].disp + o->disp)) {
            MOperand a = d->ops[0];
            a.disp += o->disp;
            *o = a;
        } else {
            o->base = remat(mf, b, i, d);
        }
        v->nuses--;
        return;
    }
    int is_reg_move = i->op == M_MOV && pos == 0 && i->ops[1].kind != MO_MEM;
    if (k == RK_CONST && pos == 0 && imm_source(i) && i->size <= d->size &&
        (i->size < 8 || d->size == 8)) {
        /* a 64-bit immediate is sign-extended from 32 bits, while a
         * narrower mov leaves the register zero-extended */
        int64_t imm = wrap(wrap(d->ops[0].imm, d->size), i->size);
        memset(o, 0, sizeof *o);
        o->kind = MO_IMM;
        o->imm = imm;
        o->index = -1;
    } else if (k == RK_CONST && pos == 0 && (i->op == M_MOVSX || i->op == M_MOVZX) &&
               i->ssize <= d->size && i->ops[1].kind != MO_MEM) {
        /* the extension of a constant is a constant */
        uint64_t low = (uint64_t)d->ops[0].imm;
        int bits = 8 * i->ssize;
        if (bits < 64)
            low &= ((uint64_t)1 << bits) - 1;
        int64_t v = i->op == M_MOVSX ? wrap((int64_t)low, i->ssize) : (int64_t)low;
        i->op = M_MOV;
        i->ssize = 0;
        memset(o, 0, sizeof *o);
        o->kind = MO_IMM;
        o->imm = wrap(v, i->size);
        o->index = -1;
    } else if (k == RK_LCONST && pos == 0 && i->ops[1].kind != MO_MEM && i->size == d->size &&
               (i->op == d->op || (d->op == M_FMOV && (i->op == M_ADDSF || i->op == M_SUBSF ||
                                                         i->op == M_MULSF || i->op == M_DIVSF ||
                                                         i->op == M_UCOMI)))) {
        *o = d->ops[0];
    } else if (k == RK_GOT && is_reg_move && i->size == 8) {
        *o = d->ops[0];
    } else if (k == RK_ADDR && is_reg_move && i->size == 8) {
        i->op = M_LEA;
        *o = d->ops[0];
    } else {
        o->reg = remat(mf, b, i, d);
    }
    v->nuses--;
}

static int commutative(MOp op)
{
    return op == M_ADD || op == M_IMUL || op == M_AND || op == M_OR || op == M_XOR ||
           op == M_ADDSF || op == M_MULSF;
}

/* Whether operand o of an instruction is a memory operand that reads no
 * virtual register defined in between (the base is a symbol, a frame
 * object or a register the two instructions do not write). */
static int plain_memory(const MOperand *o, int d)
{
    return o->kind == MO_MEM && !(o->base_kind == MB_VREG && o->base == d);
}

/* Selection writes d = x op y as `mov x, d; op y, d`. For a commutative op
 * the operands are swapped to `mov y, d; op x, d` when x is an immediate
 * (an immediate source costs nothing, while `mov $k, d` makes d interfere
 * with y), or when x is read elsewhere too and y is read only here or is
 * memory: then the move is from a value that dies, which the allocator
 * can coalesce, or a load, instead of a copy of a value that stays live.
 * For the same reason d = k - y, with y read only there, becomes
 * `mov y, d; neg d; add $k, d`. Floating addition and multiplication
 * commute too (IEEE 754). */
static void commute_ops(MFunc *mf)
{
    int n = mf->nvregs;
    VInfo *vi = xmalloc(sizeof *vi * (size_t)n);
    count(mf, vi);
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *m = b->first; m && m->next; m = m->next) {
            MInst *o = m->next;
            int fp = m->op == M_FMOV;
            if ((m->op != M_MOV && !fp) || (!commutative(o->op) && o->op != M_SUB) ||
                m->size != o->size || m->uses || m->defs || o->uses || o->defs ||
                m->ops[1].kind != MO_VREG || o->ops[1].kind != MO_VREG ||
                o->ops[1].reg != m->ops[1].reg)
                continue;
            if (fp != (o->op == M_ADDSF || o->op == M_MULSF))
                continue;
            MOperand *x = &m->ops[0], *y = &o->ops[0];
            int d = m->ops[1].reg;
            int y_vreg = y->kind == MO_VREG && y->reg != d && y->reg < n;
            if (o->op == M_SUB) {
                if (x->kind == MO_IMM && !x->sym && fits32(x->imm) && y_vreg &&
                    mf->vreg_cls[y->reg] == VC_GPR && vi[y->reg].nuses == 1) {
                    /* d = k - y as d = -y + k: the move from y, which dies
                     * here, can be coalesced */
                    MOperand k = *x;
                    *x = *y;
                    MInst *neg = mir_new_inst(M_NEG, m->size);
                    neg->ops[0] = m->ops[1];
                    mir_insert_after(b, m, neg);
                    o->op = M_ADD;
                    o->ops[0] = k;
                    m = o;
                }
                continue;
            }
            int swap = 0;
            if (!fp && x->kind == MO_IMM && !x->sym && fits32(x->imm) &&
                ((y_vreg && vi[y->reg].nuses == 1) || plain_memory(y, d)))
                swap = 1;
            else if (x->kind == MO_VREG && x->reg < n && x->reg != d && vi[x->reg].nuses > 1 &&
                     ((y_vreg && vi[y->reg].nuses == 1) || plain_memory(y, d)))
                swap = 1;
            if (!swap)
                continue;
            MOperand t = *x;
            *x = *y;
            *y = t;
        }
    free(vi);
}

/* Whether i may write memory that a load of a symbol or a frame object
 * reads. */
static int writes_memory(MInst *i)
{
    switch (i->op) {
    case M_CALL: case M_CALL_IND: case M_REP_MOVSB: case M_REP_STOSB: case M_PUSH:
        return 1;
    default:
        break;
    }
    for (int pos = 0; pos < 2; pos++) {
        if (i->ops[pos].kind != MO_MEM)
            continue;
        int use, def;
        mir_operand_roles(i, pos, &use, &def);
        if (def)
            return 1;
    }
    return 0;
}

/* The load that defines v, if v has a single definition that loads from a
 * symbol or a frame object without volatile; NULL otherwise. */
static MInst *plain_load(MFunc *mf, VInfo *v, int reg)
{
    MInst *d = v->def;
    if (v->ndefs != 1 || (d->op != M_MOV && d->op != M_FMOV) || d->vol || d->uses || d->defs ||
        d->ops[1].kind != MO_VREG || d->ops[1].reg != reg || d->ops[0].kind != MO_MEM ||
        (d->ops[0].base_kind != MB_SYM && d->ops[0].base_kind != MB_FRAME) ||
        mf->vreg_cls[reg] == VC_X87)
        return NULL;
    return d;
}

/* An instruction that reads a loaded value v as its source, into a
 * register (`mov v, r`, an extension of v, `add v, r`, `cmp v, r`, their
 * SSE forms), reads the memory again instead when v was loaded from a
 * symbol or a frame object earlier in the same block and nothing in
 * between may have written memory. The copies are what keep v live beside
 * r (the source of a two-address operation, an argument), and without
 * them v often dies at once. A load nothing reads any more is removed. */
static void reload_copies(MFunc *mf)
{
    int n = mf->nvregs;
    VInfo *vi = xmalloc(sizeof *vi * (size_t)n);
    count(mf, vi);
    /* v is available while avail[v] is the current epoch of its block */
    int64_t *avail = xcalloc((size_t)n, sizeof *avail);
    int64_t epoch = 0;
    for (MBlock *b = mf->blocks; b; b = b->next) {
        epoch++;
        for (MInst *i = b->first; i; i = i->next) {
            MOperand *s = &i->ops[0];
            if (s->kind == MO_VREG && s->reg < n && avail[s->reg] == epoch &&
                (i->ops[1].kind == MO_VREG || i->ops[1].kind == MO_PREG)) {
                MInst *d = vi[s->reg].def;
                int ok = 0;
                switch (i->op) {
                case M_MOV: case M_ADD: case M_SUB: case M_AND: case M_OR: case M_XOR:
                case M_CMP: case M_TEST: case M_IMUL:
                    ok = d->op == M_MOV && i->size <= d->size;
                    break;
                case M_MOVSX: case M_MOVZX:
                    ok = d->op == M_MOV && i->ssize <= d->size;
                    break;
                case M_FMOV: case M_ADDSF: case M_SUBSF: case M_MULSF: case M_DIVSF:
                case M_UCOMI:
                    ok = d->op == M_FMOV && i->size == d->size;
                    break;
                default:
                    break;
                }
                if (ok) {
                    vi[s->reg].nuses--;
                    *s = d->ops[0];
                }
            }
            if (writes_memory(i))
                epoch++;
            if (i->ops[1].kind == MO_VREG && i->ops[1].reg < n &&
                plain_load(mf, &vi[i->ops[1].reg], i->ops[1].reg) == i)
                avail[i->ops[1].reg] = epoch;
        }
    }
    for (int r = 1; r < n; r++)
        if (vi[r].nuses == 0 && plain_load(mf, &vi[r], r))
            unlink_inst(vi[r].def_block, vi[r].def);
    free(avail);
    free(vi);
}

/* A source of a recomputed pair: a constant of .rodata or a plain,
 * non-volatile memory operand without registers. */
static int pair_source(const MInst *i, const MOperand *o)
{
    return o->kind == MO_MEM && o->index < 0 && !i->vol &&
           (o->base_kind == MB_LABEL || o->base_kind == MB_SYM || o->base_kind == MB_FRAME);
}

/* `movsd v, d` where v, read again later, is computed by the pair
 * `movsd a, v; op b, v` of memory sources: d is computed by the same pair,
 * when no memory may have changed in between. The move could not be
 * coalesced, as v and d live together; the pair costs no register and
 * changes no flags. */
static void recompute_pairs(MFunc *mf)
{
    int n = mf->nvregs;
    VInfo *vi = xmalloc(sizeof *vi * (size_t)n);
    count(mf, vi);
    MInst **pair = xcalloc((size_t)n, sizeof *pair);
    MBlock **where = xcalloc((size_t)n, sizeof *where);
    long *epoch = xcalloc((size_t)n, sizeof *epoch);
    long now = 0;
    for (MBlock *b = mf->blocks; b; b = b->next) {
        for (MInst *i = b->first; i; i = i->next) {
            MInst *p = i->prev;
            if (p && p->op == M_FMOV && p->ops[1].kind == MO_VREG &&
                (i->op == M_ADDSF || i->op == M_SUBSF || i->op == M_MULSF || i->op == M_DIVSF) &&
                i->ops[1].kind == MO_VREG && i->ops[1].reg == p->ops[1].reg && p->size == i->size &&
                !p->uses && !p->defs && !i->uses && !i->defs && i->ops[1].reg < n &&
                vi[i->ops[1].reg].ndefs == 2 && pair_source(p, &p->ops[0]) &&
                pair_source(i, &i->ops[0])) {
                pair[i->ops[1].reg] = i;
                where[i->ops[1].reg] = b;
                epoch[i->ops[1].reg] = now;
            }
            if (i->op == M_FMOV && i->ops[0].kind == MO_VREG && i->ops[1].kind == MO_VREG &&
                !i->uses && !i->defs) {
                int v = i->ops[0].reg;
                MInst *q = v < n && where[v] == b ? pair[v] : NULL;
                MInst *a = q ? q->prev : NULL;
                int stable = a && (epoch[v] == now ||
                                   (a->ops[0].base_kind == MB_LABEL && q->ops[0].base_kind == MB_LABEL));
                if (stable && vi[v].nuses > 1 && i->size == q->size &&
                    mf->vreg_size[i->ops[1].reg] == mf->vreg_size[v]) {
                    MInst *op = mir_new_inst(q->op, q->size);
                    op->ops[0] = q->ops[0];
                    op->ops[1] = i->ops[1];
                    i->ops[0] = a->ops[0];
                    i->vol = 0;
                    mir_insert_after(b, i, op);
                    vi[v].nuses--;
                    i = op;
                }
            }
            if (writes_memory(i))
                now++;
        }
        now++;
    }
    free(epoch);
    free(where);
    free(pair);
    free(vi);
}

/* A value of a vector register that lives across a call: no register
 * survives the call, so the allocator gives it a stack slot, and with the
 * slot every read of the value, also those before the call. When the value
 * belongs to one block (defined there before any read, and named nowhere
 * else), a copy into a fresh register right before the first call it lives
 * across takes the reads after the call; the reads before it keep the
 * register, and only the copy goes to memory. */
static void split_across_calls(MFunc *mf)
{
    int n = mf->nvregs;
    MBlock **home = xcalloc((size_t)n, sizeof *home);
    unsigned char *bad = xcalloc((size_t)n, 1);
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                if (o->kind != MO_VREG || o->reg <= 0 || o->reg >= n)
                    continue;
                int r = o->reg, use, def;
                if (home[r] && home[r] != b) {
                    bad[r] = 1;
                    continue;
                }
                if (!home[r]) {
                    mir_operand_roles(i, pos, &use, &def);
                    home[r] = b;
                    if (use || !def || mf->vreg_cls[r] != VC_XMM)
                        bad[r] = 1;
                }
            }
    int *last = xcalloc((size_t)n, sizeof *last);
    int *ren = xcalloc((size_t)n, sizeof *ren);
    MBlock **listed = xcalloc((size_t)n, sizeof *listed);
    FoldVec live = {0};
    for (MBlock *b = mf->blocks; b; b = b->next) {
        int idx = 0;
        for (MInst *i = b->first; i; i = i->next, idx++)
            for (int pos = 0; pos < 2; pos++)
                if (i->ops[pos].kind == MO_VREG && i->ops[pos].reg > 0 && i->ops[pos].reg < n)
                    last[i->ops[pos].reg] = idx;
        live.len = 0;
        idx = 0;
        for (MInst *i = b->first; i; i = i->next, idx++) {
            if (i->op == M_CALL || i->op == M_CALL_IND) {
                size_t keep = 0;
                for (size_t k = 0; k < live.len; k++) {
                    int r = live.data[k];
                    if (ren[r] || last[r] <= idx)
                        continue;
                    live.data[keep++] = r;
                    int t = mir_new_vreg(mf, mf->vreg_size[r], VC_XMM);
                    MInst *c = mir_new_inst(M_FMOV, mf->vreg_size[r]);
                    c->ops[0].kind = c->ops[1].kind = MO_VREG;
                    c->ops[0].index = c->ops[1].index = -1;
                    c->ops[0].reg = r;
                    c->ops[1].reg = t;
                    mir_insert_before(b, i, c);
                    ren[r] = t;
                }
                live.len = keep;
            }
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                if (o->kind != MO_VREG || o->reg <= 0 || o->reg >= n || bad[o->reg] ||
                    home[o->reg] != b)
                    continue;
                if (ren[o->reg]) {
                    o->reg = ren[o->reg];
                    continue;
                }
                if (listed[o->reg] != b) {
                    listed[o->reg] = b;
                    vec_push(&live, o->reg);
                }
            }
        }
    }
    vec_free(&live);
    free(listed);
    free(ren);
    free(last);
    free(bad);
    free(home);
}

void mir_fold_operands(MFunc *mf)
{
    int n = mf->nvregs;
    if (n == 0)
        return;
    VInfo *vi = xmalloc(sizeof *vi * (size_t)n);
    count(mf, vi);
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            for (int pos = 0; pos < 2; pos++) {
                MOperand *o = &i->ops[pos];
                int r;
                if (o->kind == MO_MEM && o->base_kind == MB_VREG) {
                    r = o->base;
                } else if (o->kind == MO_VREG) {
                    int use, def;
                    mir_operand_roles(i, pos, &use, &def);
                    if (!use || def)
                        continue;
                    r = o->reg;
                } else {
                    continue;
                }
                /* the kind as the definition stands now: folding its own
                 * operand can turn `lea k(v), r` into an address */
                RKind k = r > 0 && r < n && vi[r].ndefs == 1 ? kind_of(mf, &vi[r], r) : RK_NONE;
                if (k == RK_NONE || vi[r].def == i)
                    continue;
                fold_use(mf, b, i, pos, &vi[r], k);
            }
    for (int r = 1; r < n; r++)
        if (vi[r].ndefs == 1 && vi[r].nuses == 0 && kind_of(mf, &vi[r], r) != RK_NONE)
            unlink_inst(vi[r].def_block, vi[r].def);
    free(vi);
    commute_ops(mf);
    reload_copies(mf);
    commute_ops(mf);
    recompute_pairs(mf);
    split_across_calls(mf);
}
