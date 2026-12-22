/* The peephole pass over the MIR of -O1 (vault/CONTRACT.md, section 4.3,
 * step 8), after register allocation, when every operand is a physical
 * register, an immediate or memory.
 *
 * Moves and loads. Walking each block forwards, the pass remembers what
 * each general register is known to hold: a copy of another register, an
 * immediate, or the contents of a stack location of the %rbp frame (an
 * object of the frame or a spill slot), each at the size of the move that
 * established it. A move whose destination already holds its source at
 * that size is removed (this covers the reverse of a previous move and a
 * repeated immediate); a load of a location some register holds becomes a
 * move from that register, or disappears if it is the destination; a store
 * of a register to the location it was loaded from or stored to is
 * removed. Knowledge dies with any write to the register (explicit or
 * implicit), with any write that may reach the location (a store through
 * a pointer may reach any object of the frame, never a spill slot), at
 * calls and string instructions, and at the start of every block. Vector
 * moves are not tracked (movss and movsd between registers keep the upper
 * lanes, which loads clear).
 *
 * Comparisons with zero. cmp $0, %reg becomes test %reg, %reg, which sets
 * every flag the same way.
 *
 * Adds. A move followed by an add to its destination becomes one lea
 * (peep_lea).
 *
 * Jumps. A jump or conditional jump to a block that only jumps elsewhere
 * goes straight there; jcc L; jmp L becomes jmp L; jcc next; jmp L becomes
 * the inverse jcc L; a jump to the block laid out next is removed (the
 * emitter then labels only the blocks something jumps to).
 *
 * Afterwards the callee-saved registers in use are counted again, since
 * the pass may remove their only references. */
#include "mir.h"

#include <string.h>

#define CALLEE_SAVED_REGS                                                       \
    (REG_BIT(R_RBX) | REG_BIT(R_R12) | REG_BIT(R_R13) | REG_BIT(R_R14) | REG_BIT(R_R15))
#define THREAD_HOPS 16

typedef struct Known {
    int valid;
    int size;
    MOperand src; /* MO_PREG, MO_IMM or a frame location */
} Known;

static void unlink_minst(MBlock *b, MInst *i)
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

static int same_sym(const char *a, const char *b)
{
    if (!a || !b)
        return a == b;
    return strcmp(a, b) == 0;
}

static int operand_equal(const MOperand *a, const MOperand *b)
{
    if (a->kind != b->kind)
        return 0;
    switch (a->kind) {
    case MO_PREG: case MO_VREG:
        return a->reg == b->reg;
    case MO_IMM:
        return a->imm == b->imm && same_sym(a->sym, b->sym);
    case MO_MEM:
        return a->base_kind == b->base_kind && a->base == b->base && a->index == b->index &&
               a->scale == b->scale && a->disp == b->disp && same_sym(a->sym, b->sym);
    default:
        return 1;
    }
}

/* A location of the %rbp frame, which no register in it can change. */
static int is_frame_loc(const MOperand *o)
{
    return o->kind == MO_MEM && (o->base_kind == MB_FRAME || o->base_kind == MB_SPILL);
}

static int is_gpr(const MOperand *o)
{
    return o->kind == MO_PREG && !REG_IS_XMM(o->reg);
}

static void forget_all(Known *k)
{
    memset(k, 0, sizeof(Known) * R_NUM);
}

/* Register r changes: what it holds and every copy of it are forgotten. */
static void forget_reg(Known *k, int r)
{
    k[r].valid = 0;
    for (int q = 0; q < R_NUM; q++)
        if (k[q].valid && k[q].src.kind == MO_PREG && k[q].src.reg == r)
            k[q].valid = 0;
}

/* Memory at m is written. */
static void forget_mem(Known *k, const MOperand *m)
{
    for (int q = 0; q < R_NUM; q++) {
        if (!k[q].valid || k[q].src.kind != MO_MEM)
            continue;
        if (is_frame_loc(m)) {
            /* distinct frame objects and spill slots do not overlap */
            if (k[q].src.base_kind == m->base_kind && k[q].src.base == m->base)
                k[q].valid = 0;
        } else if (k[q].src.base_kind != MB_SPILL) {
            k[q].valid = 0; /* a pointer may reach any object of the frame */
        }
    }
}

static void forget_defs(Known *k, MInst *i)
{
    switch (i->op) {
    case M_CALL: case M_CALL_IND: case M_REP_MOVSB: case M_REP_STOSB:
        forget_all(k);
        return;
    default:
        break;
    }
    for (int pos = 0; pos < 2; pos++) {
        MOperand *o = &i->ops[pos];
        if (o->kind == MO_NONE || o->kind == MO_IMM)
            continue;
        int use, def;
        mir_operand_roles(i, pos, &use, &def);
        if (!def)
            continue;
        if (o->kind == MO_PREG && o->reg < R_NUM)
            forget_reg(k, o->reg);
        else if (o->kind == MO_VREG)
            forget_all(k); /* not expected after allocation */
        else if (o->kind == MO_MEM)
            forget_mem(k, o);
    }
    for (int r = 0; r < R_NUM; r++)
        if (i->defs & REG_BIT(r))
            forget_reg(k, r);
}

/* The register that holds frame location m at size `size`, or -1. */
static int holder(Known *k, const MOperand *m, int size)
{
    for (int r = 0; r < R_NUM; r++)
        if (k[r].valid && k[r].size == size && operand_equal(&k[r].src, m))
            return r;
    return -1;
}

/* Handles a general register move; returns whether it was removed. */
static int peep_move(Known *k, MBlock *b, MInst *i)
{
    MOperand *src = &i->ops[0], *dst = &i->ops[1];
    int size = i->size;
    if (is_gpr(dst)) {
        int p = dst->reg;
        if (src->kind == MO_PREG && src->reg == p && size == 8) {
            unlink_minst(b, i);
            return 1;
        }
        if (k[p].valid && k[p].size == size && operand_equal(&k[p].src, src)) {
            unlink_minst(b, i);
            return 1;
        }
        if (is_gpr(src) && k[src->reg].valid && k[src->reg].size == size &&
            k[src->reg].src.kind == MO_PREG && k[src->reg].src.reg == p) {
            unlink_minst(b, i);
            return 1;
        }
        if (is_frame_loc(src)) {
            int r = holder(k, src, size);
            if (r == p) {
                unlink_minst(b, i);
                return 1;
            }
            if (r >= 0) {
                MOperand m = *src;
                memset(src, 0, sizeof *src);
                src->kind = MO_PREG;
                src->reg = r;
                forget_reg(k, p);
                k[p].valid = 1;
                k[p].size = size;
                k[p].src = m;
                return 0;
            }
        }
        forget_reg(k, p);
        if (src->kind == MO_PREG || src->kind == MO_IMM || is_frame_loc(src)) {
            k[p].valid = 1;
            k[p].size = size;
            k[p].src = *src;
        }
        return 0;
    }
    if (is_frame_loc(dst)) {
        if (is_gpr(src) && k[src->reg].valid && k[src->reg].size == size &&
            operand_equal(&k[src->reg].src, dst)) {
            unlink_minst(b, i); /* the location already holds this value */
            return 1;
        }
        forget_mem(k, dst);
        if (is_gpr(src)) {
            /* what src held is superseded by the location it now matches */
            forget_reg(k, src->reg);
            k[src->reg].valid = 1;
            k[src->reg].size = size;
            k[src->reg].src = *dst;
        }
        return 0;
    }
    forget_defs(k, i);
    return 0;
}

static void peep_block(MBlock *b)
{
    Known k[R_NUM];
    forget_all(k);
    MInst *next;
    for (MInst *i = b->first; i; i = next) {
        next = i->next;
        if (i->op == M_CMP && i->ops[0].kind == MO_IMM && i->ops[0].imm == 0 && !i->ops[0].sym &&
            is_gpr(&i->ops[1])) {
            i->op = M_TEST;
            i->ops[0] = i->ops[1];
        }
        if (i->op == M_MOV && (is_gpr(&i->ops[0]) || i->ops[0].kind == MO_IMM ||
                               is_frame_loc(&i->ops[0])) &&
            (is_gpr(&i->ops[1]) || is_frame_loc(&i->ops[1]))) {
            peep_move(k, b, i);
            continue;
        }
        forget_defs(k, i);
    }
}

/* ---- three-address adds ---- */

static int reads_flags(MInst *i)
{
    return i && (i->op == M_SETCC || i->op == M_JCC);
}

/* `mov %a, %d; add %b, %d` becomes `lea (%a,%b), %d`, and `mov %a, %d;
 * add $k, %d` (or sub $k) becomes `lea k(%a), %d`, at 32 and 64 bits: the
 * copy goes, and lea leaves the flags alone, which no instruction after
 * an add of the selector reads (it is checked anyway). */
static void peep_lea(MBlock *b)
{
    MInst *next;
    for (MInst *i = b->first; i && i->next; i = next) {
        next = i->next;
        MInst *j = i->next;
        if (i->op != M_MOV || (i->size != 4 && i->size != 8) || !is_gpr(&i->ops[0]) ||
            !is_gpr(&i->ops[1]) || i->ops[0].reg == i->ops[1].reg || i->uses || i->defs)
            continue;
        if ((j->op != M_ADD && j->op != M_SUB) || j->size != i->size || !is_gpr(&j->ops[1]) ||
            j->ops[1].reg != i->ops[1].reg || j->uses || j->defs || reads_flags(j->next))
            continue;
        MOperand *s = &j->ops[0];
        MOperand m = {0};
        m.kind = MO_MEM;
        m.base_kind = MB_PREG;
        m.base = i->ops[0].reg;
        m.index = -1;
        m.scale = 1;
        if (j->op == M_ADD && is_gpr(s) && s->reg != j->ops[1].reg)
            m.index = s->reg;
        else if (s->kind == MO_IMM && !s->sym && s->imm > INT32_MIN && s->imm <= INT32_MAX)
            m.disp = j->op == M_ADD ? s->imm : -s->imm;
        else
            continue;
        j->op = M_LEA;
        j->ops[0] = m;
        next = j;
        unlink_minst(b, i);
    }
}

/* ---- jumps ---- */

static MBlock *final_target(MBlock *t)
{
    MBlock *start = t;
    for (int hop = 0; hop < THREAD_HOPS; hop++) {
        MInst *first = t->first;
        if (!first || first->op != M_JMP || first->target == t || first->target == start)
            break;
        t = first->target;
    }
    return t;
}

static MCond inverse(MCond cc)
{
    static const MCond inv[] = {CC_NE, CC_E, CC_GE, CC_G, CC_LE, CC_L,
                                CC_AE, CC_A, CC_BE, CC_B, CC_NP, CC_P};
    return inv[cc];
}

static void peep_jumps(MFunc *mf)
{
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            if ((i->op == M_JMP || i->op == M_JCC) && i->target)
                i->target = final_target(i->target);
    for (size_t k = 0; k < mf->tables.len; k++) {
        MJumpTable *t = mf->tables.data[k];
        for (int64_t j = 0; j < t->n; j++)
            t->targets[j] = final_target(t->targets[j]);
    }
    for (MBlock *b = mf->blocks; b; b = b->next) {
        MInst *last = b->last;
        if (last && last->op == M_JMP && last->prev && last->prev->op == M_JCC) {
            MInst *jcc = last->prev;
            if (jcc->target == last->target) {
                unlink_minst(b, jcc);
            } else if (jcc->target == b->next) {
                jcc->cc = inverse(jcc->cc);
                jcc->target = last->target;
                unlink_minst(b, last);
            }
        }
        last = b->last;
        if (last && (last->op == M_JMP || last->op == M_JCC) && last->target == b->next)
            unlink_minst(b, last);
    }
}

/* The callee-saved registers the body names, as regalloc's finish counts
 * them. */
static void count_saved(MFunc *mf)
{
    unsigned used = 0;
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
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
    mf->saved_regs = used & CALLEE_SAVED_REGS;
}

void mir_peephole(MFunc *mf)
{
    for (MBlock *b = mf->blocks; b; b = b->next) {
        peep_block(b);
        peep_lea(b);
    }
    peep_jumps(mf);
    count_saved(mf);
}
