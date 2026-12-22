/* Lowering of the typed AST to the IR (vault/CONTRACT.md, sections 4.1 and
 * 4.2). Every conversion the AST leaves implicit in the operation (unsigned
 * wrapping at the width of the type, the scaling of pointer arithmetic,
 * bit-field masks) becomes explicit here.
 *
 * Automatic objects live in stack slots; a variable length array lives in
 * memory from IR_ALLOCA, and its slot holds the address. Each VLA
 * declaration saves the stack pointer first, and leaving its scope (the end
 * of the block, break, continue, goto) restores it. The sizes of variably
 * modified types are evaluated where their declarator appears (C11
 * 6.7.6.2p2, 6.7.8p3) and kept in slots.
 *
 * Values that join after a branch (&&, ||, ?:) go through temporary slots,
 * so that virtual registers are assigned once (ir.h).
 *
 * Functions, data and string literals reach the sink in the order of the
 * source (CONTRACT 2.8): the file-scope entities in the order of their
 * first declaration, each followed by the string literals it used first. */
#include "ir.h"
#include "parse.h"

#include <stdlib.h>
#include <string.h>

/* ---- unit state ---- */

static const IrSink *sink;
static Map str_pool;            /* unit size + bytes -> IrGlobal */
static Vec(IrData *) pending;   /* string literals not yet sent */
static int str_count;
static int local_static_count;

/* ---- function state ---- */

typedef struct VlaFrame VlaFrame;
struct VlaFrame {
    VlaFrame *parent;
    IrSlot *sp; /* the stack pointer before the allocation */
};

typedef struct VlaSize VlaSize;
struct VlaSize {
    VlaSize *next;
    Type *type;
    IrSlot *slot;   /* byte size, i64 */
    int from_typedef;
};

typedef struct LabelInfo {
    IrBlock *block;
    VlaFrame *vla;
    int defined;
} LabelInfo;

typedef struct PendingGoto {
    IrBlock *from;
    VlaFrame *vla;
    LabelInfo *label;
} PendingGoto;

typedef struct CaseBlock {
    Node *node;
    IrBlock *block;
} CaseBlock;

typedef struct SwitchState SwitchState;
struct SwitchState {
    Vec(CaseBlock) cases; /* in source order */
    IrBlock *dflt;
};

static struct {
    Obj *fn;
    IrFunc *f;
    IrBlock *cur;
    VlaFrame *vla;
    VlaSize *sizes;
    IrBlock *brk, *cont;
    VlaFrame *brk_vla, *cont_vla;
    SwitchState *sw;
    Map labels;
    Vec(PendingGoto) gotos;
} L;

static int gen_expr(Node *n);
static int gen_addr(Node *n);
static void gen_stmt(Node *n);
static void gen_cond(Node *n, IrBlock *t, IrBlock *f);
static int type_size_val(Type *t);
static void init_local(Obj *v, int addr);

/* ---- types ---- */

static IrType int_type_of_size(int64_t size)
{
    switch (size) {
    case 1: return IT_I8;
    case 2: return IT_I16;
    case 4: return IT_I32;
    case 8: return IT_I64;
    }
    internal_error("no IR integer type of %lld bytes", (long long)size);
}

/* The IR type of a value of C type `t`. Arrays, functions, structures and
 * unions are represented by their address. */
static IrType irt(Type *t)
{
    switch (t->kind) {
    case TY_VOID: return IT_VOID;
    case TY_FLOAT: return IT_F32;
    case TY_DOUBLE: return IT_F64;
    case TY_LDOUBLE: return IT_F80;
    case TY_PTR: case TY_ARRAY: case TY_FUNC: case TY_STRUCT: case TY_UNION: return IT_PTR;
    default: return int_type_of_size(type_size(t));
    }
}

static int is_agg(Type *t)
{
    return t->kind == TY_ARRAY || t->kind == TY_FUNC || t->kind == TY_STRUCT ||
           t->kind == TY_UNION;
}

/* An array whose size is only known at run time. */
static int is_dynamic(Type *t)
{
    return t->kind == TY_ARRAY && type_is_vm(t);
}

/* An array variable of 16 bytes or more is aligned to at least 16 (System V
 * x86-64 ABI 3.1.2), whatever its element type. */
static int obj_align(Obj *o)
{
    int a = type_align(o->type);
    if (o->align > a)
        a = o->align;
    if (o->type->kind == TY_ARRAY && !type_is_vm(o->type) && type_size(o->type) >= 16 && a < 16)
        a = 16;
    return a > 0 ? a : 1;
}

static int natural_align(Type *t)
{
    int a = type_align(t);
    return a > 0 ? a : 1;
}

/* ---- emission ---- */

static int terminated(IrBlock *b)
{
    return b && b->last && ir_is_terminator(b->last->op);
}

static IrInst *emit(IrOp op, IrType t)
{
    if (terminated(L.cur)) {
        /* Code after a jump: unreachable unless a label follows; it goes
         * into a block of its own that ir_remove_unreachable drops. */
        IrBlock *b = ir_new_block(L.f);
        ir_place_block(L.f, b);
        L.cur = b;
    }
    IrInst *i = ir_new_inst(op, t);
    ir_append(L.cur, i);
    return i;
}

static int emit_val(IrOp op, IrType t, int a, int b)
{
    IrInst *i = emit(op, t);
    i->a = a;
    i->b = b;
    i->dst = ir_new_vreg(L.f, t);
    return i->dst;
}

static int emit_cmp(IrOp op, IrType t, int a, int b)
{
    IrInst *i = emit(op, t);
    i->a = a;
    i->b = b;
    i->dst = ir_new_vreg(L.f, IT_I32);
    return i->dst;
}

static int emit_conv(IrOp op, IrType from, IrType to, int a)
{
    IrInst *i = emit(op, to);
    i->src_type = from;
    i->a = a;
    i->dst = ir_new_vreg(L.f, to);
    return i->dst;
}

static int iconst(IrType t, int64_t v)
{
    IrInst *i = emit(IR_CONST, t);
    i->imm = ir_wrap(t, v);
    i->dst = ir_new_vreg(L.f, t);
    return i->dst;
}

static int fconst(IrType t, long double v)
{
    IrInst *i = emit(IR_FCONST, t);
    if (t == IT_F32)
        i->fimm = (float)v;
    else if (t == IT_F64)
        i->fimm = (double)v;
    else
        i->fimm = v;
    i->dst = ir_new_vreg(L.f, t);
    return i->dst;
}

static void emit_jmp(IrBlock *target)
{
    IrInst *i = emit(IR_JMP, IT_VOID);
    i->target = target;
}

static void emit_br(int cond, IrBlock *t, IrBlock *f)
{
    IrInst *i = emit(IR_BR, IT_VOID);
    i->a = cond;
    i->target = t;
    i->target2 = f;
}

/* Makes `b` the current block, falling through from the current one. */
static void start_block(IrBlock *b)
{
    if (!terminated(L.cur))
        emit_jmp(b);
    ir_place_block(L.f, b);
    L.cur = b;
}

static IrBlock *new_block(void)
{
    return ir_new_block(L.f);
}

static int slot_addr(IrSlot *s)
{
    IrInst *i = emit(IR_SLOT_ADDR, IT_PTR);
    i->slot = s;
    i->dst = ir_new_vreg(L.f, IT_PTR);
    return i->dst;
}

static int global_addr(IrGlobal *g, int64_t off)
{
    IrInst *i = emit(IR_GLOBAL_ADDR, IT_PTR);
    i->sym = g;
    i->imm = off;
    i->dst = ir_new_vreg(L.f, IT_PTR);
    return i->dst;
}

static int padd_const(int base, int64_t off)
{
    if (off == 0)
        return base;
    return emit_val(IR_PADD, IT_PTR, base, iconst(IT_I64, off));
}

static int emit_load(int addr, IrType t, int align, int vol)
{
    IrInst *i = emit(IR_LOAD, t);
    i->a = addr;
    i->align = align > 0 ? align : 1;
    i->vol = vol;
    i->dst = ir_new_vreg(L.f, t);
    return i->dst;
}

static void emit_store(int addr, int val, IrType t, int align, int vol)
{
    IrInst *i = emit(IR_STORE, t);
    i->a = addr;
    i->b = val;
    i->align = align > 0 ? align : 1;
    i->vol = vol;
}

static void emit_memcpy(int dst, int src, int64_t n, int align, int vol)
{
    IrInst *i = emit(IR_MEMCPY, IT_VOID);
    i->a = dst;
    i->b = src;
    i->imm = n;
    i->align = align > 0 ? align : 1;
    i->vol = vol;
}

static void emit_memset(int dst, int byte, int64_t n, int align)
{
    IrInst *i = emit(IR_MEMSET, IT_VOID);
    i->a = dst;
    i->imm = n;
    i->imm2 = byte;
    i->align = align > 0 ? align : 1;
}

static IrSlot *temp_slot(int64_t size, int align, const char *note)
{
    return ir_new_slot(L.f, size, align, NULL, note);
}

static IrSlot *temp_slot_for(IrType t)
{
    int size = ir_type_size(t);
    return temp_slot(size, size, "temporary");
}

/* Stores value `v`, already computed, into temporary `s`. Values are never
 * computed in the arguments of an emitting call next to another emitting
 * argument: the host compiler's order of evaluation would then decide the
 * order of the instructions (CONTRACT 2.8). */
static void store_temp(IrSlot *s, int v, IrType t)
{
    int addr = slot_addr(s);
    emit_store(addr, v, t, ir_type_size(t), 0);
}

/* ---- symbols ---- */

static int is_alloca_name(const char *name)
{
    return !strcmp(name, "alloca") || !strcmp(name, "__builtin_alloca");
}

/* A C99 inline definition with external linkage provides no external
 * definition (C11 6.7.4p7): calls refer to the one in another unit. */
static int is_inline_only(Obj *fn)
{
    return fn->linkage == LINK_EXTERNAL && fn->all_inline;
}

static int func_is_emitted(Obj *fn)
{
    if (!fn->body || is_inline_only(fn))
        return 0;
    if (fn->linkage == LINK_INTERNAL && !fn->is_used && !find_attr(fn->attrs, "used") &&
        !find_attr(fn->attrs, "constructor") && !find_attr(fn->attrs, "destructor"))
        return 0;
    return 1;
}

static IrGlobal *global_for(Obj *o)
{
    if (o->ir)
        return o->ir;
    IrGlobal *g = arena_alloc(&tu_arena, sizeof *g);
    g->obj = o;
    g->is_func = o->kind == OBJ_FUNC;
    g->is_tls = o->is_thread_local;
    g->is_weak = find_attr(o->attrs, "weak") != NULL;
    g->is_alias = find_attr(o->attrs, "alias") != NULL;
    if (o->kind == OBJ_VAR && (o->is_local || !o->name)) {
        /* Block-scope statics, __func__ and file-scope compound literals
         * get names no C identifier can take, numbered in source order. */
        char *s = format("%s.%d", o->name ? o->name : "__compound_literal",
                         ++local_static_count);
        g->name = intern_cstr(s);
        free(s);
        g->is_local = 1;
        g->is_defined = 1;
    } else {
        g->name = o->asm_name ? o->asm_name : o->name;
        g->is_local = o->linkage == LINK_INTERNAL;
        g->is_defined = o->kind == OBJ_FUNC ? func_is_emitted(o) : o->is_defined;
    }
    o->ir = g;
    return g;
}

/* The pooled copy of string literal `s`: one per contents and unit size,
 * numbered in order of first use. */
static IrGlobal *string_global(Node *s)
{
    int unit = (int)type_size(s->type->base);
    size_t nbytes = s->strlen * (size_t)unit;
    char *key = arena_alloc(&tu_arena, nbytes + 1);
    key[0] = (char)unit;
    memcpy(key + 1, s->str, nbytes);
    IrGlobal *g = map_get(&str_pool, key, nbytes + 1);
    if (g)
        return g;
    g = arena_alloc(&tu_arena, sizeof *g);
    char *name = format(".L.str.%d", str_count++);
    g->name = intern_cstr(name);
    free(name);
    g->is_local = 1;
    g->is_defined = 1;
    map_put(&str_pool, key, nbytes + 1, g);
    IrData *d = arena_alloc(&tu_arena, sizeof *d);
    d->sym = g;
    d->size = (int64_t)nbytes;
    d->align = unit;
    d->section = SEC_STRING;
    d->bytes = (unsigned char *)key + 1;
    vec_push(&pending, d);
    return g;
}

static void flush_strings(void)
{
    for (size_t i = 0; i < pending.len; i++) {
        ir_verify_data(pending.data[i]);
        sink->data(pending.data[i], sink->ctx);
    }
    pending.len = 0;
}

/* ---- conversions (C11 6.3) ---- */

static int int_resize(int v, IrType from, IrType to, int is_signed)
{
    if (from == to)
        return v;
    if (ir_type_size(from) < ir_type_size(to))
        return emit_conv(is_signed ? IR_SEXT : IR_ZEXT, from, to, v);
    return emit_conv(IR_TRUNC, from, to, v);
}

static int is_zero(int v, Type *t)
{
    IrType it = irt(t);
    if (ir_type_is_float(it))
        return emit_cmp(IR_FEQ, it, v, fconst(it, 0));
    return emit_cmp(IR_EQ, it, v, iconst(it, 0));
}

static int is_nonzero(int v, Type *t)
{
    IrType it = irt(t);
    if (ir_type_is_float(it))
        return emit_cmp(IR_FNE, it, v, fconst(it, 0));
    return emit_cmp(IR_NE, it, v, iconst(it, 0));
}

/* Converts value `v` of type `from` to type `to`. */
static int conv(int v, Type *from, Type *to)
{
    if (to->kind == TY_VOID)
        return 0;
    if (is_agg(to) || is_agg(from))
        return v;
    IrType ft = irt(from), tt = irt(to);
    if (to->kind == TY_BOOL) {
        if (from->kind == TY_BOOL)
            return v;
        return int_resize(is_nonzero(v, from), IT_I32, IT_I8, 0);
    }
    if (ir_type_is_float(tt)) {
        if (ir_type_is_float(ft)) {
            if (ft == tt)
                return v;
            return emit_conv(ft < tt ? IR_FEXT : IR_FTRUNC, ft, tt, v);
        }
        int s = type_is_signed(from);
        if (ft == IT_I8 || ft == IT_I16) {
            v = int_resize(v, ft, IT_I32, s);
            ft = IT_I32;
            s = 1; /* every value of a narrow type fits a signed int */
        } else if (ft == IT_I32 && !s) {
            v = int_resize(v, IT_I32, IT_I64, 0);
            ft = IT_I64;
            s = 1;
        }
        return emit_conv(s ? IR_SITOF : IR_UITOF, ft, tt, v);
    }
    if (ir_type_is_float(ft)) {
        int s = type_is_signed(to);
        if (tt == IT_I64)
            return emit_conv(s ? IR_FTOSI : IR_FTOUI, ft, IT_I64, v);
        /* unsigned int needs the range of a 64-bit signed conversion */
        IrType mid = tt == IT_I32 && !s ? IT_I64 : IT_I32;
        int r = emit_conv(IR_FTOSI, ft, mid, v);
        return int_resize(r, mid, tt, 1);
    }
    if (tt == IT_PTR) {
        if (ft == IT_PTR)
            return v;
        v = int_resize(v, ft, IT_I64, type_is_signed(from));
        return emit_conv(IR_ITOP, IT_I64, IT_PTR, v);
    }
    if (ft == IT_PTR) {
        v = emit_conv(IR_PTOI, IT_PTR, IT_I64, v);
        return int_resize(v, IT_I64, tt, 0);
    }
    return int_resize(v, ft, tt, type_is_signed(from));
}

/* ---- variably modified types ---- */

static Type *size_key(Type *t)
{
    return t->unqual ? t->unqual : t;
}

static VlaSize *find_size(Type *t)
{
    Type *k = size_key(t);
    for (VlaSize *s = L.sizes; s; s = s->next)
        if (s->type == k)
            return s;
    return NULL;
}

/* Run-time size in bytes of `t`, as an i64. */
static int type_size_val(Type *t)
{
    if (!type_is_vm(t) || t->kind != TY_ARRAY)
        return iconst(IT_I64, t->kind == TY_FUNC || t->kind == TY_VOID ? 1 : type_size(t));
    VlaSize *s = find_size(t);
    if (s)
        return emit_load(slot_addr(s->slot), IT_I64, 8, 0);
    /* A type written in a cast or in sizeof: evaluated where it is used. */
    int elem = type_size_val(t->base);
    int len;
    if (t->is_vla) {
        if (!t->vla_len)
            internal_error("variable length array of unspecified size outside a prototype");
        len = conv(gen_expr(t->vla_len), t->vla_len->type, ty_long);
    } else {
        len = iconst(IT_I64, t->len);
    }
    return emit_val(IR_MUL, IT_I64, len, elem);
}

/* Evaluates the sizes of the variable length arrays in `t`, innermost
 * first, where their declarator appears. Sizes that belong to a typedef
 * were evaluated at the typedef and are not evaluated again. */
static void eval_vla_sizes(Type *t, int from_typedef)
{
    if (!t || !type_is_vm(t))
        return;
    if (t->kind == TY_PTR) {
        eval_vla_sizes(t->base, from_typedef);
        return;
    }
    if (t->kind != TY_ARRAY)
        return;
    VlaSize *s = find_size(t);
    if (s && s->from_typedef && !from_typedef)
        return;
    eval_vla_sizes(t->base, from_typedef);
    if (!t->is_vla)
        return;
    if (!s) {
        s = arena_alloc(&fn_arena, sizeof *s);
        s->type = size_key(t);
        s->slot = temp_slot(8, 8, "vla size");
        s->next = L.sizes;
        L.sizes = s;
    }
    s->from_typedef = from_typedef;
    if (!t->vla_len)
        internal_error("variable length array of unspecified size outside a prototype");
    int len = conv(gen_expr(t->vla_len), t->vla_len->type, ty_long);
    int size = emit_val(IR_MUL, IT_I64, len, type_size_val(t->base));
    emit_store(slot_addr(s->slot), size, IT_I64, 8, 0);
}

static int frame_in_chain(VlaFrame *x, VlaFrame *chain)
{
    for (VlaFrame *c = chain; c; c = c->parent)
        if (c == x)
            return 1;
    return 0;
}

/* Releases the arrays allocated in `from` but not in `to`. */
static void vla_unwind(VlaFrame *from, VlaFrame *to)
{
    VlaFrame *outer = NULL;
    for (VlaFrame *x = from; x && !frame_in_chain(x, to); x = x->parent)
        outer = x;
    if (!outer)
        return;
    int sp = emit_load(slot_addr(outer->sp), IT_PTR, 8, 0);
    IrInst *i = emit(IR_SP_RESTORE, IT_VOID);
    i->a = sp;
}

static void alloc_vla(Obj *v)
{
    VlaFrame *fr = arena_alloc(&fn_arena, sizeof *fr);
    fr->parent = L.vla;
    fr->sp = temp_slot(8, 8, "saved stack pointer");
    IrInst *save = emit(IR_SP_SAVE, IT_PTR);
    save->dst = ir_new_vreg(L.f, IT_PTR);
    emit_store(slot_addr(fr->sp), save->dst, IT_PTR, 8, 0);
    L.vla = fr;
    int size = type_size_val(v->type);
    int align = obj_align(v);
    if (align < 16)
        align = 16;
    IrInst *a = emit(IR_ALLOCA, IT_PTR);
    a->a = size;
    a->imm = align;
    a->dst = ir_new_vreg(L.f, IT_PTR);
    emit_store(slot_addr(v->ir), a->dst, IT_PTR, 8, 0);
}

/* ---- lvalues ---- */

typedef struct LVal {
    int addr;
    Type *type;
    Member *bf; /* bit-field: addr is the start of its storage unit */
    int align;
    int vol;
} LVal;

static int var_addr(Obj *o)
{
    if (o->kind == OBJ_FUNC || o->is_static_storage)
        return global_addr(global_for(o), 0);
    IrSlot *s = o->ir;
    if (!s)
        internal_error("'%s' has no stack slot", o->name ? o->name : "(unnamed)");
    int a = slot_addr(s);
    if (is_dynamic(o->type))
        return emit_load(a, IT_PTR, 8, 0);
    return a;
}

static LVal gen_lval(Node *n)
{
    LVal lv = {0};
    lv.type = n->type;
    lv.vol = (n->type->quals & Q_VOLATILE) != 0;
    lv.align = natural_align(n->type);
    if (n->kind == ND_MEMBER) {
        Member *m = n->member;
        int base = n->op == P_ARROW ? gen_expr(n->lhs) : gen_addr(n->lhs);
        lv.addr = padd_const(base, m->offset);
        if (m->is_bitfield)
            lv.bf = m;
        if (m->align > 0 && m->align < lv.align)
            lv.align = m->align;
        if (m->packed)
            lv.align = 1;
        return lv;
    }
    lv.addr = gen_addr(n);
    return lv;
}

static int unit_mask_shift_ok(int bits, int amount)
{
    return amount > 0 && amount < bits;
}

static uint64_t low_mask(int width)
{
    return width >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << width) - 1;
}

/* The `w` bits at `off` of `c` (of type t), sign- or zero-extended. */
static int bf_extract(int c, IrType t, int off, int w, int sgn)
{
    int bits = ir_type_size(t) * 8;
    if (sgn) {
        if (unit_mask_shift_ok(bits, bits - off - w))
            c = emit_val(IR_SHL, t, c, iconst(t, bits - off - w));
        if (unit_mask_shift_ok(bits, bits - w))
            c = emit_val(IR_SAR, t, c, iconst(t, bits - w));
        return c;
    }
    if (unit_mask_shift_ok(bits, off))
        c = emit_val(IR_SHR, t, c, iconst(t, off));
    if (w < bits)
        c = emit_val(IR_AND, t, c, iconst(t, (int64_t)low_mask(w)));
    return c;
}

/* A bit-field reached byte by byte: the address of its first byte, the
 * offset of its first bit in that byte and how many bytes hold it. */
typedef struct BfBytes {
    int addr;
    int off;
    int n;
} BfBytes;

static BfBytes bf_bytes(LVal *lv)
{
    Member *m = lv->bf;
    BfBytes b;
    b.addr = padd_const(lv->addr, m->bit_offset / 8);
    b.off = m->bit_offset % 8;
    b.n = (b.off + m->bit_width + 7) / 8;
    if (b.n > 8)
        error_tok(m->tok, "bit-field '%s' spans more than 8 bytes, which is not supported",
                  m->name ? m->name : "");
    return b;
}

/* Whether the bit-field is accessed through a storage unit of its declared
 * type. In a packed record the unit may extend past the end of the object,
 * so only the bytes that hold the field are touched. */
static int bf_fits(Member *m)
{
    int packed = m->packed || m->align < natural_align(m->type); /* member or record */
    return !packed && m->bit_offset + m->bit_width <= type_size(m->type) * 8;
}

static int gather_bytes(int addr, int n, int vol)
{
    int acc = 0;
    for (int i = 0; i < n; i++) {
        int b = emit_load(padd_const(addr, i), IT_I8, 1, vol);
        b = int_resize(b, IT_I8, IT_I64, 0);
        if (i)
            b = emit_val(IR_SHL, IT_I64, b, iconst(IT_I64, 8 * i));
        acc = i ? emit_val(IR_OR, IT_I64, acc, b) : b;
    }
    return acc;
}

static void scatter_bytes(int addr, int v, int n, int vol)
{
    for (int i = 0; i < n; i++) {
        int b = i ? emit_val(IR_SHR, IT_I64, v, iconst(IT_I64, 8 * i)) : v;
        b = int_resize(b, IT_I64, IT_I8, 0);
        emit_store(padd_const(addr, i), b, IT_I8, 1, vol);
    }
}

static int bf_load(LVal *lv)
{
    Member *m = lv->bf;
    IrType vt = irt(m->type);
    int sgn = type_is_signed(m->type);
    if (bf_fits(m)) {
        int c = emit_load(lv->addr, vt, lv->align, lv->vol);
        return bf_extract(c, vt, m->bit_offset, m->bit_width, sgn);
    }
    BfBytes b = bf_bytes(lv);
    int c = gather_bytes(b.addr, b.n, lv->vol);
    c = bf_extract(c, IT_I64, b.off, m->bit_width, sgn);
    return int_resize(c, IT_I64, vt, sgn);
}

/* Stores `v` (of the member's type) into bit-field lv and returns the value
 * the field now holds. */
static int bf_store(LVal *lv, int v)
{
    Member *m = lv->bf;
    IrType vt = irt(m->type);
    int sgn = type_is_signed(m->type);
    int off = m->bit_offset, w = m->bit_width;
    IrType ut = vt;
    BfBytes b = {0, 0, 0};
    int c;
    if (bf_fits(m)) {
        c = emit_load(lv->addr, ut, lv->align, lv->vol);
    } else {
        ut = IT_I64;
        b = bf_bytes(lv);
        off = b.off;
        c = gather_bytes(b.addr, b.n, lv->vol);
    }
    int bits = ir_type_size(ut) * 8;
    uint64_t mask = low_mask(w) << off;
    int nv = int_resize(v, vt, ut, 0);
    if (w < bits)
        nv = emit_val(IR_AND, ut, nv, iconst(ut, (int64_t)low_mask(w)));
    if (off)
        nv = emit_val(IR_SHL, ut, nv, iconst(ut, off));
    c = emit_val(IR_AND, ut, c, iconst(ut, (int64_t)~mask));
    c = emit_val(IR_OR, ut, c, nv);
    if (b.n)
        scatter_bytes(b.addr, c, b.n, lv->vol);
    else
        emit_store(lv->addr, c, ut, lv->align, lv->vol);
    return bf_extract(v, vt, 0, w, sgn);
}

static int lval_load(LVal *lv)
{
    if (lv->bf)
        return bf_load(lv);
    if (is_agg(lv->type))
        return lv->addr;
    return emit_load(lv->addr, irt(lv->type), lv->align, lv->vol);
}

/* Stores `v` and returns the value of the assignment expression. */
static int lval_store(LVal *lv, int v)
{
    if (lv->bf)
        return bf_store(lv, v);
    if (is_agg(lv->type))
        emit_memcpy(lv->addr, v, type_size(lv->type), lv->align, lv->vol);
    else
        emit_store(lv->addr, v, irt(lv->type), lv->align, lv->vol);
    return v;
}

/* ---- expressions ---- */

static int compound_literal(Node *n)
{
    Obj *o = n->var;
    if (o->is_static_storage)
        return global_addr(global_for(o), 0);
    int addr = var_addr(o);
    /* Each evaluation creates the object anew (C11 6.5.2.5p16). */
    if (o->init)
        init_local(o, addr);
    return addr;
}

static int gen_addr(Node *n)
{
    switch (n->kind) {
    case ND_VAR:
        return var_addr(n->var);
    case ND_DEREF:
        return gen_expr(n->lhs);
    case ND_MEMBER: {
        if (n->member->is_bitfield)
            internal_error("address of a bit-field");
        LVal lv = gen_lval(n);
        return lv.addr;
    }
    case ND_STR:
        return global_addr(string_global(n), 0);
    case ND_COMPOUND_LIT:
        return compound_literal(n);
    default:
        /* A structure or union value that is not an lvalue (a call, an
         * assignment, ?:, a statement expression): its temporary memory. */
        if (is_agg(n->type))
            return gen_expr(n);
        internal_error("not an lvalue");
    }
}

static int load_lval(Node *n)
{
    if (is_agg(n->type))
        return gen_addr(n);
    if (n->type->kind == TY_VOID) {
        if (n->kind == ND_DEREF)
            gen_expr(n->lhs);
        return 0;
    }
    LVal lv = gen_lval(n);
    return lval_load(&lv);
}

/* p + i elements of `elem` (p - i if neg). */
static int ptr_offset(int p, int i, Type *elem, int neg)
{
    int64_t size = type_is_vm(elem) ? 0 : type_size(elem);
    int off;
    if (size == 1)
        off = i;
    else if (size > 1)
        off = emit_val(IR_MUL, IT_I64, i, iconst(IT_I64, size));
    else
        off = emit_val(IR_MUL, IT_I64, i, type_size_val(elem));
    if (neg)
        off = emit_val(IR_NEG, IT_I64, off, 0);
    return emit_val(IR_PADD, IT_PTR, p, off);
}

/* The arithmetic of binary operator k on values a and b of type t; for
 * shifts, b has type rt and is brought to t first (only its value counts). */
static int arith(NodeKind k, Type *t, int a, int b, Type *rt)
{
    IrType it = irt(t);
    if (ir_type_is_float(it)) {
        switch (k) {
        case ND_ADD: return emit_val(IR_FADD, it, a, b);
        case ND_SUB: return emit_val(IR_FSUB, it, a, b);
        case ND_MUL: return emit_val(IR_FMUL, it, a, b);
        case ND_DIV: return emit_val(IR_FDIV, it, a, b);
        default: internal_error("floating operator %d", (int)k);
        }
    }
    int sgn = type_is_signed(t);
    switch (k) {
    case ND_ADD: return emit_val(IR_ADD, it, a, b);
    case ND_SUB: return emit_val(IR_SUB, it, a, b);
    case ND_MUL: return emit_val(IR_MUL, it, a, b);
    case ND_DIV: return emit_val(sgn ? IR_SDIV : IR_UDIV, it, a, b);
    case ND_MOD: return emit_val(sgn ? IR_SREM : IR_UREM, it, a, b);
    case ND_BITAND: return emit_val(IR_AND, it, a, b);
    case ND_BITOR: return emit_val(IR_OR, it, a, b);
    case ND_BITXOR: return emit_val(IR_XOR, it, a, b);
    case ND_SHL: case ND_SHR: {
        b = int_resize(b, irt(rt), it, type_is_signed(rt));
        if (k == ND_SHL)
            return emit_val(IR_SHL, it, a, b);
        return emit_val(sgn ? IR_SAR : IR_SHR, it, a, b);
    }
    default:
        internal_error("integer operator %d", (int)k);
    }
}

static int gen_binary(Node *n)
{
    Node *l = n->lhs, *r = n->rhs;
    if ((n->kind == ND_ADD || n->kind == ND_SUB) && n->type->kind == TY_PTR) {
        int p = gen_expr(l);
        int i = gen_expr(r);
        return ptr_offset(p, i, n->type->base, n->kind == ND_SUB);
    }
    if (n->kind == ND_SUB && l->type->kind == TY_PTR && r->type->kind == TY_PTR) {
        int a = emit_conv(IR_PTOI, IT_PTR, IT_I64, gen_expr(l));
        int b = emit_conv(IR_PTOI, IT_PTR, IT_I64, gen_expr(r));
        int d = emit_val(IR_SUB, IT_I64, a, b);
        return emit_val(IR_SDIV, IT_I64, d, type_size_val(l->type->base));
    }
    int a = gen_expr(l);
    int b = gen_expr(r);
    return arith(n->kind, n->type, a, b, r->type);
}

static int gen_compare(Node *n)
{
    Node *l = n->lhs, *r = n->rhs;
    int a = gen_expr(l);
    int b = gen_expr(r);
    Type *t = l->type;
    if (l->type->kind == TY_PTR || r->type->kind == TY_PTR) {
        /* Pointers compare as unsigned addresses; an integer compared with
         * a pointer (accepted with -fpermissive) becomes a pointer. */
        if (l->type->kind != TY_PTR)
            a = conv(a, l->type, r->type);
        if (r->type->kind != TY_PTR)
            b = conv(b, r->type, l->type);
        t = l->type->kind == TY_PTR ? l->type : r->type;
    }
    IrType it = irt(t);
    if (ir_type_is_float(it)) {
        static const IrOp fops[] = {IR_FEQ, IR_FNE, IR_FLT, IR_FLE, IR_FGT, IR_FGE};
        return emit_cmp(fops[n->kind - ND_EQ], it, a, b);
    }
    int sgn = it != IT_PTR && type_is_signed(t);
    IrOp op;
    switch (n->kind) {
    case ND_EQ: op = IR_EQ; break;
    case ND_NE: op = IR_NE; break;
    case ND_LT: op = sgn ? IR_SLT : IR_ULT; break;
    case ND_LE: op = sgn ? IR_SLE : IR_ULE; break;
    case ND_GT: op = sgn ? IR_SGT : IR_UGT; break;
    default: op = sgn ? IR_SGE : IR_UGE; break;
    }
    return emit_cmp(op, it, a, b);
}

/* The 0 or 1 of a condition, through a temporary slot. */
static int gen_logical(Node *n)
{
    IrSlot *tmp = temp_slot_for(IT_I32);
    IrBlock *bt = new_block(), *bf = new_block(), *end = new_block();
    gen_cond(n, bt, bf);
    start_block(bt);
    store_temp(tmp, iconst(IT_I32, 1), IT_I32);
    emit_jmp(end);
    start_block(bf);
    store_temp(tmp, iconst(IT_I32, 0), IT_I32);
    emit_jmp(end);
    start_block(end);
    return emit_load(slot_addr(tmp), IT_I32, 4, 0);
}

static int gen_cond_expr(Node *n)
{
    IrBlock *bt = new_block(), *bf = new_block(), *end = new_block();
    gen_cond(n->cond, bt, bf);
    if (n->type->kind == TY_VOID) {
        start_block(bt);
        gen_expr(n->then);
        emit_jmp(end);
        start_block(bf);
        gen_expr(n->els);
        emit_jmp(end);
        start_block(end);
        return 0;
    }
    IrType it = irt(n->type);
    IrSlot *tmp = temp_slot_for(it);
    start_block(bt);
    store_temp(tmp, gen_expr(n->then), it);
    emit_jmp(end);
    start_block(bf);
    store_temp(tmp, gen_expr(n->els), it);
    emit_jmp(end);
    start_block(end);
    return emit_load(slot_addr(tmp), it, ir_type_size(it), 0);
}

/* Branches to t or f on the truth of scalar `n` (C11 6.5.13-15, 6.8.4,
 * 6.8.5): && and || evaluate their right operand only when needed. */
static void gen_cond(Node *n, IrBlock *t, IrBlock *f)
{
    switch (n->kind) {
    case ND_LOGAND: {
        IrBlock *mid = new_block();
        gen_cond(n->lhs, mid, f);
        start_block(mid);
        gen_cond(n->rhs, t, f);
        return;
    }
    case ND_LOGOR: {
        IrBlock *mid = new_block();
        gen_cond(n->lhs, t, mid);
        start_block(mid);
        gen_cond(n->rhs, t, f);
        return;
    }
    case ND_NOT:
        gen_cond(n->lhs, f, t);
        return;
    case ND_NUM:
        emit_jmp(n->ival ? t : f);
        return;
    default:
        break;
    }
    if (n->type->kind == TY_ARRAY || n->type->kind == TY_FUNC) {
        /* The address of an object or a function is never null, unless
         * it names an undefined weak symbol. */
        int a = gen_addr(n);
        if (n->kind == ND_VAR && find_attr(n->var->attrs, "weak"))
            emit_br(a, t, f);
        else
            emit_jmp(t);
        return;
    }
    int v = gen_expr(n);
    IrType it = irt(n->type);
    if (ir_type_is_float(it))
        v = emit_cmp(IR_FNE, it, v, fconst(it, 0));
    emit_br(v, t, f);
}

static int gen_assign(Node *n)
{
    Node *l = n->lhs;
    if (is_agg(l->type)) {
        int src = gen_expr(n->rhs);
        LVal lv = gen_lval(l);
        emit_memcpy(lv.addr, src, type_size(l->type), lv.align, lv.vol);
        return lv.addr;
    }
    int v = gen_expr(n->rhs);
    LVal lv = gen_lval(l);
    return lval_store(&lv, v);
}

/* lhs op= rhs: the left operand is evaluated once (C11 6.5.16.2p3). */
static int gen_compound_assign(Node *n)
{
    Node *l = n->lhs;
    Type *lt = l->type;
    Type *opt = n->sizeof_type;
    LVal lv = gen_lval(l);
    int r = gen_expr(n->rhs);
    int old = lval_load(&lv);
    int res;
    if (lt->kind == TY_PTR) {
        res = ptr_offset(old, r, lt->base, n->op == ND_SUB);
    } else {
        int a = conv(old, lt, opt);
        res = arith((NodeKind)n->op, opt, a, r, n->rhs->type);
        res = conv(res, opt, lt);
    }
    return lval_store(&lv, res);
}

static int gen_incdec(Node *n)
{
    Type *t = n->type;
    int inc = n->kind == ND_PRE_INC || n->kind == ND_POST_INC;
    int post = n->kind == ND_POST_INC || n->kind == ND_POST_DEC;
    LVal lv = gen_lval(n->lhs);
    int old = lval_load(&lv);
    IrType it = irt(t);
    int nv;
    if (t->kind == TY_PTR) {
        nv = ptr_offset(old, iconst(IT_I64, 1), t->base, !inc);
    } else if (t->kind == TY_BOOL) {
        /* ++ sets a _Bool to 1; -- flips it (6.5.2.4p2, 6.3.1.2). */
        nv = inc ? iconst(IT_I8, 1) : emit_val(IR_XOR, IT_I8, old, iconst(IT_I8, 1));
    } else if (ir_type_is_float(it)) {
        nv = emit_val(inc ? IR_FADD : IR_FSUB, it, old, fconst(it, 1));
    } else {
        nv = emit_val(inc ? IR_ADD : IR_SUB, it, old, iconst(it, 1));
    }
    int stored = lval_store(&lv, nv);
    return post ? old : stored;
}

static int gen_call(Node *n)
{
    Node *fnode = n->lhs;
    Type *ft = fnode->type->base;
    Type *ret = ft->base;
    Obj *direct = NULL;
    if (fnode->kind == ND_ADDR && fnode->lhs->kind == ND_VAR &&
        fnode->lhs->var->kind == OBJ_FUNC)
        direct = fnode->lhs->var;
    if (direct && is_alloca_name(direct->name) && n->args && !n->args->next) {
        /* alloca(size): memory of the frame, released with it or with the
         * enclosing VLA scope (CONTRACT 2.6). */
        Node *a = n->args;
        int size = conv(gen_expr(a), a->type, ty_ulong);
        IrInst *i = emit(IR_ALLOCA, IT_PTR);
        i->a = size;
        i->imm = 16;
        i->dst = ir_new_vreg(L.f, IT_PTR);
        return conv(i->dst, pointer_to(ty_void), n->type);
    }
    IrCall *c = arena_alloc(&fn_arena, sizeof *c);
    c->fn_type = ft;
    if (direct)
        c->sym = global_for(direct);
    else
        c->callee = gen_expr(fnode);
    int nargs = 0;
    for (Node *a = n->args; a; a = a->next)
        nargs++;
    c->args = arena_alloc(&fn_arena, sizeof(IrArg) * (size_t)(nargs ? nargs : 1));
    c->nargs = nargs;
    int k = 0;
    for (Node *a = n->args; a; a = a->next, k++) {
        IrArg *ia = &c->args[k];
        ia->ctype = a->type;
        if (type_is_record(a->type)) {
            /* The callee gets a copy of the value as it was when the
             * argument was evaluated. */
            int src = gen_expr(a);
            int64_t size = type_size(a->type);
            int align = natural_align(a->type);
            int dst = slot_addr(temp_slot(size, align, "argument"));
            emit_memcpy(dst, src, size, align, 0);
            ia->val = dst;
            ia->type = IT_PTR;
            ia->by_mem = 1;
        } else {
            ia->val = gen_expr(a);
            ia->type = irt(a->type);
        }
    }
    c->variadic = ft->variadic || !ft->has_proto;
    c->nfixed = ft->has_proto && ft->nparams < nargs ? ft->nparams : nargs;
    int result = 0;
    if (type_is_record(ret)) {
        c->ret_mem = slot_addr(temp_slot(type_size(ret), natural_align(ret), "result"));
        c->ret_ctype = ret;
        result = c->ret_mem;
    }
    IrInst *i = emit(IR_CALL, ret->kind == TY_VOID || type_is_record(ret) ? IT_VOID : irt(ret));
    i->call = c;
    if (i->type != IT_VOID) {
        i->dst = ir_new_vreg(L.f, i->type);
        result = i->dst;
    }
    /* A noreturn function (_Noreturn or __attribute__((noreturn))) does not
     * come back: what follows the call is unreachable (CONTRACT 2.1). */
    if (direct && direct->is_noreturn)
        emit(IR_UNREACHABLE, IT_VOID);
    return result;
}

static int gen_stmt_expr(Node *n)
{
    VlaFrame *saved = L.vla;
    int result = 0;
    for (Node *s = n->body->body; s; s = s->next) {
        if (!s->next && s->kind == ND_EXPR_STMT && n->type->kind != TY_VOID) {
            Node *e = s->lhs;
            result = e->type->kind == TY_ARRAY || e->type->kind == TY_FUNC ? gen_addr(e)
                                                                           : gen_expr(e);
        } else {
            gen_stmt(s);
        }
    }
    vla_unwind(L.vla, saved);
    L.vla = saved;
    return result;
}

static int gen_va(Node *n)
{
    switch (n->kind) {
    case ND_VA_START: {
        int ap = gen_expr(n->lhs);
        IrInst *i = emit(IR_VA_START, IT_VOID);
        i->a = ap;
        return 0;
    }
    case ND_VA_ARG: {
        int ap = gen_expr(n->lhs);
        Type *t = n->type;
        if (type_is_record(t)) {
            int dst = slot_addr(temp_slot(type_size(t), natural_align(t), "va_arg"));
            IrInst *i = emit(IR_VA_ARG, IT_VOID);
            i->a = ap;
            i->b = dst;
            i->ctype = t;
            return dst;
        }
        IrInst *i = emit(IR_VA_ARG, irt(t));
        i->a = ap;
        i->ctype = t;
        i->dst = ir_new_vreg(L.f, i->type);
        return i->dst;
    }
    case ND_VA_END:
        gen_expr(n->lhs);
        return 0;
    default: {
        int d = gen_expr(n->lhs);
        int s = gen_expr(n->rhs);
        IrInst *i = emit(IR_VA_COPY, IT_VOID);
        i->a = d;
        i->b = s;
        return 0;
    }
    }
}

/* ---- builtins computed in place (CONTRACT 2.6) ---- */

/* t op a, imm */
static int op_imm(IrOp op, IrType t, int a, int64_t imm)
{
    int c = iconst(t, imm);
    return emit_val(op, t, a, c);
}

/* The number of bits set in x (i32 or i64), as an i32: the bit-parallel
 * sum, with no instruction beyond the x86-64 baseline. */
static int popcount_val(int x, IrType t)
{
    int s = op_imm(IR_SHR, t, x, 1);
    s = op_imm(IR_AND, t, s, (int64_t)0x5555555555555555);
    x = emit_val(IR_SUB, t, x, s);
    int lo = op_imm(IR_AND, t, x, (int64_t)0x3333333333333333);
    s = op_imm(IR_SHR, t, x, 2);
    s = op_imm(IR_AND, t, s, (int64_t)0x3333333333333333);
    x = emit_val(IR_ADD, t, lo, s);
    s = op_imm(IR_SHR, t, x, 4);
    x = emit_val(IR_ADD, t, x, s);
    x = op_imm(IR_AND, t, x, (int64_t)0x0f0f0f0f0f0f0f0f);
    x = op_imm(IR_MUL, t, x, (int64_t)0x0101010101010101);
    x = op_imm(IR_SHR, t, x, ir_type_size(t) * 8 - 8);
    return t == IT_I64 ? emit_conv(IR_TRUNC, IT_I64, IT_I32, x) : x;
}

/* Byte offset of the sign bit's byte in a value of floating type t. */
static int sign_byte(IrType t)
{
    return t == IT_F32 ? 3 : t == IT_F64 ? 7 : 9;
}

/* The byte holding the sign of the value in slot s, widened to i32. */
static int load_sign_byte(IrSlot *s, IrType t)
{
    int addr = slot_addr(s);
    addr = padd_const(addr, sign_byte(t));
    int b = emit_load(addr, IT_I8, 1, 0);
    return emit_conv(IR_ZEXT, IT_I8, IT_I32, b);
}

static int gen_bits(Node *n)
{
    Node *a = n->args;
    IrType t = irt(a->type);
    int x = gen_expr(a);
    switch (n->op) {
    case BI_BSWAP: {
        IrType wt = t == IT_I16 ? IT_I32 : t;
        int bytes = ir_type_size(t);
        if (t == IT_I16)
            x = emit_conv(IR_ZEXT, IT_I16, IT_I32, x);
        int r = iconst(wt, 0);
        for (int i = 0; i < bytes; i++) {
            int b = op_imm(IR_SHR, wt, x, 8 * i);
            b = op_imm(IR_AND, wt, b, 0xff);
            b = op_imm(IR_SHL, wt, b, 8 * (bytes - 1 - i));
            r = emit_val(IR_OR, wt, r, b);
        }
        return t == IT_I16 ? emit_conv(IR_TRUNC, IT_I32, IT_I16, r) : r;
    }
    case BI_CLZ: {
        /* Smear the highest set bit down, then count: zero gives the width. */
        int w = ir_type_size(t) * 8;
        for (int s = 1; s < w; s *= 2) {
            int y = op_imm(IR_SHR, t, x, s);
            x = emit_val(IR_OR, t, x, y);
        }
        int p = popcount_val(x, t);
        int c = iconst(IT_I32, w);
        return emit_val(IR_SUB, IT_I32, c, p);
    }
    case BI_CTZ: {
        /* The bits below the lowest set one; zero gives the width. */
        int neg = emit_val(IR_NEG, t, x, 0);
        int low = emit_val(IR_AND, t, x, neg);
        low = op_imm(IR_SUB, t, low, 1);
        return popcount_val(low, t);
    }
    case BI_POPCOUNT:
        return popcount_val(x, t);
    case BI_FFS: {
        /* x ^ (x - 1) has the lowest set bit and those below it. */
        int m = op_imm(IR_SUB, t, x, 1);
        m = emit_val(IR_XOR, t, x, m);
        int p = popcount_val(m, t);
        int z = iconst(t, 0);
        int nz = emit_cmp(IR_NE, t, x, z);
        return emit_val(IR_MUL, IT_I32, p, nz);
    }
    case BI_FABS:
        return emit_val(IR_FABS, t, x, 0);
    case BI_ISNAN:
        return emit_cmp(IR_FNE, t, x, x);
    case BI_ISINF: {
        int m = emit_val(IR_FABS, t, x, 0);
        int inf = fconst(t, strtold("inf", NULL));
        return emit_cmp(IR_FEQ, t, m, inf);
    }
    case BI_SIGNBIT: {
        IrSlot *s = temp_slot_for(t);
        store_temp(s, x, t);
        int b = load_sign_byte(s, t);
        return op_imm(IR_SHR, IT_I32, b, 7);
    }
    default: { /* BI_COPYSIGN: the bits of x with the sign bit of y */
        int y = gen_expr(a->next);
        IrSlot *sx = temp_slot_for(t), *sy = temp_slot_for(t);
        store_temp(sx, x, t);
        store_temp(sy, y, t);
        int bx = load_sign_byte(sx, t);
        bx = op_imm(IR_AND, IT_I32, bx, 0x7f);
        int by = load_sign_byte(sy, t);
        by = op_imm(IR_AND, IT_I32, by, 0x80);
        bx = emit_val(IR_OR, IT_I32, bx, by);
        bx = emit_conv(IR_TRUNC, IT_I32, IT_I8, bx);
        int addr = slot_addr(sx);
        addr = padd_const(addr, sign_byte(t));
        emit_store(addr, bx, IT_I8, 1, 0);
        int base = slot_addr(sx);
        return emit_load(base, t, ir_type_size(t), 0);
    }
    }
}

/* i64 0 or 1 from a comparison of i64 values. */
static int cmp64(IrOp op, int a, int b)
{
    int c = emit_cmp(op, IT_I64, a, b);
    return emit_conv(IR_ZEXT, IT_I32, IT_I64, c);
}

/* c ? x : y without a branch, for c 0 or 1 (all i64). */
static int select64(int c, int x, int y)
{
    int mask = emit_val(IR_NEG, IT_I64, c, 0);
    int d = emit_val(IR_XOR, IT_I64, x, y);
    d = emit_val(IR_AND, IT_I64, d, mask);
    return emit_val(IR_XOR, IT_I64, y, d);
}

/* neg ? -x : x (all i64, neg 0 or 1). */
static int negate_if(int x, int neg)
{
    int mask = emit_val(IR_NEG, IT_I64, neg, 0);
    int y = emit_val(IR_XOR, IT_I64, x, mask);
    return emit_val(IR_ADD, IT_I64, y, neg);
}

/* Operand v of integer type t as a sign (i64 0 or 1) and a magnitude (an
 * unsigned i64, exact even for the most negative long). */
static int sign_magnitude(int v, Type *t, int *neg)
{
    if (type_is_signed(t)) {
        int x = conv(v, t, ty_llong);
        int z = iconst(IT_I64, 0);
        *neg = cmp64(IR_SLT, x, z);
        return negate_if(x, *neg);
    }
    *neg = iconst(IT_I64, 0);
    return conv(v, t, ty_ullong);
}

/* __builtin_{add,sub,mul}_overflow(a, b, p): computes a op b with infinite
 * precision, stores it wrapped to the type of *p and returns whether it did
 * not fit. The exact result is kept as a sign and a 64-bit magnitude plus a
 * flag for a magnitude of 2^64 or more; no branch is needed. */
static int gen_overflow(Node *n)
{
    Node *an = n->args, *bn = an->next, *rn = bn->next;
    int av = gen_expr(an);
    int bv = gen_expr(bn);
    int p = gen_expr(rn);
    int sa, sb;
    int ma = sign_magnitude(av, an->type, &sa);
    int mb = sign_magnitude(bv, bn->type, &sb);
    int mag, sign, big;
    if (n->op == BI_MUL_OVERFLOW) {
        mag = emit_val(IR_MUL, IT_I64, ma, mb);
        int z = iconst(IT_I64, 0);
        int a_zero = cmp64(IR_EQ, ma, z);
        int divisor = emit_val(IR_OR, IT_I64, ma, a_zero);
        int q = emit_val(IR_UDIV, IT_I64, mag, divisor);
        int wrapped = cmp64(IR_NE, q, mb);
        int a_nonzero = op_imm(IR_XOR, IT_I64, a_zero, 1);
        big = emit_val(IR_AND, IT_I64, wrapped, a_nonzero);
        sign = emit_val(IR_XOR, IT_I64, sa, sb);
    } else {
        if (n->op == BI_SUB_OVERFLOW)
            sb = op_imm(IR_XOR, IT_I64, sb, 1);
        int same = cmp64(IR_EQ, sa, sb);
        int sum = emit_val(IR_ADD, IT_I64, ma, mb);
        int carry = cmp64(IR_ULT, sum, ma);
        int ge = cmp64(IR_UGE, ma, mb);
        int d1 = emit_val(IR_SUB, IT_I64, ma, mb);
        int d2 = emit_val(IR_SUB, IT_I64, mb, ma);
        int diff = select64(ge, d1, d2);
        int dsign = select64(ge, sa, sb);
        mag = select64(same, sum, diff);
        sign = select64(same, sa, dsign);
        big = emit_val(IR_AND, IT_I64, carry, same);
    }
    int z = iconst(IT_I64, 0);
    int nonzero = cmp64(IR_NE, mag, z);
    int neg = emit_val(IR_AND, IT_I64, sign, nonzero);
    Type *rt = rn->type->base;
    int w = (int)type_size(rt) * 8;
    int ovf;
    if (type_is_signed(rt)) {
        int lim = iconst(IT_I64, (int64_t)(((uint64_t)1 << (w - 1)) - 1));
        lim = emit_val(IR_ADD, IT_I64, lim, neg);
        ovf = cmp64(IR_UGT, mag, lim);
    } else {
        int lim = iconst(IT_I64, w == 64 ? -1 : (int64_t)(((uint64_t)1 << w) - 1));
        ovf = cmp64(IR_UGT, mag, lim);
        ovf = emit_val(IR_OR, IT_I64, ovf, neg);
    }
    ovf = emit_val(IR_OR, IT_I64, ovf, big);
    int res = negate_if(mag, neg);
    res = conv(res, ty_ullong, rt);
    emit_store(p, res, irt(rt), natural_align(rt), (rt->quals & Q_VOLATILE) != 0);
    return conv(ovf, ty_ullong, ty_bool);
}

static int gen_builtin(Node *n)
{
    switch (n->op) {
    case BI_TRAP:
        emit(IR_UNREACHABLE, IT_VOID);
        return 0;
    case BI_ADD_OVERFLOW: case BI_SUB_OVERFLOW: case BI_MUL_OVERFLOW:
        return gen_overflow(n);
    default:
        return gen_bits(n);
    }
}

static int gen_expr(Node *n)
{
    switch (n->kind) {
    case ND_NUM:
        return iconst(irt(n->type), n->ival);
    case ND_FNUM:
        return fconst(irt(n->type), n->fval);
    case ND_STR: case ND_VAR: case ND_DEREF: case ND_MEMBER: case ND_COMPOUND_LIT:
        return load_lval(n);
    case ND_ADDR:
        return gen_addr(n->lhs);
    case ND_CAST:
        return conv(gen_expr(n->lhs), n->lhs->type, n->type);
    case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_MOD: case ND_SHL: case ND_SHR:
    case ND_BITAND: case ND_BITOR: case ND_BITXOR:
        return gen_binary(n);
    case ND_EQ: case ND_NE: case ND_LT: case ND_LE: case ND_GT: case ND_GE:
        return gen_compare(n);
    case ND_LOGAND: case ND_LOGOR:
        return gen_logical(n);
    case ND_NEG: {
        int v = gen_expr(n->lhs);
        IrType it = irt(n->type);
        return emit_val(ir_type_is_float(it) ? IR_FNEG : IR_NEG, it, v, 0);
    }
    case ND_BITNOT:
        return emit_val(IR_NOT, irt(n->type), gen_expr(n->lhs), 0);
    case ND_NOT:
        return is_zero(gen_expr(n->lhs), n->lhs->type);
    case ND_COND:
        return gen_cond_expr(n);
    case ND_COMMA:
        gen_expr(n->lhs);
        return gen_expr(n->rhs);
    case ND_ASSIGN:
        return gen_assign(n);
    case ND_COMPOUND_ASSIGN:
        return gen_compound_assign(n);
    case ND_PRE_INC: case ND_PRE_DEC: case ND_POST_INC: case ND_POST_DEC:
        return gen_incdec(n);
    case ND_CALL:
        return gen_call(n);
    case ND_SIZEOF_VLA:
        if (n->lhs)
            gen_addr(n->lhs); /* the operand is evaluated (6.5.3.4p2) */
        return type_size_val(n->sizeof_type);
    case ND_STMT_EXPR:
        return gen_stmt_expr(n);
    case ND_VA_START: case ND_VA_ARG: case ND_VA_END: case ND_VA_COPY:
        return gen_va(n);
    case ND_BUILTIN:
        return gen_builtin(n);
    default:
        internal_error("cannot lower expression node %d", (int)n->kind);
    }
}

/* ---- initialization of automatic objects ---- */

/* The alignment known for `offset` bytes into an object aligned to `align`. */
static int offset_align(int align, int64_t offset, Type *t)
{
    while (align > 1 && offset % align)
        align /= 2;
    int ta = natural_align(t);
    return ta < align ? ta : align;
}

static void init_elem(int base, int align, InitElem *e)
{
    int a = padd_const(base, e->offset);
    int al = offset_align(align, e->offset, e->type);
    if (e->bitfield) {
        LVal lv = {a, e->bitfield->type, e->bitfield, al, 0};
        bf_store(&lv, gen_expr(e->expr));
        return;
    }
    if (e->expr->kind == ND_STR && e->type->kind == TY_ARRAY) {
        Node *s = e->expr;
        int64_t n = (int64_t)s->strlen * type_size(s->type->base);
        if (n > type_size(e->type))
            n = type_size(e->type); /* char s[3] = "abc": no terminator (6.7.9p14) */
        emit_memcpy(a, global_addr(string_global(s), 0), n, 1, 0);
        return;
    }
    int v = gen_expr(e->expr);
    if (is_agg(e->type))
        emit_memcpy(a, v, type_size(e->type), al, 0);
    else
        emit_store(a, v, irt(e->type), al, 0);
}

/* Zeros the object and stores the initialized elements (C11 6.7.9p10, p21). */
static void init_local(Obj *v, int addr)
{
    Type *t = v->type;
    InitElem *e = v->init_elems;
    int align = obj_align(v);
    int whole = e && !e->next && e->offset == 0 && !e->bitfield &&
                e->expr->kind != ND_STR && type_size(e->type) == type_size(t);
    if (is_agg(t) && !whole)
        emit_memset(addr, 0, type_size(t), align);
    for (; e; e = e->next)
        init_elem(addr, align, e);
}

/* ---- statements ---- */

static void collect_cases(Node *n, SwitchState *sw)
{
    if (!n)
        return;
    switch (n->kind) {
    case ND_CASE: {
        CaseBlock cb = {n, new_block()};
        vec_push(&sw->cases, cb);
        collect_cases(n->body, sw);
        break;
    }
    case ND_DEFAULT:
        sw->dflt = new_block();
        collect_cases(n->body, sw);
        break;
    case ND_BLOCK:
        for (Node *s = n->body; s; s = s->next)
            collect_cases(s, sw);
        break;
    case ND_IF:
        collect_cases(n->then, sw);
        collect_cases(n->els, sw);
        break;
    case ND_WHILE: case ND_DO: case ND_FOR: case ND_LABEL:
        collect_cases(n->body, sw);
        break;
    default:
        /* a nested switch has its own cases */
        break;
    }
}

static IrBlock *case_block(Node *n)
{
    for (size_t i = 0; i < L.sw->cases.len; i++)
        if (L.sw->cases.data[i].node == n)
            return L.sw->cases.data[i].block;
    internal_error("case label outside of its switch");
}

static int value_less(int64_t a, int64_t b, int sgn)
{
    return sgn ? a < b : (uint64_t)a < (uint64_t)b;
}

/* Jump tables for at least 4 labels covering at least a quarter of a span
 * of at most 4096 values; otherwise one comparison per label in source
 * order. The choice depends only on the case values. */
#define SWITCH_TABLE_MIN_LABELS 4
#define SWITCH_TABLE_MAX_SPAN 4096

static void switch_dispatch(int v, Type *t, SwitchState *sw, IrBlock *dflt)
{
    IrType it = irt(t);
    int sgn = type_is_signed(t);
    size_t n = sw->cases.len;
    if (n == 0) {
        emit_jmp(dflt);
        return;
    }
    int64_t min = sw->cases.data[0].node->ival, max = sw->cases.data[0].node->ival_hi;
    uint64_t count = 0;
    for (size_t i = 0; i < n; i++) {
        Node *c = sw->cases.data[i].node;
        if (value_less(c->ival, min, sgn))
            min = c->ival;
        if (value_less(max, c->ival_hi, sgn))
            max = c->ival_hi;
        uint64_t k = (uint64_t)c->ival_hi - (uint64_t)c->ival;
        count += k >= SWITCH_TABLE_MAX_SPAN ? SWITCH_TABLE_MAX_SPAN : k + 1;
    }
    uint64_t span = (uint64_t)max - (uint64_t)min;
    if (n >= SWITCH_TABLE_MIN_LABELS && span < SWITCH_TABLE_MAX_SPAN && span + 1 <= 4 * count) {
        IrSwitch *s = arena_alloc(&fn_arena, sizeof *s);
        s->lo = ir_wrap(it, min);
        s->n = (int64_t)span + 1;
        s->dflt = dflt;
        s->targets = arena_alloc(&fn_arena, sizeof(IrBlock *) * (size_t)s->n);
        for (int64_t k = 0; k < s->n; k++)
            s->targets[k] = dflt;
        for (size_t i = 0; i < n; i++) {
            Node *c = sw->cases.data[i].node;
            uint64_t lo = (uint64_t)c->ival - (uint64_t)min;
            uint64_t hi = (uint64_t)c->ival_hi - (uint64_t)min;
            for (uint64_t k = lo; k <= hi; k++)
                s->targets[k] = sw->cases.data[i].block;
        }
        IrInst *i = emit(IR_SWITCH, IT_VOID);
        i->a = v;
        i->sw = s;
        return;
    }
    for (size_t i = 0; i < n; i++) {
        Node *c = sw->cases.data[i].node;
        IrBlock *next = new_block();
        int cond;
        if (c->ival == c->ival_hi) {
            cond = emit_cmp(IR_EQ, it, v, iconst(it, c->ival));
        } else {
            int d = emit_val(IR_SUB, it, v, iconst(it, c->ival));
            cond = emit_cmp(IR_ULE, it, d, iconst(it, (int64_t)((uint64_t)c->ival_hi -
                                                                (uint64_t)c->ival)));
        }
        emit_br(cond, sw->cases.data[i].block, next);
        start_block(next);
    }
    emit_jmp(dflt);
}

static void gen_switch(Node *n)
{
    int v = gen_expr(n->cond);
    SwitchState sw = {0};
    collect_cases(n->body, &sw);
    IrBlock *end = new_block();
    switch_dispatch(v, n->cond->type, &sw, sw.dflt ? sw.dflt : end);
    SwitchState *outer_sw = L.sw;
    IrBlock *outer_brk = L.brk;
    VlaFrame *outer_brk_vla = L.brk_vla;
    L.sw = &sw;
    L.brk = end;
    L.brk_vla = L.vla;
    gen_stmt(n->body);
    L.sw = outer_sw;
    L.brk = outer_brk;
    L.brk_vla = outer_brk_vla;
    start_block(end);
    vec_free(&sw.cases);
}

typedef struct LoopSave {
    IrBlock *brk, *cont;
    VlaFrame *brk_vla, *cont_vla;
} LoopSave;

static LoopSave enter_loop(IrBlock *brk, IrBlock *cont)
{
    LoopSave s = {L.brk, L.cont, L.brk_vla, L.cont_vla};
    L.brk = brk;
    L.cont = cont;
    L.brk_vla = L.vla;
    L.cont_vla = L.vla;
    return s;
}

static void leave_loop(LoopSave s)
{
    L.brk = s.brk;
    L.cont = s.cont;
    L.brk_vla = s.brk_vla;
    L.cont_vla = s.cont_vla;
}

static LabelInfo *get_label(const char *name)
{
    LabelInfo *li = map_get(&L.labels, name, strlen(name));
    if (!li) {
        li = arena_alloc(&fn_arena, sizeof *li);
        li->block = new_block();
        map_put(&L.labels, name, strlen(name), li);
    }
    return li;
}

static void gen_goto(Node *n)
{
    LabelInfo *li = get_label(n->label);
    if (li->defined) {
        vla_unwind(L.vla, li->vla);
        emit_jmp(li->block);
        return;
    }
    if (!L.vla) {
        /* No array to release: the label cannot be in the scope of one
         * that this point is not in (6.8.6.1p1). */
        emit_jmp(li->block);
        return;
    }
    /* A forward jump out of VLA scopes: the release is emitted once the
     * label's scopes are known. */
    PendingGoto g = {new_block(), L.vla, li};
    vec_push(&L.gotos, g);
    emit_jmp(g.from);
}

static void gen_decl(Node *n)
{
    Obj *v = n->var;
    if (v->kind == OBJ_TYPEDEF) {
        eval_vla_sizes(v->type, 1);
        return;
    }
    if (v->is_static_storage)
        return; /* data of its own, emitted in source order */
    if (type_is_vm(v->type))
        eval_vla_sizes(v->type, 0);
    if (is_dynamic(v->type))
        alloc_vla(v);
    if (v->init)
        init_local(v, var_addr(v));
}

static void gen_stmt(Node *n)
{
    switch (n->kind) {
    case ND_BLOCK: {
        VlaFrame *saved = L.vla;
        for (Node *s = n->body; s; s = s->next)
            gen_stmt(s);
        vla_unwind(L.vla, saved);
        L.vla = saved;
        return;
    }
    case ND_DECL:
        gen_decl(n);
        return;
    case ND_EXPR_STMT:
        gen_expr(n->lhs);
        return;
    case ND_NULL_STMT:
        return;
    case ND_IF: {
        IrBlock *bt = new_block(), *bf = new_block(), *end = new_block();
        gen_cond(n->cond, bt, n->els ? bf : end);
        start_block(bt);
        gen_stmt(n->then);
        emit_jmp(end);
        if (n->els) {
            start_block(bf);
            gen_stmt(n->els);
            emit_jmp(end);
        }
        start_block(end);
        return;
    }
    case ND_WHILE: {
        IrBlock *cond = new_block(), *body = new_block(), *end = new_block();
        start_block(cond);
        gen_cond(n->cond, body, end);
        LoopSave s = enter_loop(end, cond);
        start_block(body);
        gen_stmt(n->body);
        emit_jmp(cond);
        leave_loop(s);
        start_block(end);
        return;
    }
    case ND_DO: {
        IrBlock *body = new_block(), *cond = new_block(), *end = new_block();
        LoopSave s = enter_loop(end, cond);
        start_block(body);
        gen_stmt(n->body);
        leave_loop(s);
        start_block(cond);
        gen_cond(n->cond, body, end);
        start_block(end);
        return;
    }
    case ND_FOR: {
        VlaFrame *saved = L.vla;
        if (n->init) {
            /* The declarations of the first clause are in scope for the
             * whole statement, so they are not a block of their own. */
            if (n->init->kind == ND_BLOCK)
                for (Node *s = n->init->body; s; s = s->next)
                    gen_stmt(s);
            else
                gen_stmt(n->init);
        }
        IrBlock *cond = new_block(), *body = new_block(), *inc = new_block(),
                *end = new_block();
        start_block(cond);
        if (n->cond)
            gen_cond(n->cond, body, end);
        else
            emit_jmp(body);
        LoopSave s = enter_loop(end, inc);
        start_block(body);
        gen_stmt(n->body);
        leave_loop(s);
        start_block(inc);
        if (n->inc)
            gen_expr(n->inc);
        emit_jmp(cond);
        start_block(end);
        vla_unwind(L.vla, saved);
        L.vla = saved;
        return;
    }
    case ND_SWITCH:
        gen_switch(n);
        return;
    case ND_CASE:
        start_block(case_block(n));
        gen_stmt(n->body);
        return;
    case ND_DEFAULT:
        start_block(L.sw->dflt);
        gen_stmt(n->body);
        return;
    case ND_BREAK:
        vla_unwind(L.vla, L.brk_vla);
        emit_jmp(L.brk);
        return;
    case ND_CONTINUE:
        vla_unwind(L.vla, L.cont_vla);
        emit_jmp(L.cont);
        return;
    case ND_GOTO:
        gen_goto(n);
        return;
    case ND_LABEL: {
        LabelInfo *li = get_label(n->label);
        start_block(li->block);
        li->vla = L.vla;
        li->defined = 1;
        gen_stmt(n->body);
        return;
    }
    case ND_RETURN: {
        int v = n->lhs ? gen_expr(n->lhs) : 0;
        IrInst *i = emit(IR_RET, IT_VOID);
        i->a = v;
        if (v && L.f->ret_mem)
            i->ctype = L.f->ret_ctype;
        return;
    }
    default:
        internal_error("cannot lower statement node %d", (int)n->kind);
    }
}

/* ---- functions ---- */

static int is_main(Obj *fn)
{
    return fn->linkage == LINK_EXTERNAL && !strcmp(fn->name, "main") &&
           fn->type->base->kind == TY_INT;
}

static void lower_function(Obj *fn)
{
    memset(&L, 0, sizeof L);
    L.fn = fn;
    IrFunc *f = ir_new_func(global_for(fn), fn);
    L.f = f;
    Type *ft = fn->type;
    Type *ret = ft->base;
    f->type = ft;
    f->variadic = ft->variadic;
    f->ret_ctype = ret;
    if (type_is_record(ret)) {
        f->ret_mem = 1;
        f->ret_type = IT_PTR;
    } else {
        f->ret_type = irt(ret);
    }
    L.cur = new_block();
    ir_place_block(f, L.cur);

    for (Obj *o = fn->locals_head; o; o = o->next_local) {
        if (o->is_static_storage)
            continue;
        if (is_dynamic(o->type))
            o->ir = ir_new_slot(f, 8, 8, o, NULL);
        else
            o->ir = ir_new_slot(f, type_size(o->type), obj_align(o), o, NULL);
    }

    /* Parameters: scalars arrive in registers and are stored to their
     * slots; aggregates are placed in their slots by the callee's
     * prologue. A K&R definition receives the promoted types (6.5.2.2p6)
     * and converts them to the declared ones. */
    f->nparams = fn->nparams;
    f->params = arena_alloc(&fn_arena, sizeof(IrParam) * (size_t)(fn->nparams ? fn->nparams : 1));
    for (int k = 0; k < fn->nparams; k++) {
        Obj *p = fn->params[k];
        IrParam *ip = &f->params[k];
        Type *pt = p->type;
        if (!p->ir)
            p->ir = ir_new_slot(f, type_size(pt), obj_align(p), p, NULL);
        ip->ctype = pt;
        if (type_is_record(pt)) {
            ip->by_mem = 1;
            ip->type = IT_PTR;
            ip->slot = p->ir;
            continue;
        }
        Type *in = ft->kr_def ? default_arg_promote(pt) : pt;
        ip->type = irt(in);
        ip->vreg = ir_new_vreg(f, ip->type);
        int v = conv(ip->vreg, in, pt);
        emit_store(slot_addr(p->ir), v, irt(pt), obj_align(p), 0);
    }
    for (int k = 0; k < fn->nparams; k++)
        if (type_is_vm(fn->params[k]->type))
            eval_vla_sizes(fn->params[k]->type, 0);

    gen_stmt(fn->body);

    if (!terminated(L.cur)) {
        /* Reaching the } of main returns 0 (C11 5.1.2.2.3); of another
         * function, an unspecified value the caller may not use. */
        int zero = is_main(fn) ? iconst(IT_I32, 0) : 0;
        IrInst *i = emit(IR_RET, IT_VOID);
        if (is_main(fn))
            i->a = zero;
    }
    for (size_t k = 0; k < L.gotos.len; k++) {
        PendingGoto *g = &L.gotos.data[k];
        start_block(g->from);
        vla_unwind(g->vla, g->label->vla);
        emit_jmp(g->label->block);
    }
    map_free(&L.labels);
    vec_free(&L.gotos);

    ir_remove_unreachable(f);
    ir_verify_func(f);
    sink->func(f, sink->ctx);
    arena_reset(&fn_arena);
}

/* ---- static data ---- */

static void put_int(unsigned char *p, int64_t size, int64_t v)
{
    for (int64_t i = 0; i < size; i++)
        p[i] = (unsigned char)((uint64_t)v >> (8 * i));
}

static void put_float(unsigned char *p, Type *t, long double x)
{
    ir_encode_float(p, irt(t), x);
}

typedef Vec(IrReloc) RelocVec;

static void data_elem(unsigned char *bytes, RelocVec *relocs, InitElem *e)
{
    unsigned char *p = bytes + e->offset;
    Node *x = e->expr;
    if (x->kind == ND_STR && e->type->kind == TY_ARRAY) {
        int64_t n = (int64_t)x->strlen * type_size(x->type->base);
        if (n > type_size(e->type))
            n = type_size(e->type);
        memcpy(p, x->str, (size_t)n);
        return;
    }
    ConstVal v;
    if (!eval_const(x, &v))
        internal_error("static initializer is not a constant");
    if (e->bitfield) {
        Member *m = e->bitfield;
        uint64_t val = (uint64_t)v.ival & low_mask(m->bit_width);
        for (int i = 0; i < m->bit_width; i++)
            if ((val >> i) & 1) {
                int bit = m->bit_offset + i;
                p[bit / 8] |= (unsigned char)(1u << (bit % 8));
            }
        return;
    }
    int64_t size = type_size(e->type);
    switch (v.kind) {
    case CONST_INT:
        if (type_is_float(e->type))
            put_float(p, e->type, type_is_signed(x->type) ? (long double)v.ival
                                                          : (long double)(uint64_t)v.ival);
        else
            put_int(p, size, v.ival);
        return;
    case CONST_FLOAT:
        if (type_is_float(e->type))
            put_float(p, e->type, v.fval);
        else
            put_int(p, size, (int64_t)v.fval);
        return;
    case CONST_ADDR: {
        IrReloc r = {e->offset, v.sym ? global_for(v.sym) : string_global(v.str), v.ival};
        vec_push(relocs, r);
        return;
    }
    }
}

static int is_const_object(Type *t)
{
    while (t->kind == TY_ARRAY) {
        if (t->quals & Q_CONST)
            return 1;
        t = t->base;
    }
    return (t->quals & Q_CONST) != 0;
}

static void lower_data(Obj *o)
{
    IrData *d = arena_alloc(&tu_arena, sizeof *d);
    d->sym = global_for(o);
    d->size = type_size(o->type);
    d->align = obj_align(o);
    Attr *sec = find_attr(o->attrs, "section");
    if (sec)
        d->section_name = sec->string;
    unsigned char *bytes = NULL;
    RelocVec relocs = {0};
    if (o->init_elems && d->size > 0) {
        bytes = arena_alloc(&tu_arena, (size_t)d->size);
        for (InitElem *e = o->init_elems; e; e = e->next)
            data_elem(bytes, &relocs, e);
        int nonzero = relocs.len > 0;
        for (int64_t i = 0; i < d->size && !nonzero; i++)
            nonzero = bytes[i] != 0;
        if (!nonzero)
            bytes = NULL;
    }
    int has_data = bytes != NULL || relocs.len > 0;
    if (has_data && !bytes)
        bytes = arena_alloc(&tu_arena, (size_t)d->size);
    d->bytes = bytes;
    if (relocs.len) {
        d->relocs = arena_alloc(&tu_arena, sizeof(IrReloc) * relocs.len);
        memcpy(d->relocs, relocs.data, sizeof(IrReloc) * relocs.len);
        d->nrelocs = (int)relocs.len;
    }
    vec_free(&relocs);
    if (o->is_thread_local)
        d->section = has_data ? SEC_TDATA : SEC_TBSS;
    else if (!has_data)
        d->section = SEC_BSS;
    else if (is_const_object(o->type) && !d->nrelocs)
        d->section = SEC_RODATA;
    else
        d->section = SEC_DATA;
    ir_verify_data(d);
    sink->data(d, sink->ctx);
}

/* ---- translation unit ---- */

void lower_program(Program *prog, const IrSink *s)
{
    sink = s;
    /* The target of __attribute__((alias("x"))) is used even if no C
     * expression names it. */
    for (size_t i = 0; i < prog->objs.len; i++) {
        Attr *a = find_attr(prog->objs.data[i]->attrs, "alias");
        if (!a || !a->string)
            continue;
        for (size_t j = 0; j < prog->objs.len; j++) {
            Obj *t = prog->objs.data[j];
            const char *name = t->asm_name ? t->asm_name : t->name;
            if (t->kind == OBJ_FUNC && name && !t->is_local && !strcmp(name, a->string))
                t->is_used = 1;
        }
    }
    /* Names of block-scope statics and compound literals follow the order
     * of the source, not the order of first use. */
    for (size_t i = 0; i < prog->objs.len; i++) {
        Obj *o = prog->objs.data[i];
        if (o->kind == OBJ_VAR || o->kind == OBJ_FUNC)
            global_for(o);
    }
    for (size_t i = 0; i < prog->objs.len; i++) {
        Obj *o = prog->objs.data[i];
        if (o->kind == OBJ_FUNC) {
            if (func_is_emitted(o))
                lower_function(o);
        } else if (o->kind == OBJ_VAR && o->is_static_storage &&
                   (o->is_defined || o->is_local || !o->name)) {
            lower_data(o);
        }
        flush_strings();
    }
    map_free(&str_pool);
    vec_free(&pending);
}
