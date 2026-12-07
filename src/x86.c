/* Instruction selection from the IR to x86-64 MIR, the -O0 placement of
 * virtual registers in stack slots and the frame layout (vault/CONTRACT.md,
 * sections 2.7 and 4.2).
 *
 * Selection is one IR instruction at a time and keeps every IR virtual
 * register as an MIR virtual register of the same number and size, so a
 * register allocator can take its place (K3). Operations narrower than 32
 * bits that x86 lacks (8-bit multiplication, 8- and 16-bit division) work
 * on values extended to 32 bits. Fixed registers are written as physical
 * operands or implicit uses and defs.
 *
 * The frame is addressed from %rbp: frame objects (IR slots), then the
 * spill slots, then the saved callee-saved registers, rounded to 16 bytes,
 * so %rsp stays aligned at every call. Slots aligned beyond 16 bytes live
 * in an area whose aligned start is computed once at entry.
 *
 * Not implemented yet, with an internal error that names them: floating
 * point (SSE and x87), structures and unions by value (abi.c), variadic
 * definitions (va_start, va_arg, va_copy) and thread-local storage. Their
 * entry points are sel_float, abi_classify_record, sel_va and sel_tls. */
#include "mir.h"

#include <string.h>

typedef struct Sel {
    IrFunc *f;
    MFunc *mf;
    MBlock *cur;
    MBlock **bmap;        /* IR block id -> MBlock */
    int aligned_base;     /* vreg with the start of the over-aligned area */
    int64_t *aligned_off; /* per IR slot: offset in that area, or -1 */
} Sel;

static Sel S;

static _Noreturn void todo(const char *what)
{
    internal_error("function '%s': %s is not implemented yet", S.f->sym->name, what);
}

/* ---- operands ---- */

static MOperand op_vreg(int v)
{
    MOperand o = {0};
    o.kind = MO_VREG;
    o.reg = v;
    o.index = -1;
    return o;
}

static MOperand op_preg(MReg r)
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

static void insert_before(MBlock *b, MInst *at, MInst *i)
{
    i->next = at;
    i->prev = at->prev;
    if (at->prev)
        at->prev->next = i;
    else
        b->first = i;
    at->prev = i;
}

static void insert_after(MBlock *b, MInst *at, MInst *i)
{
    i->prev = at;
    i->next = at->next;
    if (at->next)
        at->next->prev = i;
    else
        b->last = i;
    at->next = i;
}

static MInst *new_inst(MOp op, int size)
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
    MInst *i = new_inst(op, size);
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

/* ---- virtual registers ---- */

static int new_vreg(int size)
{
    MFunc *mf = S.mf;
    if (mf->nvregs == mf->vreg_cap) {
        int cap = mf->vreg_cap * 2;
        int *n = arena_alloc(&fn_arena, sizeof(int) * (size_t)cap);
        memcpy(n, mf->vreg_size, sizeof(int) * (size_t)mf->nvregs);
        mf->vreg_size = n;
        mf->vreg_cap = cap;
    }
    mf->vreg_size[mf->nvregs] = size;
    return mf->nvregs++;
}

static int vsize(int v)
{
    return S.mf->vreg_size[v];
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

/* ---- unsupported parts (next mini sprint) ---- */

static _Noreturn void sel_float(void)
{
    todo("floating point (SSE and x87)");
}

static _Noreturn void sel_va(void)
{
    todo("a variadic function definition (va_start, va_arg, va_copy)");
}

static _Noreturn void sel_tls(void)
{
    todo("thread-local storage");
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

/* ---- selection ---- */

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

/* Local symbols are reached directly; any other through the GOT, so that
 * the same code links into executables, PIEs and shared objects. */
static void sel_global_addr(IrInst *i)
{
    IrGlobal *g = i->sym;
    if (g->is_tls)
        sel_tls();
    if (g->is_local && fits32(i->imm)) {
        ins2(M_LEA, 8, op_mem(MB_SYM, 0, i->imm, g->name), op_vreg(i->dst));
        return;
    }
    if (g->is_local) {
        int t = new_vreg(8);
        ins2(M_LEA, 8, op_mem(MB_SYM, 0, 0, g->name), op_vreg(t));
        int k = new_vreg(8);
        ins2(M_MOV, 8, op_imm(i->imm), op_vreg(k));
        ins2(M_MOV, 8, op_vreg(t), op_vreg(i->dst));
        ins2(M_ADD, 8, op_vreg(k), op_vreg(i->dst));
        return;
    }
    if (!i->imm) {
        ins2(M_MOV, 8, op_mem(MB_GOT, 0, 0, g->name), op_vreg(i->dst));
        return;
    }
    int t = new_vreg(8);
    ins2(M_MOV, 8, op_mem(MB_GOT, 0, 0, g->name), op_vreg(t));
    ins2(M_MOV, 8, op_vreg(t), op_vreg(i->dst));
    if (fits32(i->imm)) {
        ins2(M_ADD, 8, op_imm(i->imm), op_vreg(i->dst));
    } else {
        int k = new_vreg(8);
        ins2(M_MOV, 8, op_imm(i->imm), op_vreg(k));
        ins2(M_ADD, 8, op_vreg(k), op_vreg(i->dst));
    }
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
        sel_float();
    }
}

static void sel_memcpy(IrInst *i)
{
    if (i->imm == 0)
        return;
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

/* The integer argument classes of C11 6.5.2.2 after conversion: values
 * narrower than int are widened by the caller, as gcc and clang do. */
static int arg_value(IrArg *a)
{
    int size = ir_type_size(a->type);
    if (size >= 4)
        return a->val;
    int is_signed = a->ctype && type_is_integer(a->ctype) && type_is_signed(a->ctype);
    return extend(a->val, size, 4, is_signed);
}

static void sel_call(IrInst *i)
{
    IrCall *c = i->call;
    if (c->ret_mem)
        abi_classify(c->ret_ctype);
    AbiCall ac;
    abi_place_call(c, i->type, &ac);
    if (ac.ret.cls != AC_NONE && ac.ret.cls != AC_INTEGER)
        sel_float();
    int *vals = arena_alloc(&fn_arena, sizeof(int) * (size_t)(c->nargs ? c->nargs : 1));
    for (int k = 0; k < c->nargs; k++) {
        if (ac.args[k].cls != AC_INTEGER)
            sel_float();
        vals[k] = arg_value(&c->args[k]);
    }

    /* Stack arguments, pushed last to first over a pad that keeps %rsp
     * aligned to 16 at the call (ABI 3.2.2). */
    int64_t pad = ac.stack_bytes % 16 ? 8 : 0;
    if (pad)
        ins2(M_SUB, 8, op_imm(pad), op_preg(R_RSP));
    for (int k = c->nargs - 1; k >= 0; k--)
        if (ac.args[k].reg < 0)
            ins1(M_PUSH, 8, op_vreg(vals[k]));

    unsigned uses = 0;
    for (int k = 0; k < c->nargs; k++) {
        if (ac.args[k].reg < 0)
            continue;
        int size = vsize(vals[k]) < 4 ? 4 : vsize(vals[k]);
        ins2(M_MOV, size, op_vreg(vals[k]), op_preg(ac.args[k].reg));
        uses |= REG_BIT(ac.args[k].reg);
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
    if (ac.stack_bytes + pad)
        ins2(M_ADD, 8, op_imm(ac.stack_bytes + pad), op_preg(R_RSP));
    if (i->dst)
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

static void sel_branch(IrInst *i)
{
    int size = vsize(i->a);
    ins2(M_CMP, size, op_imm(0), op_vreg(i->a));
    MInst *j = ins0(M_JCC, 0);
    j->cc = CC_NE;
    j->target = S.bmap[i->target->id];
    MInst *e = ins0(M_JMP, 0);
    e->target = S.bmap[i->target2->id];
}

static void sel_switch(IrInst *i)
{
    IrSwitch *sw = i->sw;
    int size = vsize(i->a);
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
    MInst *j = ins0(M_JCC, 0);
    j->cc = CC_AE;
    j->target = S.bmap[sw->dflt->id];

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
    if (i->a) {
        if (S.f->ret_mem)
            abi_classify(S.f->ret_ctype);
        IrType t = S.f->ret_type;
        if (!ir_type_is_int(t) && t != IT_PTR)
            sel_float();
        int size = ir_type_size(t);
        int v = i->a;
        if (size < 4) {
            Type *ct = S.f->ret_ctype;
            v = extend(v, size, 4, type_is_integer(ct) && type_is_signed(ct));
            size = 4;
        }
        ins2(M_MOV, size, op_vreg(v), op_preg(R_RAX));
        uses = REG_BIT(R_RAX);
    }
    MInst *r = ins0(M_RET, 8);
    r->uses = uses;
}

static void sel_inst(IrInst *i)
{
    switch (i->op) {
    case IR_CONST:
        ins2(M_MOV, ir_type_size(i->type), op_imm(i->imm), op_vreg(i->dst));
        break;
    case IR_SLOT_ADDR:
        sel_slot_addr(i);
        break;
    case IR_GLOBAL_ADDR:
        sel_global_addr(i);
        break;
    case IR_COPY:
        if (ir_type_is_float(i->type))
            sel_float();
        ins2(M_MOV, ir_type_size(i->type), op_vreg(i->a), op_vreg(i->dst));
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
        ins2(M_MOV, 8, op_vreg(i->a), op_vreg(i->dst));
        ins2(M_ADD, 8, op_vreg(i->b), op_vreg(i->dst));
        break;
    case IR_EQ: case IR_NE: case IR_SLT: case IR_SLE: case IR_SGT: case IR_SGE:
    case IR_ULT: case IR_ULE: case IR_UGT: case IR_UGE:
        sel_compare(i);
        break;
    case IR_SEXT: case IR_ZEXT: case IR_TRUNC: case IR_PTOI: case IR_ITOP:
    case IR_SITOF: case IR_UITOF: case IR_FTOSI: case IR_FTOUI: case IR_FEXT: case IR_FTRUNC:
        sel_conversion(i);
        break;
    case IR_LOAD:
        if (ir_type_is_float(i->type))
            sel_float();
        ins2(M_MOV, ir_type_size(i->type), op_mem(MB_VREG, i->a, 0, NULL), op_vreg(i->dst));
        break;
    case IR_STORE:
        if (ir_type_is_float(i->type))
            sel_float();
        ins2(M_MOV, ir_type_size(i->type), op_vreg(i->b), op_mem(MB_VREG, i->a, 0, NULL));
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
        sel_va();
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
    case IR_JMP: {
        MInst *j = ins0(M_JMP, 0);
        j->target = S.bmap[i->target->id];
        break;
    }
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
        sel_float();
    }
}

/* Incoming parameters and the over-aligned area, at the start of the entry
 * block. */
static void sel_entry(void)
{
    IrFunc *f = S.f;
    AbiCall ac;
    if (f->ret_mem)
        abi_classify(f->ret_ctype);
    abi_place_params(f, &ac);
    for (int k = 0; k < f->nparams; k++) {
        IrParam *p = &f->params[k];
        if (ac.args[k].cls != AC_INTEGER)
            sel_float();
        int size = ir_type_size(p->type);
        if (ac.args[k].reg >= 0)
            ins2(M_MOV, size, op_preg(ac.args[k].reg), op_vreg(p->vreg));
        else
            ins2(M_MOV, size, op_mem(MB_PREG, R_RBP, 16 + ac.args[k].stack_off, NULL),
                 op_vreg(p->vreg));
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
    if (!max_align)
        return;
    int obj = frame_obj(area + max_align, 16);
    S.aligned_base = new_vreg(8);
    ins2(M_LEA, 8, op_mem(MB_FRAME, obj, 0, NULL), op_vreg(S.aligned_base));
    ins2(M_ADD, 8, op_imm(max_align - 1), op_vreg(S.aligned_base));
    ins2(M_AND, 8, op_imm(-(int64_t)max_align), op_vreg(S.aligned_base));
}

MFunc *x86_select(IrFunc *f, int index)
{
    memset(&S, 0, sizeof S);
    MFunc *mf = arena_alloc(&fn_arena, sizeof *mf);
    S.f = f;
    S.mf = mf;
    mf->ir = f;
    mf->name = f->sym->name;
    mf->index = index;

    for (int v = 1; v < f->nvregs; v++)
        if (ir_type_is_float(f->vreg_types[v]))
            sel_float();
    mf->vreg_cap = f->nvregs * 2 + 16;
    mf->vreg_size = arena_alloc(&fn_arena, sizeof(int) * (size_t)mf->vreg_cap);
    mf->nvregs = f->nvregs;
    for (int v = 1; v < f->nvregs; v++)
        mf->vreg_size[v] = ir_type_size(f->vreg_types[v]);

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
        mf->nblocks++;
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
    case M_MOVSX: case M_MOVZX:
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

static void operand_roles(MInst *i, int pos, int *use, int *def)
{
    *use = 1;
    *def = 0;
    switch (i->op) {
    case M_MOV: case M_MOVSX: case M_MOVZX: case M_LEA:
        if (pos == 1) {
            *use = 0;
            *def = 1;
        }
        break;
    case M_ADD: case M_SUB: case M_IMUL: case M_AND: case M_OR: case M_XOR:
    case M_SHL: case M_SAR: case M_SHR:
        *def = pos == 1;
        break;
    case M_NEG: case M_NOT:
        *def = 1;
        break;
    case M_SETCC:
        *use = 0;
        *def = 1;
        break;
    default:
        break;
    }
}

/* Whether operand `pos` may be a memory operand (the other one is not). */
static int memory_allowed(MInst *i, int pos)
{
    switch (i->op) {
    case M_MOV:
        if (pos == 1 && i->ops[0].kind == MO_IMM && !fits32(i->ops[0].imm))
            return 0;
        return 1;
    case M_MOVSX: case M_MOVZX: case M_IMUL:
        return pos == 0;
    case M_LEA:
        return 0;
    case M_SHL: case M_SAR: case M_SHR:
        return pos == 1;
    default:
        return 1;
    }
}

static MInst *spill_move(int size, MOperand src, MOperand dst)
{
    MInst *m = new_inst(M_MOV, size);
    m->ops[0] = src;
    m->ops[1] = dst;
    return m;
}

static void spill_inst(MBlock *b, MInst *i)
{
    static const MReg scratch[2] = {R_R11, R_R10};
    int nscratch = 0;
    for (int pos = 0; pos < 2; pos++) {
        MOperand *o = &i->ops[pos];
        if (o->kind != MO_MEM || o->base_kind != MB_VREG)
            continue;
        MReg r = scratch[nscratch++];
        insert_before(b, i, spill_move(8, op_mem(MB_SPILL, o->base, 0, NULL), op_preg(r)));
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
        if (!has_mem && memory_allowed(i, pos)) {
            *o = op_mem(MB_SPILL, v, 0, NULL);
            has_mem = 1;
            continue;
        }
        if (nscratch == 2)
            internal_error("function '%s': instruction needs more than two scratch registers",
                           S.mf->name);
        MReg r = scratch[nscratch++];
        int size = operand_size(i, pos);
        int use, def;
        operand_roles(i, pos, &use, &def);
        if (use)
            insert_before(b, i, spill_move(size, op_mem(MB_SPILL, v, 0, NULL), op_preg(r)));
        if (def) {
            MInst *st = spill_move(size, op_preg(r), op_mem(MB_SPILL, v, 0, NULL));
            insert_after(b, after, st);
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
    mf->spill_off = arena_alloc(&fn_arena, sizeof(int64_t) * (size_t)(mf->nvregs + 1));
    for (int v = 1; v < mf->nvregs; v++) {
        if (!mf->vreg_size[v])
            continue;
        off += 8;
        mf->spill_off[v] = -off;
    }
    for (int r = 0; r < R_NUM; r++) {
        if (!(mf->saved_regs & REG_BIT(r)))
            continue;
        off += 8;
        mf->saved_off[r] = -off;
    }
    mf->frame_size = (off + 15) / 16 * 16;
    if (mf->frame_size > INT32_MAX)
        internal_error("function '%s': stack frame of %lld bytes is too large", mf->name,
                       (long long)mf->frame_size);
}
