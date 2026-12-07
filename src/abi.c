/* Parameter passing of the System V AMD64 ABI (vault/RESEARCH.md fixes the
 * revision; section 3.2.3 "Parameter Passing"; vault/CONTRACT.md, section
 * 2.7): classification of arguments and results and their registers or
 * stack offsets.
 *
 * Every value is split into eightbytes. Each field of a record (members of
 * nested records and elements of arrays included) gives its class to the
 * eightbytes it covers, and the classes of an eightbyte are merged by the
 * rules of the ABI; the post-merger cleanup then decides between registers
 * and memory. Records larger than two eightbytes, records with a field at
 * an offset that is not a multiple of its alignment, and any long double
 * that shares its eightbytes with something else go in memory. A record
 * that is exactly a long double (X87 then X87UP) is returned in %st(0) and
 * passed in memory, like the scalar.
 *
 * Choices where the ABI text leaves room (hypothesis: they match gcc,
 * the compiler of section 2.7, and tests/driver/abi_interop.sh checks
 * them): a bit-field without a name but with a width classifies its bits
 * as INTEGER like a named one, and a zero-width one classifies nothing; an
 * eightbyte that holds only padding is NO_CLASS and takes no register; a
 * record with no eightbyte of any class is not passed at all. Stack
 * arguments are aligned to 8 bytes, or to 16 for values aligned to 16 or
 * more. */
#include "mir.h"

const MReg abi_int_arg_regs[6] = {R_RDI, R_RSI, R_RDX, R_RCX, R_R8, R_R9};

#define NUM_SSE_ARG_REGS 8

/* ---- classification ---- */

static AbiClass merge(AbiClass a, AbiClass b)
{
    if (a == b)
        return a;
    if (a == AC_NONE)
        return b;
    if (b == AC_NONE)
        return a;
    if (a == AC_MEMORY || b == AC_MEMORY)
        return AC_MEMORY;
    if (a == AC_INTEGER || b == AC_INTEGER)
        return AC_INTEGER;
    if (a == AC_X87 || a == AC_X87UP || b == AC_X87 || b == AC_X87UP)
        return AC_MEMORY;
    return AC_SSE;
}

static void give(AbiClass eb[2], int64_t off, AbiClass c)
{
    int k = (int)(off / 8);
    if (k < 2)
        eb[k] = merge(eb[k], c);
}

/* Merges the classes of a value of type `t` at byte `off` of the value
 * being classified (whose size is at most 16) into eb; sets *memory for an
 * unaligned field. */
static void classify_at(Type *t, int64_t off, AbiClass eb[2], int *memory)
{
    switch (t->kind) {
    case TY_VOID:
        return;
    case TY_FLOAT: case TY_DOUBLE:
        give(eb, off, AC_SSE);
        return;
    case TY_LDOUBLE:
        give(eb, off, AC_X87);
        give(eb, off + 8, AC_X87UP);
        return;
    case TY_ARRAY: {
        if (t->len <= 0)
            return; /* flexible or zero-length: no storage */
        int64_t es = type_size(t->base);
        for (int64_t i = 0; i < t->len && !*memory; i++)
            classify_at(t->base, off + i * es, eb, memory);
        return;
    }
    case TY_STRUCT: case TY_UNION:
        for (Member *m = t->rec->members; m && !*memory; m = m->next) {
            if (m->is_bitfield) {
                if (m->bit_width == 0)
                    continue;
                int64_t first = (off + m->offset) * 8 + m->bit_offset;
                int64_t last = first + m->bit_width - 1;
                for (int64_t k = first / 64; k <= last / 64; k++)
                    give(eb, k * 8, AC_INTEGER);
                continue;
            }
            int64_t moff = off + m->offset;
            int a = type_align(m->type);
            if (a > 1 && moff % a) {
                *memory = 1;
                return;
            }
            classify_at(m->type, moff, eb, memory);
        }
        return;
    default:
        /* integers, enumerations, _Bool and pointers */
        give(eb, off, AC_INTEGER);
        return;
    }
}

AbiClass abi_classify(Type *t, AbiClass eb[2], int *neb)
{
    eb[0] = eb[1] = AC_NONE;
    *neb = 0;
    switch (t->kind) {
    case TY_VOID:
        return AC_NONE;
    case TY_LDOUBLE:
        eb[0] = AC_X87;
        eb[1] = AC_X87UP;
        *neb = 2;
        return AC_X87;
    case TY_STRUCT: case TY_UNION:
        break;
    case TY_FLOAT: case TY_DOUBLE:
        eb[0] = AC_SSE;
        *neb = 1;
        return AC_REGS;
    default:
        eb[0] = AC_INTEGER;
        *neb = 1;
        return AC_REGS;
    }
    int64_t size = type_size(t);
    if (size > 16)
        return AC_MEMORY;
    if (size <= 0)
        return AC_NONE;
    int memory = 0;
    classify_at(t, 0, eb, &memory);
    if (memory)
        return AC_MEMORY;
    *neb = (int)((size + 7) / 8);
    /* post-merger cleanup */
    for (int k = 0; k < *neb; k++)
        if (eb[k] == AC_MEMORY)
            return AC_MEMORY;
    if (eb[0] == AC_X87UP || (*neb == 2 && eb[1] == AC_X87UP && eb[0] != AC_X87))
        return AC_MEMORY;
    if (eb[0] == AC_X87 || eb[1] == AC_X87)
        return *neb == 2 && eb[0] == AC_X87 && eb[1] == AC_X87UP ? AC_X87 : AC_MEMORY;
    int any = 0;
    for (int k = 0; k < *neb; k++)
        any |= eb[k] != AC_NONE;
    return any ? AC_REGS : AC_NONE;
}

/* ---- placement ---- */

typedef struct Placer {
    int next_int;
    int next_sse;
    int64_t stack;
} Placer;

static int64_t round_up(int64_t v, int64_t a)
{
    return (v + a - 1) / a * a;
}

/* Places a value classified as `kind` with eightbytes eb. A value that
 * would need more registers of a kind than remain goes whole on the stack
 * and leaves the registers to the arguments that follow (ABI 3.2.3). */
static void place(Placer *p, AbiClass kind, AbiClass eb[2], int neb, int64_t size, int align,
                  AbiLoc *loc)
{
    loc->cls = kind;
    loc->nparts = 0;
    loc->on_stack = 0;
    loc->stack_off = -1;
    loc->size = size;
    loc->align = align;
    if (kind == AC_NONE)
        return;
    if (kind == AC_REGS) {
        int ni = 0, ns = 0;
        for (int k = 0; k < neb; k++) {
            ni += eb[k] == AC_INTEGER;
            ns += eb[k] == AC_SSE;
        }
        if (p->next_int + ni <= 6 && p->next_sse + ns <= NUM_SSE_ARG_REGS) {
            for (int k = 0; k < neb; k++) {
                if (eb[k] == AC_NONE)
                    continue;
                AbiPart *part = &loc->parts[loc->nparts++];
                part->cls = eb[k];
                part->reg = eb[k] == AC_INTEGER ? (int)abi_int_arg_regs[p->next_int++]
                                                : R_XMM0 + p->next_sse++;
                part->offset = 8 * k;
                part->size = (int)(size - 8 * k < 8 ? size - 8 * k : 8);
            }
            return;
        }
    }
    int a = align > 8 ? 16 : 8;
    p->stack = round_up(p->stack, a);
    loc->on_stack = 1;
    loc->stack_off = p->stack;
    p->stack += round_up(size, 8);
}

/* A scalar by its IR type: what the caller actually passes (K&R
 * definitions receive promoted types). */
static void place_scalar(Placer *p, IrType t, AbiLoc *loc)
{
    AbiClass eb[2] = {AC_NONE, AC_NONE};
    if (t == IT_F80) {
        eb[0] = AC_X87;
        eb[1] = AC_X87UP;
        place(p, AC_X87, eb, 2, 16, 16, loc);
        return;
    }
    eb[0] = ir_type_is_float(t) ? AC_SSE : AC_INTEGER;
    place(p, AC_REGS, eb, 1, ir_type_size(t), ir_type_size(t), loc);
}

static void place_record(Placer *p, Type *t, AbiLoc *loc)
{
    AbiClass eb[2];
    int neb;
    AbiClass kind = abi_classify(t, eb, &neb);
    if (kind == AC_X87)
        kind = AC_MEMORY; /* X87 arguments go in memory */
    int align = type_align(t);
    place(p, kind, eb, neb, type_size(t), align > 0 ? align : 1, loc);
}

/* The result: INTEGER eightbytes in %rax then %rdx, SSE ones in %xmm0 then
 * %xmm1, X87 in %st(0), MEMORY through the hidden pointer. */
static void place_result(Type *ret, IrType it, AbiLoc *loc)
{
    AbiClass eb[2] = {AC_NONE, AC_NONE};
    int neb = 0;
    AbiClass kind;
    int64_t size;
    if (type_is_record(ret)) {
        kind = abi_classify(ret, eb, &neb);
        size = type_size(ret);
    } else if (it == IT_VOID) {
        kind = AC_NONE;
        size = 0;
    } else if (it == IT_F80) {
        kind = AC_X87;
        size = 16;
    } else {
        kind = AC_REGS;
        eb[0] = ir_type_is_float(it) ? AC_SSE : AC_INTEGER;
        neb = 1;
        size = ir_type_size(it);
    }
    loc->cls = kind;
    loc->nparts = 0;
    loc->on_stack = 0;
    loc->stack_off = -1;
    loc->size = size;
    loc->align = 1;
    if (kind != AC_REGS)
        return;
    static const int int_regs[2] = {R_RAX, R_RDX};
    int ni = 0, ns = 0;
    for (int k = 0; k < neb; k++) {
        if (eb[k] == AC_NONE)
            continue;
        AbiPart *part = &loc->parts[loc->nparts++];
        part->cls = eb[k];
        part->reg = eb[k] == AC_INTEGER ? int_regs[ni++] : R_XMM0 + ns++;
        part->offset = 8 * k;
        part->size = (int)(size - 8 * k < 8 ? size - 8 * k : 8);
    }
}

void abi_place_call(IrCall *c, IrType ret, AbiCall *out)
{
    Placer p = {0, 0, 0};
    place_result(c->ret_mem ? c->ret_ctype : c->fn_type->base, ret, &out->ret);
    if (out->ret.cls == AC_MEMORY)
        p.next_int = 1; /* the hidden pointer takes %rdi */
    out->args = arena_alloc(&fn_arena, sizeof(AbiLoc) * (size_t)(c->nargs ? c->nargs : 1));
    for (int k = 0; k < c->nargs; k++) {
        IrArg *a = &c->args[k];
        if (a->by_mem)
            place_record(&p, a->ctype, &out->args[k]);
        else
            place_scalar(&p, a->type, &out->args[k]);
    }
    out->stack_bytes = round_up(p.stack, 8);
    out->nint = p.next_int;
    out->nsse = p.next_sse;
}

void abi_place_params(IrFunc *f, AbiCall *out)
{
    Placer p = {0, 0, 0};
    place_result(f->ret_ctype, f->ret_mem ? IT_VOID : f->ret_type, &out->ret);
    if (out->ret.cls == AC_MEMORY)
        p.next_int = 1;
    out->args = arena_alloc(&fn_arena, sizeof(AbiLoc) * (size_t)(f->nparams ? f->nparams : 1));
    for (int k = 0; k < f->nparams; k++) {
        IrParam *ip = &f->params[k];
        if (ip->by_mem)
            place_record(&p, ip->ctype, &out->args[k]);
        else
            place_scalar(&p, ip->type, &out->args[k]);
    }
    out->stack_bytes = round_up(p.stack, 8);
    out->nint = p.next_int;
    out->nsse = p.next_sse;
}
