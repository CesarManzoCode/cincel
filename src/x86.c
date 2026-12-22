/* Instruction selection from the IR to x86-64 MIR, the -O0 placement of
 * virtual registers in stack slots and the frame layout (vault/CONTRACT.md,
 * sections 2.7 and 4.2).
 *
 * Selection is one IR instruction at a time and keeps every IR virtual
 * register as an MIR virtual register of the same number and size, which
 * regalloc.c assigns at -O1. Operations narrower than 32
 * bits that x86 lacks (8-bit multiplication, 8- and 16-bit division) work
 * on values extended to 32 bits. Fixed registers are written as physical
 * operands or implicit uses and defs.
 *
 * float and double use scalar SSE: constants come from .rodata, negation
 * and absolute value are a mask applied with xorps/andps, comparisons read
 * the parity flag so that a NaN compares unordered (C11 F.3, IEC 60559:
 * only != is true). long double uses the x87 stack between memory homes:
 * every value is loaded, operated on and stored back within the selection
 * of one IR instruction, so the stack is empty between them. The precision
 * control of the control word is never changed; the rounding control is
 * set to truncation only around the conversions to integers (fistp) and
 * restored right after. Conversions between unsigned long and floating
 * point: from floating, a value of 2^63 or more is reduced by 2^63 before
 * the signed conversion and gets its top bit back; to floating, the
 * integer is loaded exactly into the x87 (64-bit significand), 2^64 is
 * added when its top bit was set, and the one rounding is the final store.
 *
 * Calls, parameters and results follow abi.c: eightbytes of structures and
 * unions travel in general or vector registers, the rest in the argument
 * area; long double is returned in %st(0); a result in memory goes through
 * the hidden pointer in %rdi, which the callee returns in %rax. A variadic
 * function saves the six general and eight vector argument registers in a
 * register save area at entry, and va_arg reads it or the overflow area by
 * the classification of the type, as the ABI describes in 3.5.7.
 *
 * Thread-local storage uses the initial-exec model (the offset from the
 * GOT, @GOTTPOFF) for symbols defined elsewhere and the local-exec model
 * (@TPOFF) for those defined in this unit, which is valid in executables.
 *
 * The frame is addressed from %rbp: frame objects (IR slots and the ones
 * the selector adds), then the spill slots (shared by virtual registers
 * whose lives do not overlap; see assign_spill_slots), rounded so that
 * with the callee-saved registers pushed below them %rsp stays 16-byte
 * aligned at every call.
 * Slots aligned beyond 16 bytes live in an area whose aligned start is
 * computed once at entry. */
#include "mir.h"

#include <string.h>

typedef struct Sel {
    IrFunc *f;
    MFunc *mf;
    MBlock *cur;
    MBlock **bmap;        /* IR block id -> MBlock */
    int aligned_base;     /* vreg with the start of the over-aligned area */
    int64_t *aligned_off; /* per IR slot: offset in that area, or -1 */
    AbiCall params;       /* where the parameters arrive */
    int ret_ptr;          /* vreg with the hidden result pointer; 0 if none */
    int save_area;        /* frame object of the register save area; -1 if none */
    int scratch;          /* 16-byte frame object for x87 transfers; -1 until used */
    int cw;               /* frame object for two x87 control words; -1 until used */
    int optimize;         /* -O1: variables of the unit through their local alias */
    IrInst **const_def;   /* -O1, by vreg: its only definition if an IR_CONST */
} Sel;

static Sel S;

/* ---- operands ---- */

static MOperand op_vreg(int v)
{
    MOperand o = {0};
    o.kind = MO_VREG;
    o.reg = v;
    o.index = -1;
    return o;
}

static MOperand op_preg(int r)
{
    MOperand o = {0};
    o.kind = MO_PREG;
    o.reg = r;
    o.index = -1;
    return o;
}

static MOperand op_imm(int64_t v)
{
    MOperand o = {0};
    o.kind = MO_IMM;
    o.imm = v;
    o.index = -1;
    return o;
}

static MOperand op_mem(MBase kind, int base, int64_t disp, const char *sym)
{
    MOperand o = {0};
    o.kind = MO_MEM;
    o.base_kind = kind;
    o.base = base;
    o.index = -1;
    o.scale = 1;
    o.disp = disp;
    o.sym = sym;
    return o;
}

/* Memory operand `m` moved `d` bytes further. */
static MOperand mem_at(MOperand m, int64_t d)
{
    m.disp += d;
    return m;
}

static int fits32(int64_t v)
{
    return v >= INT32_MIN && v <= INT32_MAX;
}

/* ---- instructions ---- */

static void append(MBlock *b, MInst *i)
{
    i->prev = b->last;
    i->next = NULL;
    if (b->last)
        b->last->next = i;
    else
        b->first = i;
    b->last = i;
}

void mir_insert_before(MBlock *b, MInst *at, MInst *i)
{
    i->next = at;
    i->prev = at->prev;
    if (at->prev)
        at->prev->next = i;
    else
        b->first = i;
    at->prev = i;
}

void mir_insert_after(MBlock *b, MInst *at, MInst *i)
{
    i->prev = at;
    i->next = at->next;
    if (at->next)
        at->next->prev = i;
    else
        b->last = i;
    at->next = i;
}

MInst *mir_new_inst(MOp op, int size)
{
    MInst *i = arena_alloc(&fn_arena, sizeof *i);
    i->op = op;
    i->size = size;
    i->ops[0].index = -1;
    i->ops[1].index = -1;
    return i;
}

static MInst *ins0(MOp op, int size)
{
    MInst *i = mir_new_inst(op, size);
    append(S.cur, i);
    return i;
}

static MInst *ins1(MOp op, int size, MOperand a)
{
    MInst *i = ins0(op, size);
    i->ops[0] = a;
    return i;
}

static MInst *ins2(MOp op, int size, MOperand src, MOperand dst)
{
    MInst *i = ins0(op, size);
    i->ops[0] = src;
    i->ops[1] = dst;
    return i;
}

static MInst *ins_ext(MOp op, int ssize, int size, MOperand src, MOperand dst)
{
    MInst *i = ins2(op, size, src, dst);
    i->ssize = ssize;
    return i;
}

/* ---- blocks ---- */

/* A new block laid out right after `after`; selection may split an IR
 * block into several (va_arg, conversions to unsigned long). */
static MBlock *new_block_after(MBlock *after)
{
    MFunc *mf = S.mf;
    MBlock *b = arena_alloc(&fn_arena, sizeof *b);
    b->id = mf->nblocks++;
    b->next = after->next;
    after->next = b;
    if (mf->blocks_tail == after)
        mf->blocks_tail = b;
    return b;
}

static void jump(MBlock *target)
{
    MInst *j = ins0(M_JMP, 0);
    j->target = target;
}

/* Ends the current block with "if cc goto target" and continues in a new
 * block laid out right after it, so that every block ends in its jumps. */
static void branch_if(MCond cc, MBlock *target)
{
    MInst *j = ins0(M_JCC, 0);
    j->cc = cc;
    j->target = target;
    MBlock *next = new_block_after(S.cur);
    jump(next);
    S.cur = next;
}

/* ---- virtual registers ---- */

int mir_new_vreg(MFunc *mf, int size, MVClass cls)
{
    if (mf->nvregs == mf->vreg_cap) {
        int cap = mf->vreg_cap * 2;
        int *n = arena_alloc(&fn_arena, sizeof(int) * (size_t)cap);
        memcpy(n, mf->vreg_size, sizeof(int) * (size_t)mf->nvregs);
        unsigned char *c = arena_alloc(&fn_arena, (size_t)cap);
        memcpy(c, mf->vreg_cls, (size_t)mf->nvregs);
        mf->vreg_size = n;
        mf->vreg_cls = c;
        mf->vreg_cap = cap;
    }
    mf->vreg_size[mf->nvregs] = size;
    mf->vreg_cls[mf->nvregs] = (unsigned char)cls;
    return mf->nvregs++;
}

static int new_vreg(int size)
{
    return mir_new_vreg(S.mf, size, VC_GPR);
}

/* A vector register for a float (4) or a double (8). */
static int new_xvreg(int size)
{
    return mir_new_vreg(S.mf, size, VC_XMM);
}

static int vsize(int v)
{
    return S.mf->vreg_size[v];
}

static MVClass class_of(IrType t)
{
    if (t == IT_F80)
        return VC_X87;
    return t == IT_F32 || t == IT_F64 ? VC_XMM : VC_GPR;
}

/* `v` of `from` bytes widened to `to` bytes. */
static int extend(int v, int from, int to, int is_signed)
{
    int d = new_vreg(to);
    ins_ext(is_signed ? M_MOVSX : M_MOVZX, from, to, op_vreg(v), op_vreg(d));
    return d;
}

static int frame_obj(int64_t size, int align)
{
    MFunc *mf = S.mf;
    if (mf->nframe == mf->frame_cap) {
        int cap = mf->frame_cap ? mf->frame_cap * 2 : 16;
        MFrameObj *n = arena_alloc(&fn_arena, sizeof(MFrameObj) * (size_t)cap);
        if (mf->nframe)
            memcpy(n, mf->frame, sizeof(MFrameObj) * (size_t)mf->nframe);
        mf->frame = n;
        mf->frame_cap = cap;
    }
    MFrameObj *o = &mf->frame[mf->nframe];
    o->size = size;
    o->align = align;
    return mf->nframe++;
}

/* 16 bytes of the frame to move values between the integer, SSE and x87
 * units, which only meet in memory. */
static MOperand scratch_mem(int64_t disp)
{
    if (S.scratch < 0)
        S.scratch = frame_obj(16, 16);
    return op_mem(MB_FRAME, S.scratch, disp, NULL);
}

static MOperand cw_mem(int64_t disp)
{
    if (S.cw < 0)
        S.cw = frame_obj(4, 2);
    return op_mem(MB_FRAME, S.cw, disp, NULL);
}

/* The memory of IR slot `s`, plus disp. */
static MOperand slot_mem(IrSlot *s, int64_t disp)
{
    if (S.aligned_off[s->id] >= 0)
        return op_mem(MB_VREG, S.aligned_base, S.aligned_off[s->id] + disp, NULL);
    return op_mem(MB_FRAME, s->id, disp, NULL);
}

/* ---- constants in .rodata ---- */

static MOperand const_mem(const unsigned char *bytes, int size, int align)
{
    MFunc *mf = S.mf;
    for (size_t k = 0; k < mf->consts.len; k++) {
        MConst *c = mf->consts.data[k];
        if (c->size == size && c->align == align && !memcmp(c->bytes, bytes, (size_t)size))
            return op_mem(MB_LABEL, 0, 0, c->label);
    }
    MConst *c = arena_alloc(&fn_arena, sizeof *c);
    memcpy(c->bytes, bytes, (size_t)size);
    c->size = size;
    c->align = align;
    char *label = format(".LCF%d_%d", mf->index, (int)mf->consts.len);
    c->label = intern_cstr(label);
    free(label);
    vec_push(&mf->consts, c);
    return op_mem(MB_LABEL, 0, 0, c->label);
}

/* An integer constant of `size` bytes (little-endian), aligned to its size. */
static MOperand const_int(uint64_t v, int size)
{
    unsigned char b[8];
    for (int k = 0; k < size; k++)
        b[k] = (unsigned char)(v >> (8 * k));
    return const_mem(b, size, size);
}

/* 2^63 as a float (size 4) or a double (size 8). */
static MOperand two_to_63(int size)
{
    return size == 4 ? const_int(0x5f000000u, 4) : const_int(0x43e0000000000000u, 8);
}

/* ---- moves of whole values and of bytes ---- */

static int fsize(IrType t)
{
    return ir_type_size(t);
}

/* dst = src for a value of IR type t; either side may be memory. */
static void move_typed(IrType t, MOperand src, MOperand dst)
{
    if (t == IT_F80) {
        ins1(M_FLD, 16, src);
        ins1(M_FSTP, 16, dst);
        return;
    }
    ins2(class_of(t) == VC_XMM ? M_FMOV : M_MOV, ir_type_size(t), src, dst);
}

static int piece(int64_t left)
{
    return left >= 8 ? 8 : left >= 4 ? 4 : left >= 2 ? 2 : 1;
}

/* A general virtual register holding the n (1 to 8) bytes at m,
 * zero-extended; it reads no byte beyond them. */
static int load_bytes(MOperand m, int n)
{
    int acc = new_vreg(8);
    int done = 0;
    while (done < n) {
        int s = piece(n - done);
        int t = done ? new_vreg(8) : acc;
        if (s == 8)
            ins2(M_MOV, 8, mem_at(m, done), op_vreg(t));
        else
            ins_ext(M_MOVZX, s, 8, mem_at(m, done), op_vreg(t));
        if (done) {
            ins2(M_SHL, 8, op_imm(8 * done), op_vreg(t));
            ins2(M_OR, 8, op_vreg(t), op_vreg(acc));
        }
        done += s;
    }
    return acc;
}

/* Stores the low n (1 to 8) bytes of general virtual register v at m;
 * it writes no byte beyond them. */
static void store_bytes(int v, MOperand m, int n)
{
    if (n == 1 || n == 2 || n == 4 || n == 8) {
        ins2(M_MOV, n, op_vreg(v), m);
        return;
    }
    int t = new_vreg(8);
    ins2(M_MOV, 8, op_vreg(v), op_vreg(t));
    int done = 0;
    while (done < n) {
        int s = piece(n - done);
        ins2(M_MOV, s, op_vreg(t), mem_at(m, done));
        done += s;
        if (done < n)
            ins2(M_SHR, 8, op_imm(8 * s), op_vreg(t));
    }
}

/* Copies n bytes from memory src to memory dst, which do not overlap.
 * Large blocks use rep movsb, which changes %rdi, %rsi and %rcx. */
static void copy_mem(MOperand src, MOperand dst, int64_t n)
{
    if (n > 64) {
        ins2(M_LEA, 8, dst, op_preg(R_RDI));
        ins2(M_LEA, 8, src, op_preg(R_RSI));
        ins2(M_MOV, 8, op_imm(n), op_preg(R_RCX));
        MInst *m = ins0(M_REP_MOVSB, 1);
        m->uses = REG_BIT(R_RDI) | REG_BIT(R_RSI) | REG_BIT(R_RCX);
        m->defs = m->uses;
        return;
    }
    int64_t done = 0;
    while (done < n) {
        int s = piece(n - done);
        int t = new_vreg(8);
        ins2(M_MOV, s, mem_at(src, done), op_vreg(t));
        ins2(M_MOV, s, op_vreg(t), mem_at(dst, done));
        done += s;
    }
}

/* Loads eightbyte `p` of the value at memory m into its register. */
static void load_part(MOperand m, AbiPart *p)
{
    MOperand src = mem_at(m, p->offset);
    if (p->cls == AC_SSE) {
        ins2(M_FMOV, p->size <= 4 ? 4 : 8, src, op_preg(p->reg));
        return;
    }
    if (p->size == 8 || p->size == 4) {
        ins2(M_MOV, p->size, src, op_preg(p->reg));
    } else if (p->size == 1 || p->size == 2) {
        ins_ext(M_MOVZX, p->size, 4, src, op_preg(p->reg));
    } else {
        int v = load_bytes(src, p->size);
        ins2(M_MOV, 8, op_vreg(v), op_preg(p->reg));
    }
}

/* Stores eightbyte `p` from its register into the value at memory m. */
static void store_part(AbiPart *p, MOperand m)
{
    MOperand dst = mem_at(m, p->offset);
    if (p->cls == AC_SSE) {
        ins2(M_FMOV, p->size <= 4 ? 4 : 8, op_preg(p->reg), dst);
        return;
    }
    if (p->size == 1 || p->size == 2 || p->size == 4 || p->size == 8) {
        ins2(M_MOV, p->size, op_preg(p->reg), dst);
        return;
    }
    int v = new_vreg(8);
    ins2(M_MOV, 8, op_preg(p->reg), op_vreg(v));
    store_bytes(v, dst, p->size);
}

/* ---- conditions ---- */

static MCond cond_of(IrOp op)
{
    switch (op) {
    case IR_EQ: return CC_E;
    case IR_NE: return CC_NE;
    case IR_SLT: return CC_L;
    case IR_SLE: return CC_LE;
    case IR_SGT: return CC_G;
    case IR_SGE: return CC_GE;
    case IR_ULT: return CC_B;
    case IR_ULE: return CC_BE;
    case IR_UGT: return CC_A;
    case IR_UGE: return CC_AE;
    default: UNREACHABLE();
    }
}

/* ---- integer selection ---- */

static void sel_slot_addr(IrInst *i)
{
    int id = i->slot->id;
    if (S.aligned_off[id] >= 0) {
        ins2(M_MOV, 8, op_vreg(S.aligned_base), op_vreg(i->dst));
        if (S.aligned_off[id])
            ins2(M_ADD, 8, op_imm(S.aligned_off[id]), op_vreg(i->dst));
        return;
    }
    ins2(M_LEA, 8, op_mem(MB_FRAME, id, 0, NULL), op_vreg(i->dst));
}

/* dst += imm, through a register when imm needs 64 bits. */
static void add_offset(int dst, int64_t imm)
{
    if (!imm)
        return;
    if (fits32(imm)) {
        ins2(M_ADD, 8, op_imm(imm), op_vreg(dst));
        return;
    }
    int k = new_vreg(8);
    ins2(M_MOV, 8, op_imm(imm), op_vreg(k));
    ins2(M_ADD, 8, op_vreg(k), op_vreg(dst));
}

/* The address of a thread-local object: the thread pointer at %fs:0 plus
 * the offset of the object in the TLS block, a link-time constant for an
 * object of this unit (local-exec) or read from the GOT (initial-exec). */
static void sel_tls_addr(IrInst *i)
{
    IrGlobal *g = i->sym;
    int t = new_vreg(8);
    ins2(M_MOV, 8, op_mem(MB_FS, 0, 0, NULL), op_vreg(t));
    if (g->is_defined) {
        MOperand off = op_imm(0);
        off.sym = g->name;
        ins2(M_ADD, 8, off, op_vreg(t));
    } else {
        ins2(M_ADD, 8, op_mem(MB_GOTTPOFF, 0, 0, g->name), op_vreg(t));
    }
    add_offset(t, i->imm);
    ins2(M_MOV, 8, op_vreg(t), op_vreg(i->dst));
}

/* Local symbols are reached directly; any other through the GOT, so that
 * the same code links into executables, PIEs and shared objects. At -O1 a
 * variable defined in the unit is reached directly too, through its local
 * alias (ir_local_alias). */
static void sel_global_addr(IrInst *i)
{
    IrGlobal *g = i->sym;
    if (g->is_tls) {
        sel_tls_addr(i);
        return;
    }
    const char *name = g->name;
    int direct = g->is_local;
    if (S.optimize && ir_has_local_alias(g)) {
        name = ir_local_alias(g);
        direct = 1;
    }
    if (direct && fits32(i->imm)) {
        ins2(M_LEA, 8, op_mem(MB_SYM, 0, i->imm, name), op_vreg(i->dst));
        return;
    }
    if (direct) {
        int t = new_vreg(8);
        ins2(M_LEA, 8, op_mem(MB_SYM, 0, 0, name), op_vreg(t));
        add_offset(t, i->imm);
        ins2(M_MOV, 8, op_vreg(t), op_vreg(i->dst));
        return;
    }
    if (!i->imm) {
        ins2(M_MOV, 8, op_mem(MB_GOT, 0, 0, g->name), op_vreg(i->dst));
        return;
    }
    int t = new_vreg(8);
    ins2(M_MOV, 8, op_mem(MB_GOT, 0, 0, g->name), op_vreg(t));
    add_offset(t, i->imm);
    ins2(M_MOV, 8, op_vreg(t), op_vreg(i->dst));
}

static void sel_alu(MOp op, IrInst *i)
{
    int size = ir_type_size(i->type);
    ins2(M_MOV, size, op_vreg(i->a), op_vreg(i->dst));
    ins2(op, size, op_vreg(i->b), op_vreg(i->dst));
}

static void sel_mul(IrInst *i)
{
    int size = ir_type_size(i->type);
    if (size > 1) {
        sel_alu(M_IMUL, i);
        return;
    }
    /* No 8-bit two-operand imul: the low byte of a 32-bit product. */
    int a = extend(i->a, 1, 4, 0);
    int b = extend(i->b, 1, 4, 0);
    ins2(M_IMUL, 4, op_vreg(b), op_vreg(a));
    ins2(M_MOV, 1, op_vreg(a), op_vreg(i->dst));
}

static void sel_div(IrInst *i)
{
    int size = ir_type_size(i->type);
    int is_signed = i->op == IR_SDIV || i->op == IR_SREM;
    int rem = i->op == IR_SREM || i->op == IR_UREM;
    int a = i->a, b = i->b;
    int wsize = size;
    if (size < 4) {
        a = extend(a, size, 4, is_signed);
        b = extend(b, size, 4, is_signed);
        wsize = 4;
    }
    ins2(M_MOV, wsize, op_vreg(a), op_preg(R_RAX));
    if (is_signed) {
        MInst *c = ins0(M_CEXT, wsize);
        c->uses = REG_BIT(R_RAX);
        c->defs = REG_BIT(R_RDX);
    } else {
        ins2(M_MOV, 4, op_imm(0), op_preg(R_RDX));
    }
    MInst *d = ins1(is_signed ? M_IDIV : M_DIV, wsize, op_vreg(b));
    d->uses = REG_BIT(R_RAX) | REG_BIT(R_RDX);
    d->defs = REG_BIT(R_RAX) | REG_BIT(R_RDX);
    ins2(M_MOV, size, op_preg(rem ? R_RDX : R_RAX), op_vreg(i->dst));
}

static void sel_shift(MOp op, IrInst *i)
{
    int size = ir_type_size(i->type);
    ins2(M_MOV, 1, op_vreg(i->b), op_preg(R_RCX));
    ins2(M_MOV, size, op_vreg(i->a), op_vreg(i->dst));
    ins2(op, size, op_preg(R_RCX), op_vreg(i->dst));
}

static void sel_unary(MOp op, IrInst *i)
{
    int size = ir_type_size(i->type);
    ins2(M_MOV, size, op_vreg(i->a), op_vreg(i->dst));
    ins1(op, size, op_vreg(i->dst));
}

static void sel_compare(IrInst *i)
{
    int size = ir_type_size(i->type);
    ins2(M_CMP, size, op_vreg(i->b), op_vreg(i->a));
    int t = new_vreg(1);
    MInst *s = ins1(M_SETCC, 1, op_vreg(t));
    s->cc = cond_of(i->op);
    ins_ext(M_MOVZX, 1, 4, op_vreg(t), op_vreg(i->dst));
}

/* ---- floating point ---- */

static void sel_fconst(IrInst *i)
{
    unsigned char b[16] = {0};
    ir_encode_float(b, i->type, i->fimm);
    if (i->type == IT_F80) {
        ins1(M_FLD, 16, const_mem(b, 16, 16));
        ins1(M_FSTP, 16, op_vreg(i->dst));
        return;
    }
    int size = fsize(i->type);
    ins2(M_FMOV, size, const_mem(b, size, size), op_vreg(i->dst));
}

static void sel_farith(IrInst *i)
{
    if (i->type == IT_F80) {
        static const MOp x87[] = {M_FADDP, M_FSUBP, M_FMULP, M_FDIVP};
        ins1(M_FLD, 16, op_vreg(i->a));
        ins1(M_FLD, 16, op_vreg(i->b));
        ins0(x87[i->op - IR_FADD], 0);
        ins1(M_FSTP, 16, op_vreg(i->dst));
        return;
    }
    static const MOp sse[] = {M_ADDSF, M_SUBSF, M_MULSF, M_DIVSF};
    int size = fsize(i->type);
    ins2(M_FMOV, size, op_vreg(i->a), op_vreg(i->dst));
    ins2(sse[i->op - IR_FADD], size, op_vreg(i->b), op_vreg(i->dst));
}

/* Negation flips the sign bit and absolute value clears it, for every
 * value including zeros, infinities and NaNs. */
static void sel_fsign(IrInst *i)
{
    int abs = i->op == IR_FABS;
    if (i->type == IT_F80) {
        ins1(M_FLD, 16, op_vreg(i->a));
        ins0(abs ? M_FABS : M_FCHS, 0);
        ins1(M_FSTP, 16, op_vreg(i->dst));
        return;
    }
    int size = fsize(i->type);
    uint64_t sign = size == 4 ? 0x80000000u : 0x8000000000000000u;
    uint64_t all = size == 4 ? 0xffffffffu : ~(uint64_t)0;
    int m = new_xvreg(size);
    ins2(M_FMOV, size, const_int(abs ? all & ~sign : sign, size), op_vreg(m));
    ins2(M_FMOV, size, op_vreg(i->a), op_vreg(i->dst));
    ins2(abs ? M_ANDPF : M_XORPF, size, op_vreg(m), op_vreg(i->dst));
}

/* Sets the flags as an unsigned comparison of x with y; unordered sets
 * ZF, PF and CF. */
static void float_flags(IrType t, int x, int y)
{
    if (t == IT_F80) {
        ins1(M_FLD, 16, op_vreg(y));
        ins1(M_FLD, 16, op_vreg(x));
        ins0(M_FUCOMIP, 0);
        ins0(M_FPOP, 0);
        return;
    }
    ins2(M_UCOMI, fsize(t), op_vreg(y), op_vreg(x));
}

static int setcc(MCond cc)
{
    int t = new_vreg(1);
    MInst *s = ins1(M_SETCC, 1, op_vreg(t));
    s->cc = cc;
    return t;
}

/* Ordered comparisons are false for a NaN; != is true. a < b is tested as
 * b > a, so that "above" (CF and ZF clear) excludes unordered. */
static void sel_fcompare(IrInst *i)
{
    int r;
    switch (i->op) {
    case IR_FEQ: {
        float_flags(i->type, i->a, i->b);
        r = setcc(CC_E);
        int p = setcc(CC_NP);
        ins2(M_AND, 1, op_vreg(p), op_vreg(r));
        break;
    }
    case IR_FNE: {
        float_flags(i->type, i->a, i->b);
        r = setcc(CC_NE);
        int p = setcc(CC_P);
        ins2(M_OR, 1, op_vreg(p), op_vreg(r));
        break;
    }
    case IR_FGT:
        float_flags(i->type, i->a, i->b);
        r = setcc(CC_A);
        break;
    case IR_FGE:
        float_flags(i->type, i->a, i->b);
        r = setcc(CC_AE);
        break;
    case IR_FLT:
        float_flags(i->type, i->b, i->a);
        r = setcc(CC_A);
        break;
    default:
        float_flags(i->type, i->b, i->a);
        r = setcc(CC_AE);
        break;
    }
    ins_ext(M_MOVZX, 1, 4, op_vreg(r), op_vreg(i->dst));
}

/* Rounding control set to truncation (bits 10-11 of the control word),
 * everything else of the caller's control word kept. */
static void trunc_begin(void)
{
    MOperand old = cw_mem(0), trunc = cw_mem(2);
    ins1(M_FNSTCW, 2, old);
    int w = new_vreg(4);
    ins_ext(M_MOVZX, 2, 4, old, op_vreg(w));
    ins2(M_OR, 4, op_imm(0x0c00), op_vreg(w));
    ins2(M_MOV, 2, op_vreg(w), trunc);
    ins1(M_FLDCW, 2, trunc);
}

static void trunc_end(void)
{
    ins1(M_FLDCW, 2, cw_mem(0));
}

/* Signed integer v of isize (4 or 8) bytes to floating type `to`. */
static void int_to_float(int v, int isize, IrType to, int dst)
{
    if (to != IT_F80) {
        ins_ext(M_CVTSI2F, isize, fsize(to), op_vreg(v), op_vreg(dst));
        return;
    }
    MOperand t = scratch_mem(0);
    ins2(M_MOV, isize, op_vreg(v), t);
    ins1(M_FILD, isize, t);
    ins1(M_FSTP, 16, op_vreg(dst));
}

/* Stores %st(0), popping it, into dst of floating type `to`. */
static void x87_result(IrType to, int dst)
{
    if (to == IT_F80) {
        ins1(M_FSTP, 16, op_vreg(dst));
        return;
    }
    MOperand t = scratch_mem(0);
    ins1(M_FSTP, fsize(to), t);
    ins2(M_FMOV, fsize(to), t, op_vreg(dst));
}

/* Unsigned 64-bit v to floating: exact in the x87, plus 2^64 (a float in
 * a two-entry table indexed by the top bit) if the top bit was set; the
 * final store is the only rounding. */
static void uint64_to_float(int v, IrType to, int dst)
{
    MOperand t = scratch_mem(0);
    ins2(M_MOV, 8, op_vreg(v), t);
    ins1(M_FILD, 8, t);
    static const unsigned char table[8] = {0, 0, 0, 0, 0x00, 0x00, 0x80, 0x5f};
    int k = new_vreg(8);
    ins2(M_MOV, 8, op_vreg(v), op_vreg(k));
    ins2(M_SHR, 8, op_imm(63), op_vreg(k));
    ins2(M_SHL, 8, op_imm(2), op_vreg(k));
    int base = new_vreg(8);
    ins2(M_LEA, 8, const_mem(table, 8, 4), op_vreg(base));
    ins2(M_ADD, 8, op_vreg(k), op_vreg(base));
    ins1(M_FADDM, 4, op_mem(MB_VREG, base, 0, NULL));
    x87_result(to, dst);
}

/* Floating v of type `from` to a signed integer of isize (4 or 8) bytes,
 * toward zero. */
static void float_to_int(int v, IrType from, int dst, int isize)
{
    if (from != IT_F80) {
        ins_ext(M_CVTTF2SI, fsize(from), isize, op_vreg(v), op_vreg(dst));
        return;
    }
    MOperand t = scratch_mem(0);
    trunc_begin();
    ins1(M_FLD, 16, op_vreg(v));
    ins1(M_FISTP, isize, t);
    trunc_end();
    ins2(M_MOV, isize, t, op_vreg(dst));
}

/* Floating v to unsigned 64 bits: values below 2^63 convert as signed;
 * the others are reduced by 2^63 (exactly) and get the top bit back. The
 * branch keeps the exception flags those of the one conversion done. */
static void float_to_uint64(int v, IrType from, int dst)
{
    MBlock *big = new_block_after(S.cur);
    MBlock *done = new_block_after(big);
    int top = new_vreg(8);
    if (from != IT_F80) {
        int fs = fsize(from);
        ins2(M_UCOMI, fs, two_to_63(fs), op_vreg(v));
        branch_if(CC_AE, big);
        ins_ext(M_CVTTF2SI, fs, 8, op_vreg(v), op_vreg(dst));
        jump(done);
        S.cur = big;
        int y = new_xvreg(fs);
        ins2(M_FMOV, fs, op_vreg(v), op_vreg(y));
        ins2(M_SUBSF, fs, two_to_63(fs), op_vreg(y));
        ins_ext(M_CVTTF2SI, fs, 8, op_vreg(y), op_vreg(dst));
    } else {
        MOperand t = scratch_mem(0);
        trunc_begin();
        ins1(M_FLD, 16, op_vreg(v));
        ins1(M_FLD, 4, two_to_63(4));
        ins0(M_FUCOMIP, 0); /* 2^63 against v; leaves v in %st(0) */
        branch_if(CC_BE, big);
        ins1(M_FISTP, 8, t);
        trunc_end();
        ins2(M_MOV, 8, t, op_vreg(dst));
        jump(done);
        S.cur = big;
        ins1(M_FSUBM, 4, two_to_63(4));
        ins1(M_FISTP, 8, t);
        trunc_end();
        ins2(M_MOV, 8, t, op_vreg(dst));
    }
    ins2(M_MOV, 8, op_imm(INT64_MIN), op_vreg(top));
    ins2(M_XOR, 8, op_vreg(top), op_vreg(dst));
    jump(done);
    S.cur = done;
}

static void sel_fconversion(IrInst *i)
{
    IrType from = i->src_type, to = i->type;
    switch (i->op) {
    case IR_FEXT: case IR_FTRUNC:
        if (from != IT_F80 && to != IT_F80) {
            ins_ext(M_CVTF2F, fsize(from), fsize(to), op_vreg(i->a), op_vreg(i->dst));
        } else if (to == IT_F80) {
            MOperand t = scratch_mem(0);
            ins2(M_FMOV, fsize(from), op_vreg(i->a), t);
            ins1(M_FLD, fsize(from), t);
            ins1(M_FSTP, 16, op_vreg(i->dst));
        } else {
            ins1(M_FLD, 16, op_vreg(i->a));
            x87_result(to, i->dst);
        }
        return;
    case IR_SITOF:
        int_to_float(i->a, ir_type_size(from), to, i->dst);
        return;
    case IR_UITOF:
        if (ir_type_size(from) == 4)
            int_to_float(extend(i->a, 4, 8, 0), 8, to, i->dst);
        else
            uint64_to_float(i->a, to, i->dst);
        return;
    case IR_FTOSI:
        float_to_int(i->a, from, i->dst, ir_type_size(to));
        return;
    case IR_FTOUI:
        if (ir_type_size(to) == 4) {
            /* every unsigned int is a non-negative long */
            int w = new_vreg(8);
            float_to_int(i->a, from, w, 8);
            ins2(M_MOV, 4, op_vreg(w), op_vreg(i->dst));
        } else {
            float_to_uint64(i->a, from, i->dst);
        }
        return;
    default:
        UNREACHABLE();
    }
}

static void sel_conversion(IrInst *i)
{
    int from = ir_type_size(i->src_type), to = ir_type_size(i->type);
    switch (i->op) {
    case IR_SEXT:
        ins_ext(M_MOVSX, from, to, op_vreg(i->a), op_vreg(i->dst));
        break;
    case IR_ZEXT:
        ins_ext(M_MOVZX, from, to, op_vreg(i->a), op_vreg(i->dst));
        break;
    case IR_TRUNC: case IR_PTOI: case IR_ITOP:
        ins2(M_MOV, to, op_vreg(i->a), op_vreg(i->dst));
        break;
    default:
        sel_fconversion(i);
    }
}

/* ---- memory ---- */

/* Blocks of at most this many bytes are copied with moves at -O1; longer
 * ones, and all at -O0, with rep movsb. */
#define INLINE_MEM_BYTES 64

static void sel_memcpy(IrInst *i)
{
    if (i->imm == 0)
        return;
    if (S.optimize && i->imm <= INLINE_MEM_BYTES) {
        copy_mem(op_mem(MB_VREG, i->b, 0, NULL), op_mem(MB_VREG, i->a, 0, NULL), i->imm);
        return;
    }
    ins2(M_MOV, 8, op_vreg(i->a), op_preg(R_RDI));
    ins2(M_MOV, 8, op_vreg(i->b), op_preg(R_RSI));
    ins2(M_MOV, 8, op_imm(i->imm), op_preg(R_RCX));
    MInst *m = ins0(M_REP_MOVSB, 1);
    m->uses = REG_BIT(R_RDI) | REG_BIT(R_RSI) | REG_BIT(R_RCX);
    m->defs = m->uses;
}

static void sel_memset(IrInst *i)
{
    if (i->imm == 0)
        return;
    ins2(M_MOV, 8, op_vreg(i->a), op_preg(R_RDI));
    ins2(M_MOV, 4, op_imm(i->imm2), op_preg(R_RAX));
    ins2(M_MOV, 8, op_imm(i->imm), op_preg(R_RCX));
    MInst *m = ins0(M_REP_STOSB, 1);
    m->uses = REG_BIT(R_RDI) | REG_BIT(R_RAX) | REG_BIT(R_RCX);
    m->defs = REG_BIT(R_RDI) | REG_BIT(R_RCX);
}

/* ---- calls ---- */

/* The integer argument classes of C11 6.5.2.2 after conversion: values
 * narrower than int are widened by the caller, as gcc and clang do. */
static int arg_value(IrArg *a)
{
    int size = ir_type_size(a->type);
    if (size >= 4 || !ir_type_is_int(a->type))
        return a->val;
    int is_signed = a->ctype && type_is_integer(a->ctype) && type_is_signed(a->ctype);
    return extend(a->val, size, 4, is_signed);
}

/* Stores scalar argument v of IR type t at stack memory m. */
static void store_stack_scalar(IrType t, int v, MOperand m)
{
    if (t == IT_F80) {
        move_typed(IT_F80, op_vreg(v), m);
        return;
    }
    if (class_of(t) == VC_XMM) {
        ins2(M_FMOV, fsize(t), op_vreg(v), m);
        return;
    }
    int size = vsize(v) < 4 ? 4 : vsize(v);
    ins2(M_MOV, size, op_vreg(v), m);
}

static void sel_call(IrInst *i)
{
    IrCall *c = i->call;
    AbiCall ac;
    abi_place_call(c, i->type, &ac);
    int *vals = arena_alloc(&fn_arena, sizeof(int) * (size_t)(c->nargs ? c->nargs : 1));
    for (int k = 0; k < c->nargs; k++) {
        IrArg *a = &c->args[k];
        vals[k] = 0;
        /* the same narrow value passed twice is widened once */
        for (int j = 0; j < k && !a->by_mem; j++) {
            IrArg *p = &c->args[j];
            if (!p->by_mem && p->val == a->val && p->type == a->type &&
                (!p->ctype) == (!a->ctype) &&
                (!a->ctype || (type_is_integer(p->ctype) == type_is_integer(a->ctype) &&
                               type_is_signed(p->ctype) == type_is_signed(a->ctype)))) {
                vals[k] = vals[j];
                break;
            }
        }
        if (!vals[k])
            vals[k] = a->by_mem ? a->val : arg_value(a);
    }

    /* The argument area, 16-byte aligned at the call (ABI 3.2.2), filled
     * first: copies of large aggregates may use %rdi, %rsi and %rcx. */
    int64_t area = (ac.stack_bytes + 15) / 16 * 16;
    if (area)
        ins2(M_SUB, 8, op_imm(area), op_preg(R_RSP));
    for (int k = 0; k < c->nargs; k++) {
        AbiLoc *l = &ac.args[k];
        if (!l->on_stack)
            continue;
        MOperand dst = op_mem(MB_PREG, R_RSP, l->stack_off, NULL);
        if (c->args[k].by_mem)
            copy_mem(op_mem(MB_VREG, vals[k], 0, NULL), dst, l->size);
        else
            store_stack_scalar(c->args[k].type, vals[k], dst);
    }

    unsigned uses = 0;
    if (ac.ret.cls == AC_MEMORY) {
        ins2(M_MOV, 8, op_vreg(c->ret_mem), op_preg(R_RDI));
        uses |= REG_BIT(R_RDI);
    }
    for (int k = 0; k < c->nargs; k++) {
        AbiLoc *l = &ac.args[k];
        for (int p = 0; p < l->nparts; p++) {
            AbiPart *part = &l->parts[p];
            if (c->args[k].by_mem) {
                load_part(op_mem(MB_VREG, vals[k], 0, NULL), part);
            } else if (part->cls == AC_SSE) {
                ins2(M_FMOV, fsize(c->args[k].type), op_vreg(vals[k]), op_preg(part->reg));
            } else {
                int size = vsize(vals[k]) < 4 ? 4 : vsize(vals[k]);
                ins2(M_MOV, size, op_vreg(vals[k]), op_preg(part->reg));
            }
            uses |= REG_BIT(part->reg);
        }
    }
    if (c->variadic) {
        /* %al: an upper bound of the vector registers used (ABI 3.5.7). */
        ins2(M_MOV, 4, op_imm(ac.nsse), op_preg(R_RAX));
        uses |= REG_BIT(R_RAX);
    }
    MInst *call;
    if (c->sym) {
        call = ins0(M_CALL, 8);
        call->sym = c->sym->name;
        call->call_local = c->sym->is_local && c->sym->is_defined;
    } else {
        call = ins1(M_CALL_IND, 8, op_vreg(c->callee));
    }
    call->uses = uses;
    call->defs = CALLER_SAVED;
    if (area)
        ins2(M_ADD, 8, op_imm(area), op_preg(R_RSP));

    AbiLoc *r = &ac.ret;
    if (c->ret_mem) {
        MOperand m = op_mem(MB_VREG, c->ret_mem, 0, NULL);
        if (r->cls == AC_X87)
            ins1(M_FSTP, 16, m);
        for (int p = 0; p < r->nparts; p++)
            store_part(&r->parts[p], m);
        return;
    }
    if (r->cls == AC_X87) {
        if (i->dst)
            ins1(M_FSTP, 16, op_vreg(i->dst));
        else
            ins0(M_FPOP, 0);
        return;
    }
    if (!i->dst || !r->nparts)
        return;
    if (r->parts[0].cls == AC_SSE)
        ins2(M_FMOV, fsize(i->type), op_preg(R_XMM0), op_vreg(i->dst));
    else
        ins2(M_MOV, ir_type_size(i->type), op_preg(R_RAX), op_vreg(i->dst));
}

static void sel_alloca(IrInst *i)
{
    ins2(M_MOV, 8, op_vreg(i->a), op_preg(R_RAX));
    ins2(M_ADD, 8, op_imm(15), op_preg(R_RAX));
    ins2(M_AND, 8, op_imm(-16), op_preg(R_RAX));
    ins2(M_SUB, 8, op_preg(R_RAX), op_preg(R_RSP));
    if (i->imm > 16) {
        if (!fits32(-i->imm))
            internal_error("alignment of %lld bytes on the stack", (long long)i->imm);
        ins2(M_AND, 8, op_imm(-i->imm), op_preg(R_RSP));
    }
    ins2(M_MOV, 8, op_preg(R_RSP), op_vreg(i->dst));
}

/* ---- control flow ---- */

static void sel_branch(IrInst *i)
{
    int size = vsize(i->a);
    ins2(M_CMP, size, op_imm(0), op_vreg(i->a));
    MInst *j = ins0(M_JCC, 0);
    j->cc = CC_NE;
    j->target = S.bmap[i->target->id];
    jump(S.bmap[i->target2->id]);
}

static void sel_switch(IrInst *i)
{
    IrSwitch *sw = i->sw;
    int size = vsize(i->a);
    /* The index is read as all of %rax below: a 32-bit value is moved
     * zero-extended, an explicit extension that no pass may drop as a move
     * of a register to itself. */
    if (size == 4)
        ins_ext(M_MOVZX, 4, 8, op_vreg(i->a), op_preg(R_RAX));
    else
        ins2(M_MOV, size, op_vreg(i->a), op_preg(R_RAX));
    if (size == 4) {
        int32_t lo = (int32_t)(uint32_t)(uint64_t)sw->lo;
        if (lo)
            ins2(M_SUB, 4, op_imm(lo), op_preg(R_RAX));
    } else if (fits32(sw->lo)) {
        if (sw->lo)
            ins2(M_SUB, 8, op_imm(sw->lo), op_preg(R_RAX));
    } else {
        ins2(M_MOV, 8, op_imm(sw->lo), op_preg(R_RCX));
        ins2(M_SUB, 8, op_preg(R_RCX), op_preg(R_RAX));
    }
    if (sw->n > INT32_MAX)
        internal_error("jump table of %lld entries", (long long)sw->n);
    /* A 32-bit subtraction leaves the index zero-extended in %rax. */
    ins2(M_CMP, size, op_imm(sw->n), op_preg(R_RAX));
    branch_if(CC_AE, S.bmap[sw->dflt->id]);

    MJumpTable *t = arena_alloc(&fn_arena, sizeof *t);
    char *label = format(".LJT%d_%d", S.mf->index, (int)S.mf->tables.len);
    t->label = intern_cstr(label);
    free(label);
    t->n = sw->n;
    t->targets = arena_alloc(&fn_arena, sizeof(MBlock *) * (size_t)sw->n);
    for (int64_t k = 0; k < sw->n; k++)
        t->targets[k] = S.bmap[sw->targets[k]->id];
    vec_push(&S.mf->tables, t);

    ins2(M_LEA, 8, op_mem(MB_LABEL, 0, 0, t->label), op_preg(R_RCX));
    MOperand entry = op_mem(MB_PREG, R_RCX, 0, NULL);
    entry.index = R_RAX;
    entry.scale = 4;
    ins_ext(M_MOVSX, 4, 8, entry, op_preg(R_RAX));
    ins2(M_ADD, 8, op_preg(R_RCX), op_preg(R_RAX));
    MInst *jmp = ins1(M_JMP_IND, 8, op_preg(R_RAX));
    jmp->table = t;
}

static void sel_return(IrInst *i)
{
    unsigned uses = 0;
    AbiLoc *r = &S.params.ret;
    if (!i->a) {
        /* Falling off the end: the value is unspecified, but a long double
         * result must still be on the x87 stack that the caller pops. */
        if (r->cls == AC_X87)
            ins0(M_FLDZ, 0);
        if (r->cls == AC_MEMORY) {
            ins2(M_MOV, 8, op_vreg(S.ret_ptr), op_preg(R_RAX));
            uses |= REG_BIT(R_RAX);
        }
    } else if (S.f->ret_mem) {
        MOperand src = op_mem(MB_VREG, i->a, 0, NULL);
        if (r->cls == AC_MEMORY) {
            copy_mem(src, op_mem(MB_VREG, S.ret_ptr, 0, NULL), r->size);
            ins2(M_MOV, 8, op_vreg(S.ret_ptr), op_preg(R_RAX));
            uses |= REG_BIT(R_RAX);
        } else if (r->cls == AC_X87) {
            ins1(M_FLD, 16, src);
        } else {
            for (int p = 0; p < r->nparts; p++) {
                load_part(src, &r->parts[p]);
                uses |= REG_BIT(r->parts[p].reg);
            }
        }
    } else {
        IrType t = S.f->ret_type;
        if (t == IT_F80) {
            ins1(M_FLD, 16, op_vreg(i->a));
        } else if (class_of(t) == VC_XMM) {
            ins2(M_FMOV, fsize(t), op_vreg(i->a), op_preg(R_XMM0));
            uses |= REG_BIT(R_XMM0);
        } else {
            int size = ir_type_size(t);
            int v = i->a;
            if (size < 4) {
                Type *ct = S.f->ret_ctype;
                v = extend(v, size, 4, type_is_integer(ct) && type_is_signed(ct));
                size = 4;
            }
            ins2(M_MOV, size, op_vreg(v), op_preg(R_RAX));
            uses |= REG_BIT(R_RAX);
        }
    }
    MInst *ret = ins0(M_RET, 8);
    ret->uses = uses;
}

/* ---- variadic functions (ABI 3.5.7) ---- */

/* va_list: struct { unsigned gp_offset, fp_offset; void *overflow_arg_area,
 * *reg_save_area; }. The save area holds %rdi .. %r9 at 0 .. 47 and
 * %xmm0 .. %xmm7 at 48, 64, .. 160. */
enum { VA_GP = 0, VA_FP = 4, VA_OVERFLOW = 8, VA_SAVE = 16, SAVE_GP_END = 48, SAVE_END = 176 };

static void sel_va_start(IrInst *i)
{
    if (S.save_area < 0)
        internal_error("function '%s': va_start in a function without '...'", S.f->sym->name);
    MOperand ap = op_mem(MB_VREG, i->a, 0, NULL);
    ins2(M_MOV, 4, op_imm(8 * S.params.nint), mem_at(ap, VA_GP));
    ins2(M_MOV, 4, op_imm(SAVE_GP_END + 16 * S.params.nsse), mem_at(ap, VA_FP));
    int t = new_vreg(8);
    ins2(M_LEA, 8, op_mem(MB_PREG, R_RBP, 16 + S.params.stack_bytes, NULL), op_vreg(t));
    ins2(M_MOV, 8, op_vreg(t), mem_at(ap, VA_OVERFLOW));
    int u = new_vreg(8);
    ins2(M_LEA, 8, op_mem(MB_FRAME, S.save_area, 0, NULL), op_vreg(u));
    ins2(M_MOV, 8, op_vreg(u), mem_at(ap, VA_SAVE));
}

/* Copies eightbyte k (n bytes) of a va_arg aggregate from src to dst. */
static void va_copy_part(AbiClass cls, MOperand src, MOperand dst, int n)
{
    if (cls == AC_SSE) {
        int x = new_xvreg(8);
        int s = n <= 4 ? 4 : 8;
        ins2(M_FMOV, s, src, op_vreg(x));
        ins2(M_FMOV, s, op_vreg(x), dst);
        return;
    }
    store_bytes(load_bytes(src, n), dst, n);
}

static void sel_va_arg(IrInst *i)
{
    Type *t = i->ctype;
    AbiClass eb[2];
    int neb;
    AbiClass kind = abi_classify(t, eb, &neb);
    if (kind == AC_NONE)
        return;
    int64_t size = type_is_record(t) ? type_size(t) : ir_type_size(i->type);
    int align = type_align(t);
    MOperand ap = op_mem(MB_VREG, i->a, 0, NULL);
    MBlock *done = NULL;
    if (kind == AC_REGS) {
        int ni = 0, ns = 0;
        for (int k = 0; k < neb; k++) {
            ni += eb[k] == AC_INTEGER;
            ns += eb[k] == AC_SSE;
        }
        MBlock *regs = new_block_after(S.cur);
        MBlock *mem = new_block_after(regs);
        done = new_block_after(mem);
        if (ni) {
            int g = new_vreg(4);
            ins2(M_MOV, 4, mem_at(ap, VA_GP), op_vreg(g));
            ins2(M_CMP, 4, op_imm(SAVE_GP_END - 8 * ni), op_vreg(g));
            branch_if(CC_A, mem);
        }
        if (ns) {
            int fo = new_vreg(4);
            ins2(M_MOV, 4, mem_at(ap, VA_FP), op_vreg(fo));
            ins2(M_CMP, 4, op_imm(SAVE_END - 16 * ns), op_vreg(fo));
            branch_if(CC_A, mem);
        }
        jump(regs);

        S.cur = regs;
        int area = new_vreg(8);
        ins2(M_MOV, 8, mem_at(ap, VA_SAVE), op_vreg(area));
        int gaddr = 0, faddr = 0;
        if (ni) {
            int off = new_vreg(8);
            ins_ext(M_MOVZX, 4, 8, mem_at(ap, VA_GP), op_vreg(off));
            gaddr = new_vreg(8);
            ins2(M_MOV, 8, op_vreg(area), op_vreg(gaddr));
            ins2(M_ADD, 8, op_vreg(off), op_vreg(gaddr));
        }
        if (ns) {
            int off = new_vreg(8);
            ins_ext(M_MOVZX, 4, 8, mem_at(ap, VA_FP), op_vreg(off));
            faddr = new_vreg(8);
            ins2(M_MOV, 8, op_vreg(area), op_vreg(faddr));
            ins2(M_ADD, 8, op_vreg(off), op_vreg(faddr));
        }
        int gi = 0, si = 0;
        for (int k = 0; k < neb; k++) {
            if (eb[k] == AC_NONE)
                continue;
            MOperand src = eb[k] == AC_INTEGER ? op_mem(MB_VREG, gaddr, 8 * gi++, NULL)
                                               : op_mem(MB_VREG, faddr, 16 * si++, NULL);
            if (i->b) {
                int n = (int)(size - 8 * k < 8 ? size - 8 * k : 8);
                va_copy_part(eb[k], src, op_mem(MB_VREG, i->b, 8 * k, NULL), n);
            } else {
                move_typed(i->type, src, op_vreg(i->dst));
            }
        }
        if (ni)
            ins2(M_ADD, 4, op_imm(8 * ni), mem_at(ap, VA_GP));
        if (ns)
            ins2(M_ADD, 4, op_imm(16 * ns), mem_at(ap, VA_FP));
        jump(done);
        S.cur = mem;
    }

    /* The overflow area: each argument at the next eightbyte, or at the
     * next 16 bytes if its type is aligned to more than 8. */
    int p = new_vreg(8);
    ins2(M_MOV, 8, mem_at(ap, VA_OVERFLOW), op_vreg(p));
    if (align > 8) {
        ins2(M_ADD, 8, op_imm(15), op_vreg(p));
        ins2(M_AND, 8, op_imm(-16), op_vreg(p));
    }
    MOperand src = op_mem(MB_VREG, p, 0, NULL);
    if (i->b)
        copy_mem(src, op_mem(MB_VREG, i->b, 0, NULL), size);
    else
        move_typed(i->type, src, op_vreg(i->dst));
    ins2(M_ADD, 8, op_imm((size + 7) / 8 * 8), op_vreg(p));
    ins2(M_MOV, 8, op_vreg(p), mem_at(ap, VA_OVERFLOW));
    if (done) {
        jump(done);
        S.cur = done;
    }
}

static void sel_va(IrInst *i)
{
    switch (i->op) {
    case IR_VA_START:
        sel_va_start(i);
        break;
    case IR_VA_ARG:
        sel_va_arg(i);
        break;
    default:
        copy_mem(op_mem(MB_VREG, i->b, 0, NULL), op_mem(MB_VREG, i->a, 0, NULL), 24);
        break;
    }
}

/* ---- dispatch ---- */

static void sel_inst(IrInst *i)
{
    switch (i->op) {
    case IR_CONST:
        ins2(M_MOV, ir_type_size(i->type), op_imm(i->imm), op_vreg(i->dst));
        break;
    case IR_FCONST:
        sel_fconst(i);
        break;
    case IR_SLOT_ADDR:
        sel_slot_addr(i);
        break;
    case IR_GLOBAL_ADDR:
        sel_global_addr(i);
        break;
    case IR_COPY:
        move_typed(i->type, op_vreg(i->a), op_vreg(i->dst));
        break;
    case IR_ADD: sel_alu(M_ADD, i); break;
    case IR_SUB: sel_alu(M_SUB, i); break;
    case IR_AND: sel_alu(M_AND, i); break;
    case IR_OR: sel_alu(M_OR, i); break;
    case IR_XOR: sel_alu(M_XOR, i); break;
    case IR_MUL: sel_mul(i); break;
    case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM: sel_div(i); break;
    case IR_SHL: sel_shift(M_SHL, i); break;
    case IR_SAR: sel_shift(M_SAR, i); break;
    case IR_SHR: sel_shift(M_SHR, i); break;
    case IR_NEG: sel_unary(M_NEG, i); break;
    case IR_NOT: sel_unary(M_NOT, i); break;
    case IR_PADD:
        if (S.const_def && i->b < S.f->nvregs && S.const_def[i->b] &&
            fits32(S.const_def[i->b]->imm)) {
            /* a constant offset: one lea, which mir_fold_operands folds
             * into the memory operands that use the address */
            ins2(M_LEA, 8, op_mem(MB_VREG, i->a, S.const_def[i->b]->imm, NULL),
                 op_vreg(i->dst));
            break;
        }
        ins2(M_MOV, 8, op_vreg(i->a), op_vreg(i->dst));
        ins2(M_ADD, 8, op_vreg(i->b), op_vreg(i->dst));
        break;
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV:
        sel_farith(i);
        break;
    case IR_FNEG: case IR_FABS:
        sel_fsign(i);
        break;
    case IR_EQ: case IR_NE: case IR_SLT: case IR_SLE: case IR_SGT: case IR_SGE:
    case IR_ULT: case IR_ULE: case IR_UGT: case IR_UGE:
        sel_compare(i);
        break;
    case IR_FEQ: case IR_FNE: case IR_FLT: case IR_FLE: case IR_FGT: case IR_FGE:
        sel_fcompare(i);
        break;
    case IR_SEXT: case IR_ZEXT: case IR_TRUNC: case IR_PTOI: case IR_ITOP:
    case IR_SITOF: case IR_UITOF: case IR_FTOSI: case IR_FTOUI: case IR_FEXT: case IR_FTRUNC:
        sel_conversion(i);
        break;
    case IR_LOAD:
        move_typed(i->type, op_mem(MB_VREG, i->a, 0, NULL), op_vreg(i->dst));
        if (i->vol && S.cur->last)
            S.cur->last->vol = 1;
        break;
    case IR_STORE:
        move_typed(i->type, op_vreg(i->b), op_mem(MB_VREG, i->a, 0, NULL));
        if (i->vol && S.cur->last)
            S.cur->last->vol = 1;
        break;
    case IR_MEMCPY:
        sel_memcpy(i);
        break;
    case IR_MEMSET:
        sel_memset(i);
        break;
    case IR_CALL:
        sel_call(i);
        break;
    case IR_VA_START: case IR_VA_ARG: case IR_VA_COPY:
        sel_va(i);
        break;
    case IR_ALLOCA:
        sel_alloca(i);
        break;
    case IR_SP_SAVE:
        ins2(M_MOV, 8, op_preg(R_RSP), op_vreg(i->dst));
        break;
    case IR_SP_RESTORE:
        ins2(M_MOV, 8, op_vreg(i->a), op_preg(R_RSP));
        break;
    case IR_JMP:
        jump(S.bmap[i->target->id]);
        break;
    case IR_BR:
        sel_branch(i);
        break;
    case IR_SWITCH:
        sel_switch(i);
        break;
    case IR_RET:
        sel_return(i);
        break;
    case IR_UNREACHABLE:
        ins0(M_UD2, 0);
        break;
    default:
        internal_error("function '%s': cannot select IR operation '%s'", S.f->sym->name,
                       ir_op_name(i->op));
    }
}

/* ---- entry ---- */

/* A scalar parameter from register or stack memory `src` into its vreg. */
static void param_scalar(IrParam *p, MOperand src)
{
    move_typed(p->type, src, op_vreg(p->vreg));
}

/* Incoming parameters, the register save area and the over-aligned area,
 * at the start of the entry block. Registers are read before anything can
 * change them: the save area first, then the register parameters; stack
 * parameters, whose copies may use rep movsb, come last. */
static void sel_entry(void)
{
    IrFunc *f = S.f;
    AbiCall *ac = &S.params;
    abi_place_params(f, ac);

    if (f->variadic) {
        S.save_area = frame_obj(SAVE_END, 16);
        for (int k = 0; k < 6; k++)
            ins2(M_MOV, 8, op_preg(abi_int_arg_regs[k]),
                 op_mem(MB_FRAME, S.save_area, 8 * k, NULL));
        for (int k = 0; k < 8; k++)
            ins2(M_FMOV, 8, op_preg(R_XMM0 + k),
                 op_mem(MB_FRAME, S.save_area, SAVE_GP_END + 16 * k, NULL));
    }
    if (ac->ret.cls == AC_MEMORY) {
        S.ret_ptr = new_vreg(8);
        ins2(M_MOV, 8, op_preg(R_RDI), op_vreg(S.ret_ptr));
    }
    for (int k = 0; k < f->nparams; k++) {
        IrParam *p = &f->params[k];
        AbiLoc *l = &ac->args[k];
        for (int q = 0; q < l->nparts; q++) {
            if (p->by_mem)
                store_part(&l->parts[q], slot_mem(p->slot, 0));
            else
                param_scalar(p, op_preg(l->parts[q].reg));
        }
    }

    int64_t area = 0;
    int max_align = 0;
    for (IrSlot *s = f->slots; s; s = s->next) {
        if (s->align <= 16)
            continue;
        area = (area + s->align - 1) / s->align * s->align;
        S.aligned_off[s->id] = area;
        area += s->size;
        if (s->align > max_align)
            max_align = s->align;
    }
    if (max_align) {
        int obj = frame_obj(area + max_align, 16);
        S.aligned_base = new_vreg(8);
        ins2(M_LEA, 8, op_mem(MB_FRAME, obj, 0, NULL), op_vreg(S.aligned_base));
        ins2(M_ADD, 8, op_imm(max_align - 1), op_vreg(S.aligned_base));
        ins2(M_AND, 8, op_imm(-(int64_t)max_align), op_vreg(S.aligned_base));
    }

    for (int k = 0; k < f->nparams; k++) {
        IrParam *p = &f->params[k];
        AbiLoc *l = &ac->args[k];
        if (!l->on_stack)
            continue;
        MOperand src = op_mem(MB_PREG, R_RBP, 16 + l->stack_off, NULL);
        if (p->by_mem)
            copy_mem(src, slot_mem(p->slot, 0), l->size);
        else
            param_scalar(p, src);
    }
}

MFunc *x86_select(IrFunc *f, int index, int optimize)
{
    memset(&S, 0, sizeof S);
    S.optimize = optimize;
    S.save_area = S.scratch = S.cw = -1;
    MFunc *mf = arena_alloc(&fn_arena, sizeof *mf);
    S.f = f;
    S.mf = mf;
    mf->ir = f;
    mf->name = f->sym->name;
    mf->index = index;

    mf->vreg_cap = f->nvregs * 2 + 16;
    mf->vreg_size = arena_alloc(&fn_arena, sizeof(int) * (size_t)mf->vreg_cap);
    mf->vreg_cls = arena_alloc(&fn_arena, (size_t)mf->vreg_cap);
    mf->nvregs = f->nvregs;
    for (int v = 1; v < f->nvregs; v++) {
        mf->vreg_size[v] = ir_type_size(f->vreg_types[v]);
        mf->vreg_cls[v] = (unsigned char)class_of(f->vreg_types[v]);
    }

    S.aligned_off = arena_alloc(&fn_arena, sizeof(int64_t) * (size_t)(f->nslots + 1));
    for (IrSlot *s = f->slots; s; s = s->next) {
        S.aligned_off[s->id] = -1;
        if (s->align > 16)
            frame_obj(0, 1);
        else
            frame_obj(s->size, s->align);
    }

    S.bmap = arena_alloc(&fn_arena, sizeof(MBlock *) * (size_t)(f->nblocks + 1));
    for (IrBlock *b = f->blocks; b; b = b->next) {
        MBlock *mb = arena_alloc(&fn_arena, sizeof *mb);
        mb->id = b->id;
        S.bmap[b->id] = mb;
        if (mf->blocks_tail)
            mf->blocks_tail->next = mb;
        else
            mf->blocks = mb;
        mf->blocks_tail = mb;
    }
    mf->nblocks = f->nblocks;
    if (optimize) {
        S.const_def = arena_alloc(&fn_arena, sizeof(IrInst *) * (size_t)(f->nvregs + 1));
        unsigned char *ndefs = arena_alloc(&fn_arena, (size_t)(f->nvregs + 1));
        for (IrBlock *b = f->blocks; b; b = b->next)
            for (IrInst *i = b->first; i; i = i->next)
                if (i->dst > 0 && i->dst < f->nvregs) {
                    if (ndefs[i->dst] < 2)
                        ndefs[i->dst]++;
                    S.const_def[i->dst] = i->op == IR_CONST ? i : NULL;
                }
        for (int v = 1; v < f->nvregs; v++)
            if (ndefs[v] != 1)
                S.const_def[v] = NULL;
    }
    for (IrBlock *b = f->blocks; b; b = b->next) {
        S.cur = S.bmap[b->id];
        if (b == f->entry)
            sel_entry();
        for (IrInst *i = b->first; i; i = i->next)
            sel_inst(i);
    }
    return mf;
}

/* ---- -O0: every virtual register in a stack slot ---- */

static int operand_size(MInst *i, int pos)
{
    switch (i->op) {
    case M_MOVSX: case M_MOVZX: case M_CVTSI2F: case M_CVTTF2SI: case M_CVTF2F:
        return pos == 0 ? i->ssize : i->size;
    case M_LEA: case M_PUSH: case M_CALL_IND: case M_JMP_IND:
        return 8;
    case M_SETCC:
        return 1;
    case M_SHL: case M_SAR: case M_SHR:
        return pos == 0 ? 1 : i->size;
    default:
        return i->size;
    }
}

void mir_operand_roles(MInst *i, int pos, int *use, int *def)
{
    *use = 1;
    *def = 0;
    switch (i->op) {
    case M_MOV: case M_MOVSX: case M_MOVZX: case M_LEA:
    case M_FMOV: case M_CVTSI2F: case M_CVTTF2SI: case M_CVTF2F:
        if (pos == 1) {
            *use = 0;
            *def = 1;
        }
        break;
    case M_ADD: case M_SUB: case M_IMUL: case M_AND: case M_OR: case M_XOR:
    case M_SHL: case M_SAR: case M_SHR:
    case M_ADDSF: case M_SUBSF: case M_MULSF: case M_DIVSF: case M_XORPF: case M_ANDPF:
        *def = pos == 1;
        break;
    case M_NEG: case M_NOT:
        *def = 1;
        break;
    case M_SETCC: case M_FSTP: case M_FISTP: case M_FNSTCW:
        *use = 0;
        *def = 1;
        break;
    default:
        break;
    }
}

/* Whether operand `pos` may be a memory operand (the other one is not). */
int mir_memory_allowed(MInst *i, int pos)
{
    switch (i->op) {
    case M_MOV:
        if (pos == 1 && i->ops[0].kind == MO_IMM && !fits32(i->ops[0].imm))
            return 0;
        return 1;
    case M_MOVSX: case M_MOVZX: case M_IMUL:
    case M_ADDSF: case M_SUBSF: case M_MULSF: case M_DIVSF: case M_UCOMI:
    case M_CVTSI2F: case M_CVTTF2SI: case M_CVTF2F:
        return pos == 0;
    case M_LEA: case M_XORPF: case M_ANDPF:
        return 0;
    case M_SHL: case M_SAR: case M_SHR:
        return pos == 1;
    default:
        return 1;
    }
}

static MInst *spill_move(MOp op, int size, MOperand src, MOperand dst)
{
    MInst *m = mir_new_inst(op, size);
    m->ops[0] = src;
    m->ops[1] = dst;
    return m;
}

/* Rewrites the virtual registers of `i` into their spill slots: as a
 * memory operand where the instruction allows one, otherwise through
 * %r11/%r10 (general) or %xmm15/%xmm14 (vector), which selection never
 * names. An x87 virtual register is always its memory home. */
static void spill_inst(MBlock *b, MInst *i)
{
    static const MReg gscratch[2] = {R_R11, R_R10};
    static const MReg xscratch[2] = {R_XMM15, R_XMM14};
    int ng = 0, nx = 0;
    for (int pos = 0; pos < 2; pos++) {
        MOperand *o = &i->ops[pos];
        if (o->kind != MO_MEM || o->base_kind != MB_VREG)
            continue;
        MReg r = gscratch[ng++];
        mir_insert_before(b, i, spill_move(M_MOV, 8, op_mem(MB_SPILL, o->base, 0, NULL), op_preg(r)));
        o->base_kind = MB_PREG;
        o->base = r;
    }
    int has_mem = i->ops[0].kind == MO_MEM || i->ops[1].kind == MO_MEM;
    MInst *after = i;
    for (int pos = 0; pos < 2; pos++) {
        MOperand *o = &i->ops[pos];
        if (o->kind != MO_VREG)
            continue;
        int v = o->reg;
        int cls = S.mf->vreg_cls[v];
        if (cls == VC_X87) {
            *o = op_mem(MB_SPILL, v, 0, NULL);
            continue;
        }
        if (!has_mem && mir_memory_allowed(i, pos)) {
            *o = op_mem(MB_SPILL, v, 0, NULL);
            has_mem = 1;
            continue;
        }
        int is_x = cls == VC_XMM;
        if ((is_x ? nx : ng) == 2)
            internal_error("function '%s': instruction needs more than two scratch registers",
                           S.mf->name);
        MReg r = is_x ? xscratch[nx++] : gscratch[ng++];
        MOp mv = is_x ? M_FMOV : M_MOV;
        int size = operand_size(i, pos);
        int use, def;
        mir_operand_roles(i, pos, &use, &def);
        if (use)
            mir_insert_before(b, i, spill_move(mv, size, op_mem(MB_SPILL, v, 0, NULL), op_preg(r)));
        if (def) {
            MInst *st = spill_move(mv, size, op_preg(r), op_mem(MB_SPILL, v, 0, NULL));
            mir_insert_after(b, after, st);
            after = st;
        }
        *o = op_preg(r);
    }
}

void x86_spill_all(MFunc *mf)
{
    S.mf = mf;
    for (MBlock *b = mf->blocks; b; b = b->next) {
        MInst *next;
        for (MInst *i = b->first; i; i = next) {
            next = i->next;
            spill_inst(b, i);
        }
    }
}

/* ---- frame ---- */

/* Spill slots, shared by virtual registers whose lives do not overlap, so
 * that a function with many temporaries (an interpreter loop such as Lua's
 * luaV_execute) keeps a frame small enough for deep C recursion.
 *
 * A virtual register referenced in one block only, whose first reference
 * there writes it without reading it, is dead outside that block: it lives
 * from that reference to its last one, takes a free slot of its size at the
 * first and frees it after the last. Any other one (referenced in several
 * blocks, or read before it is written, as around a loop back to its own
 * block) gets a slot of its own. Two registers of one instruction never
 * share a slot, since frees happen after the instruction. Slots are
 * numbered in order of first reference, so the layout depends only on the
 * MIR. */
typedef struct SpillSlots {
    int *slot_of;   /* per virtual register: its slot, or -1 if never referenced */
    int *slot_size; /* per slot: 8 or 16 bytes */
    int nslots;
} SpillSlots;

/* The virtual register whose spill slot operand `o` is, or 0. */
static int spill_vreg(const MOperand *o)
{
    return o->kind == MO_MEM && o->base_kind == MB_SPILL ? o->base : 0;
}

/* A function that calls setjmp or a relative (ir_returns_twice) keeps a
 * slot per virtual register: a temporary live across the call (as in
 * `a[i] = setjmp(env)`, which C11 leaves undefined but programs write)
 * must still hold its value when the call returns the second time, after
 * later code of the block ran. */
static int calls_returns_twice(MFunc *mf)
{
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            if (i->op == M_CALL && i->sym && ir_returns_twice(i->sym))
                return 1;
    return 0;
}

static SpillSlots assign_spill_slots(MFunc *mf)
{
    size_t n = (size_t)mf->nvregs + 1;
    MBlock **home = arena_alloc(&fn_arena, sizeof(MBlock *) * n);
    MInst **last = arena_alloc(&fn_arena, sizeof(MInst *) * n);
    unsigned char *local = arena_alloc(&fn_arena, n);
    int share = !calls_returns_twice(mf);
    for (MBlock *b = mf->blocks; b; b = b->next) {
        for (MInst *i = b->first; i; i = i->next) {
            for (int pos = 0; pos < 2; pos++) {
                int v = spill_vreg(&i->ops[pos]);
                if (!v)
                    continue;
                if (!home[v]) {
                    int use, def;
                    mir_operand_roles(i, pos, &use, &def);
                    home[v] = b;
                    local[v] = share && def && !use;
                } else if (home[v] != b) {
                    local[v] = 0;
                }
                last[v] = i;
            }
        }
    }

    SpillSlots sp;
    sp.slot_of = arena_alloc(&fn_arena, sizeof(int) * n);
    sp.slot_size = arena_alloc(&fn_arena, sizeof(int) * n);
    sp.nslots = 0;
    for (size_t v = 0; v < n; v++)
        sp.slot_of[v] = -1;
    /* Free slots of 8 and of 16 bytes, used last in first out. */
    int *free_slots[2] = {arena_alloc(&fn_arena, sizeof(int) * n),
                          arena_alloc(&fn_arena, sizeof(int) * n)};
    int nfree[2] = {0, 0};
    for (MBlock *b = mf->blocks; b; b = b->next) {
        for (MInst *i = b->first; i; i = i->next) {
            for (int pos = 0; pos < 2; pos++) {
                int v = spill_vreg(&i->ops[pos]);
                if (!v || sp.slot_of[v] >= 0)
                    continue;
                int big = mf->vreg_size[v] > 8;
                if (local[v] && nfree[big] > 0) {
                    sp.slot_of[v] = free_slots[big][--nfree[big]];
                } else {
                    sp.slot_size[sp.nslots] = big ? 16 : 8;
                    sp.slot_of[v] = sp.nslots++;
                }
            }
            for (int pos = 0; pos < 2; pos++) {
                int v = spill_vreg(&i->ops[pos]);
                if (v && local[v] && last[v] == i) {
                    int big = mf->vreg_size[v] > 8;
                    free_slots[big][nfree[big]++] = sp.slot_of[v];
                    last[v] = NULL; /* freed once, even if both operands name it */
                }
            }
        }
    }
    return sp;
}

void x86_layout_frame(MFunc *mf)
{
    int64_t off = 0;
    for (int k = 0; k < mf->nframe; k++) {
        MFrameObj *o = &mf->frame[k];
        if (o->size <= 0) {
            o->offset = 0;
            continue;
        }
        int align = o->align < 1 ? 1 : o->align;
        if (align > 16)
            internal_error("frame object aligned to %d bytes", align);
        off = (off + o->size + align - 1) / align * align;
        o->offset = -off;
    }
    /* 8 bytes per spill slot; 16, aligned to 16, for an x87 home. */
    SpillSlots sp = assign_spill_slots(mf);
    int64_t *slot_off = arena_alloc(&fn_arena, sizeof(int64_t) * (size_t)(sp.nslots + 1));
    for (int s = 0; s < sp.nslots; s++) {
        int64_t size = sp.slot_size[s];
        off = (off + size + size - 1) / size * size;
        slot_off[s] = -off;
    }
    mf->spill_off = arena_alloc(&fn_arena, sizeof(int64_t) * (size_t)(mf->nvregs + 1));
    for (int v = 1; v < mf->nvregs; v++)
        if (sp.slot_of[v] >= 0)
            mf->spill_off[v] = slot_off[sp.slot_of[v]];
    /* The callee-saved registers the body uses are pushed right below the
     * frame, in register order, and popped at each return; the frame is
     * sized so that %rsp is 16-byte aligned after the pushes. */
    int64_t pushed = 0;
    for (int r = 0; r < R_NUM; r++)
        if (mf->saved_regs & REG_BIT(r))
            pushed += 8;
    mf->frame_size = (off + pushed + 15) / 16 * 16 - pushed;
    int64_t at = mf->frame_size;
    for (int r = 0; r < R_NUM; r++) {
        if (!(mf->saved_regs & REG_BIT(r)))
            continue;
        at += 8;
        mf->saved_off[r] = -at;
    }
    mf->dynamic_sp = 0;
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            if (i->ops[1].kind == MO_PREG && i->ops[1].reg == R_RSP &&
                !((i->op == M_ADD || i->op == M_SUB) && i->ops[0].kind == MO_IMM))
                mf->dynamic_sp = 1;
    if (mf->frame_size > INT32_MAX)
        internal_error("function '%s': stack frame of %lld bytes is too large", mf->name,
                       (long long)mf->frame_size);
}
