/* Parameter passing of the System V AMD64 ABI (version 1.0, section 3.2.3;
 * vault/CONTRACT.md, section 2.7): classification of arguments and results
 * and their registers or stack offsets.
 *
 * Scalars are complete here: integers and pointers are INTEGER, float and
 * double SSE, long double X87 (always on the stack). Structures and unions
 * by value are classified by abi_classify_record, which is the entry point
 * of the next mini sprint (eightbyte classification, MEMORY, the hidden
 * result pointer in %rdi). */
#include "mir.h"

const MReg abi_int_arg_regs[6] = {R_RDI, R_RSI, R_RDX, R_RCX, R_R8, R_R9};

#define NUM_SSE_ARG_REGS 8

static AbiClass abi_classify_record(Type *t)
{
    internal_error("passing a value of type '%s' is not implemented yet "
                   "(structures and unions by value)",
                   type_str(t));
}

AbiClass abi_classify(Type *t)
{
    switch (t->kind) {
    case TY_VOID:
        return AC_NONE;
    case TY_FLOAT: case TY_DOUBLE:
        return AC_SSE;
    case TY_LDOUBLE:
        return AC_X87;
    case TY_STRUCT: case TY_UNION:
        return abi_classify_record(t);
    default:
        return AC_INTEGER;
    }
}

static AbiClass class_of_ir(IrType t)
{
    switch (t) {
    case IT_VOID: return AC_NONE;
    case IT_F32: case IT_F64: return AC_SSE;
    case IT_F80: return AC_X87;
    default: return AC_INTEGER;
    }
}

typedef struct Placer {
    int next_int;
    int next_sse;
    int64_t stack;
} Placer;

static void place_one(Placer *p, AbiClass cls, AbiLoc *loc, int64_t size, int align)
{
    loc->cls = cls;
    loc->reg = -1;
    loc->stack_off = -1;
    if (cls == AC_INTEGER && p->next_int < 6) {
        loc->reg = abi_int_arg_regs[p->next_int++];
        return;
    }
    if (cls == AC_SSE && p->next_sse < NUM_SSE_ARG_REGS) {
        loc->reg = p->next_sse++; /* xmm number */
        return;
    }
    if (align > 8)
        p->stack = (p->stack + align - 1) / align * align;
    loc->stack_off = p->stack;
    p->stack += (size + 7) / 8 * 8;
}

static AbiLoc result_loc(Type *ret, IrType it)
{
    AbiLoc r = {AC_NONE, -1, -1};
    if (type_is_record(ret))
        r.cls = abi_classify_record(ret);
    else
        r.cls = class_of_ir(it);
    if (r.cls == AC_INTEGER)
        r.reg = R_RAX;
    else if (r.cls == AC_SSE)
        r.reg = 0;
    return r;
}

static void place_scalar(Placer *p, IrType t, AbiLoc *loc)
{
    AbiClass cls = class_of_ir(t);
    int64_t size = cls == AC_X87 ? 16 : 8;
    place_one(p, cls, loc, size, cls == AC_X87 ? 16 : 8);
}

void abi_place_call(IrCall *c, IrType ret, AbiCall *out)
{
    Placer p = {0, 0, 0};
    out->ret = result_loc(c->fn_type->base, ret);
    out->args = arena_alloc(&fn_arena, sizeof(AbiLoc) * (size_t)(c->nargs ? c->nargs : 1));
    for (int k = 0; k < c->nargs; k++) {
        IrArg *a = &c->args[k];
        if (a->by_mem)
            abi_classify_record(a->ctype);
        place_scalar(&p, a->type, &out->args[k]);
    }
    out->stack_bytes = (p.stack + 7) / 8 * 8;
    out->nsse = p.next_sse;
}

void abi_place_params(IrFunc *f, AbiCall *out)
{
    Placer p = {0, 0, 0};
    if (f->ret_mem)
        out->ret.cls = abi_classify_record(f->ret_ctype);
    else
        out->ret = result_loc(f->ret_ctype, f->ret_type);
    out->args = arena_alloc(&fn_arena, sizeof(AbiLoc) * (size_t)(f->nparams ? f->nparams : 1));
    for (int k = 0; k < f->nparams; k++) {
        IrParam *ip = &f->params[k];
        if (ip->by_mem)
            abi_classify_record(ip->ctype);
        place_scalar(&p, ip->type, &out->args[k]);
    }
    out->stack_bytes = (p.stack + 7) / 8 * 8;
    out->nsse = p.next_sse;
}
