/* IR construction helpers, the textual printer and the structural verifier
 * (vault/CONTRACT.md, section 4.2). */
#include "ir.h"

#include <string.h>

/* ---- symbols ---- */

int ir_has_local_alias(IrGlobal *g)
{
    return g->obj && g->is_defined && !g->is_func && !g->is_local && !g->is_tls &&
           !g->is_weak && !g->is_alias && g->name[0] != '.';
}

const char *ir_local_alias(IrGlobal *g)
{
    if (!g->local_alias) {
        char *s = format(".Llocal.%s", g->name);
        g->local_alias = intern_cstr(s);
        free(s);
    }
    return g->local_alias;
}

/* ---- types and operators ---- */

int ir_type_size(IrType t)
{
    switch (t) {
    case IT_VOID: return 0;
    case IT_I8: return 1;
    case IT_I16: return 2;
    case IT_I32: case IT_F32: return 4;
    case IT_I64: case IT_PTR: case IT_F64: return 8;
    case IT_F80: return 16;
    }
    UNREACHABLE();
}

int ir_type_is_int(IrType t)
{
    return t == IT_I8 || t == IT_I16 || t == IT_I32 || t == IT_I64;
}

int ir_type_is_float(IrType t)
{
    return t == IT_F32 || t == IT_F64 || t == IT_F80;
}

const char *ir_type_name(IrType t)
{
    static const char *const names[] = {"void", "i8", "i16", "i32", "i64", "ptr",
                                        "f32", "f64", "f80"};
    return names[t];
}

static const char *const op_names[IR_NUM_OPS] = {
    [IR_CONST] = "const", [IR_FCONST] = "fconst", [IR_SLOT_ADDR] = "slotaddr",
    [IR_GLOBAL_ADDR] = "globaladdr", [IR_COPY] = "copy",
    [IR_ADD] = "add", [IR_SUB] = "sub", [IR_MUL] = "mul", [IR_SDIV] = "sdiv",
    [IR_UDIV] = "udiv", [IR_SREM] = "srem", [IR_UREM] = "urem", [IR_AND] = "and",
    [IR_OR] = "or", [IR_XOR] = "xor", [IR_SHL] = "shl", [IR_SAR] = "sar", [IR_SHR] = "shr",
    [IR_NEG] = "neg", [IR_NOT] = "not", [IR_PADD] = "padd",
    [IR_FADD] = "fadd", [IR_FSUB] = "fsub", [IR_FMUL] = "fmul", [IR_FDIV] = "fdiv",
    [IR_FNEG] = "fneg", [IR_FABS] = "fabs",
    [IR_EQ] = "eq", [IR_NE] = "ne", [IR_SLT] = "slt", [IR_SLE] = "sle", [IR_SGT] = "sgt",
    [IR_SGE] = "sge", [IR_ULT] = "ult", [IR_ULE] = "ule", [IR_UGT] = "ugt", [IR_UGE] = "uge",
    [IR_FEQ] = "feq", [IR_FNE] = "fne", [IR_FLT] = "flt", [IR_FLE] = "fle", [IR_FGT] = "fgt",
    [IR_FGE] = "fge",
    [IR_SEXT] = "sext", [IR_ZEXT] = "zext", [IR_TRUNC] = "trunc", [IR_PTOI] = "ptoi",
    [IR_ITOP] = "itop", [IR_SITOF] = "sitof", [IR_UITOF] = "uitof", [IR_FTOSI] = "ftosi",
    [IR_FTOUI] = "ftoui", [IR_FEXT] = "fext", [IR_FTRUNC] = "ftrunc",
    [IR_LOAD] = "load", [IR_STORE] = "store", [IR_MEMCPY] = "memcpy", [IR_MEMSET] = "memset",
    [IR_CALL] = "call", [IR_VA_START] = "va_start", [IR_VA_ARG] = "va_arg",
    [IR_VA_COPY] = "va_copy", [IR_ALLOCA] = "alloca", [IR_SP_SAVE] = "spsave",
    [IR_SP_RESTORE] = "sprestore", [IR_PHI] = "phi",
    [IR_JMP] = "jmp", [IR_BR] = "br", [IR_SWITCH] = "switch", [IR_RET] = "ret",
    [IR_UNREACHABLE] = "unreachable",
};

const char *ir_op_name(IrOp op)
{
    return op < IR_NUM_OPS && op_names[op] ? op_names[op] : "?";
}

int ir_is_terminator(IrOp op)
{
    return op == IR_JMP || op == IR_BR || op == IR_SWITCH || op == IR_RET ||
           op == IR_UNREACHABLE;
}

static int is_binary_int(IrOp op)
{
    return op >= IR_ADD && op <= IR_SHR;
}

static int is_binary_float(IrOp op)
{
    return op >= IR_FADD && op <= IR_FDIV;
}

static int is_int_compare(IrOp op)
{
    return op >= IR_EQ && op <= IR_UGE;
}

static int is_float_compare(IrOp op)
{
    return op >= IR_FEQ && op <= IR_FGE;
}

static int is_conversion(IrOp op)
{
    return op >= IR_SEXT && op <= IR_FTRUNC;
}

int64_t ir_wrap(IrType t, int64_t v)
{
    switch (t) {
    case IT_I8: return (int8_t)(uint8_t)v;
    case IT_I16: return (int16_t)(uint16_t)v;
    case IT_I32: return (int32_t)(uint32_t)v;
    default: return v;
    }
}

static void put_bytes(unsigned char *p, int n, uint64_t v)
{
    for (int i = 0; i < n; i++)
        p[i] = (unsigned char)(v >> (8 * i));
}

void ir_encode_float(unsigned char *p, IrType t, long double x)
{
    if (t == IT_F32) {
        float v = (float)x;
        memcpy(p, &v, 4);
        return;
    }
    if (t == IT_F64) {
        double v = (double)x;
        memcpy(p, &v, 8);
        return;
    }
    uint64_t mant = 0;
    int exp = 0;
    int sign = x < 0 || (x == 0 && 1 / x < 0);
    if (x != x) {
        exp = 0x7fff;
        mant = (uint64_t)3 << 62; /* quiet NaN */
        sign = 0;
    } else if (x != 0 && x * 0.5L == x) {
        exp = 0x7fff;
        mant = (uint64_t)1 << 63; /* infinity */
    } else if (x != 0) {
        long double m = sign ? -x : x;
        int e = 0;
        while (m >= 2) {
            m *= 0.5L;
            e++;
        }
        while (m < 1 && e > -16382) {
            m *= 2;
            e--;
        }
        /* m is in [1, 2), or below 1 for a denormal (e == -16382) */
        for (int i = 0; i < 63; i++)
            m *= 2;
        mant = (uint64_t)m;
        exp = m >= 0x1p63L ? e + 16383 : 0;
    }
    put_bytes(p, 8, mant);
    put_bytes(p + 8, 2, (uint64_t)(exp | (sign ? 0x8000 : 0)));
}

/* ---- construction ---- */

IrFunc *ir_new_func(IrGlobal *sym, Obj *obj)
{
    IrFunc *f = arena_alloc(&fn_arena, sizeof *f);
    f->sym = sym;
    f->obj = obj;
    f->vreg_cap = 64;
    f->vreg_types = arena_alloc(&fn_arena, sizeof(IrType) * (size_t)f->vreg_cap);
    f->nvregs = 1; /* vreg 0 means "no register" */
    return f;
}

int ir_new_vreg(IrFunc *f, IrType t)
{
    if (f->nvregs == f->vreg_cap) {
        int cap = f->vreg_cap * 2;
        IrType *nt = arena_alloc(&fn_arena, sizeof(IrType) * (size_t)cap);
        memcpy(nt, f->vreg_types, sizeof(IrType) * (size_t)f->nvregs);
        f->vreg_types = nt;
        f->vreg_cap = cap;
    }
    f->vreg_types[f->nvregs] = t;
    return f->nvregs++;
}

IrSlot *ir_new_slot(IrFunc *f, int64_t size, int align, Obj *var, const char *note)
{
    IrSlot *s = arena_alloc(&fn_arena, sizeof *s);
    s->id = f->nslots++;
    s->size = size;
    s->align = align > 0 ? align : 1;
    s->var = var;
    s->note = note;
    if (f->slots_tail)
        f->slots_tail->next = s;
    else
        f->slots = s;
    f->slots_tail = s;
    return s;
}

IrBlock *ir_new_block(IrFunc *f)
{
    (void)f;
    IrBlock *b = arena_alloc(&fn_arena, sizeof *b);
    b->id = -1;
    return b;
}

void ir_place_block(IrFunc *f, IrBlock *b)
{
    if (b->placed)
        internal_error("IR block placed twice");
    b->placed = 1;
    b->id = f->nblocks++;
    if (f->blocks_tail)
        f->blocks_tail->next = b;
    else
        f->blocks = b;
    f->blocks_tail = b;
    if (!f->entry)
        f->entry = b;
}

IrInst *ir_new_inst(IrOp op, IrType type)
{
    IrInst *i = arena_alloc(&fn_arena, sizeof *i);
    i->op = op;
    i->type = type;
    return i;
}

void ir_append(IrBlock *b, IrInst *i)
{
    i->prev = b->last;
    i->next = NULL;
    if (b->last)
        b->last->next = i;
    else
        b->first = i;
    b->last = i;
}

int ir_successors(IrBlock *b, IrBlock **out, int max)
{
    IrInst *t = b->last;
    int n = 0;
    if (!t)
        return 0;
    switch (t->op) {
    case IR_JMP:
        if (n < max)
            out[n] = t->target;
        return 1;
    case IR_BR:
        if (max > 0)
            out[0] = t->target;
        if (max > 1)
            out[1] = t->target2;
        return 2;
    case IR_SWITCH:
        for (int64_t k = 0; k < t->sw->n; k++, n++)
            if (n < max)
                out[n] = t->sw->targets[k];
        if (n < max)
            out[n] = t->sw->dflt;
        return n + 1;
    default:
        return 0;
    }
}

static void mark_reachable(IrBlock *entry)
{
    /* Iterative depth-first search with an explicit stack. */
    Vec(IrBlock *) stack = {0};
    entry->mark = 1;
    vec_push(&stack, entry);
    while (stack.len) {
        IrBlock *b = vec_pop(&stack);
        IrInst *t = b->last;
        if (!t)
            continue;
        IrBlock *two[2];
        if (t->op == IR_SWITCH) {
            for (int64_t k = 0; k <= t->sw->n; k++) {
                IrBlock *s = k < t->sw->n ? t->sw->targets[k] : t->sw->dflt;
                if (!s->mark) {
                    s->mark = 1;
                    vec_push(&stack, s);
                }
            }
            continue;
        }
        int n = ir_successors(b, two, 2);
        for (int k = 0; k < n; k++) {
            if (!two[k]->mark) {
                two[k]->mark = 1;
                vec_push(&stack, two[k]);
            }
        }
    }
    vec_free(&stack);
}

void ir_remove_unreachable(IrFunc *f)
{
    if (!f->entry)
        return;
    for (IrBlock *b = f->blocks; b; b = b->next)
        b->mark = 0;
    mark_reachable(f->entry);
    IrBlock head = {0};
    IrBlock *tail = &head;
    int id = 0;
    for (IrBlock *b = f->blocks; b; b = b->next) {
        if (!b->mark)
            continue;
        b->id = id++;
        tail->next = b;
        tail = b;
    }
    tail->next = NULL;
    f->blocks = head.next;
    f->blocks_tail = tail;
    f->nblocks = id;
    for (IrBlock *b = f->blocks; b; b = b->next)
        b->mark = 0;
}

void ir_map_uses(IrInst *i, void (*fn)(int *use, void *ctx), void *ctx)
{
    if (i->a)
        fn(&i->a, ctx);
    if (i->b)
        fn(&i->b, ctx);
    if (i->op == IR_CALL && i->call) {
        IrCall *c = i->call;
        if (!c->sym && c->callee)
            fn(&c->callee, ctx);
        for (int k = 0; k < c->nargs; k++)
            if (c->args[k].val)
                fn(&c->args[k].val, ctx);
        if (c->ret_mem)
            fn(&c->ret_mem, ctx);
    }
    if (i->op == IR_PHI && i->phi)
        for (int k = 0; k < i->phi->n; k++)
            if (i->phi->vals[k])
                fn(&i->phi->vals[k], ctx);
}

int ir_returns_twice(const char *name)
{
    static const char *const names[] = {"setjmp", "sigsetjmp", "savectx", "vfork", "getcontext"};
    while (*name == '_')
        name++;
    for (size_t k = 0; k < sizeof names / sizeof names[0]; k++)
        if (strcmp(name, names[k]) == 0)
            return 1;
    return 0;
}

int ir_calls_returns_twice(IrFunc *f)
{
    for (IrBlock *b = f->blocks; b; b = b->next)
        for (IrInst *i = b->first; i; i = i->next)
            if (i->op == IR_CALL && i->call->sym && ir_returns_twice(i->call->sym->name))
                return 1;
    return 0;
}

/* ---- printer ---- */

static void print_vreg(FILE *out, IrFunc *f, int v)
{
    if (v > 0 && v < f->nvregs)
        fprintf(out, "%%%d", v);
    else
        fprintf(out, "%%?%d", v);
}

static void print_block_ref(FILE *out, IrBlock *b)
{
    fprintf(out, ".b%d", b ? b->id : -1);
}

static void print_mem_attrs(FILE *out, IrInst *i)
{
    fprintf(out, " align %d", i->align);
    if (i->vol)
        fprintf(out, " volatile");
}

static void print_ctype(FILE *out, Type *t)
{
    StrBuf sb = {0};
    type_print(&sb, t);
    fprintf(out, "%s", sb_cstr(&sb));
    sb_free(&sb);
}

/* Floating constants print as hexadecimal of the value's own precision, so
 * the text is exact and the same on every host. */
static void print_float(FILE *out, IrType t, long double v)
{
    if (t == IT_F32)
        fprintf(out, "%a", (double)(float)v);
    else if (t == IT_F64)
        fprintf(out, "%a", (double)v);
    else
        fprintf(out, "%La", v);
}

static void print_inst(FILE *out, IrFunc *f, IrInst *i)
{
    fprintf(out, "  ");
    if (i->dst) {
        print_vreg(out, f, i->dst);
        fprintf(out, ":%s = ", ir_type_name(f->vreg_types[i->dst]));
    }
    fprintf(out, "%s", ir_op_name(i->op));
    switch (i->op) {
    case IR_CONST:
        fprintf(out, " %lld", (long long)i->imm);
        break;
    case IR_FCONST:
        fputc(' ', out);
        print_float(out, i->type, i->fimm);
        break;
    case IR_SLOT_ADDR:
        fprintf(out, " $%d", i->slot->id);
        break;
    case IR_GLOBAL_ADDR:
        fprintf(out, " @%s", i->sym->name);
        if (i->imm)
            fprintf(out, "%+lld", (long long)i->imm);
        if (i->sym->is_tls)
            fprintf(out, " tls");
        break;
    case IR_LOAD:
        fprintf(out, ".%s [", ir_type_name(i->type));
        print_vreg(out, f, i->a);
        fputc(']', out);
        print_mem_attrs(out, i);
        break;
    case IR_STORE:
        fprintf(out, ".%s [", ir_type_name(i->type));
        print_vreg(out, f, i->a);
        fprintf(out, "], ");
        print_vreg(out, f, i->b);
        print_mem_attrs(out, i);
        break;
    case IR_MEMCPY:
        fputc(' ', out);
        print_vreg(out, f, i->a);
        fprintf(out, ", ");
        print_vreg(out, f, i->b);
        fprintf(out, ", %lld", (long long)i->imm);
        print_mem_attrs(out, i);
        break;
    case IR_MEMSET:
        fputc(' ', out);
        print_vreg(out, f, i->a);
        fprintf(out, ", %lld, %lld", (long long)i->imm2, (long long)i->imm);
        print_mem_attrs(out, i);
        break;
    case IR_CALL: {
        IrCall *c = i->call;
        fputc(' ', out);
        if (c->sym)
            fprintf(out, "@%s", c->sym->name);
        else
            print_vreg(out, f, c->callee);
        fputc('(', out);
        for (int k = 0; k < c->nargs; k++) {
            if (k)
                fprintf(out, ", ");
            if (k == c->nfixed && c->variadic)
                fprintf(out, "... ");
            print_vreg(out, f, c->args[k].val);
            if (c->args[k].by_mem) {
                fprintf(out, ":mem ");
                print_ctype(out, c->args[k].ctype);
            } else {
                fprintf(out, ":%s", ir_type_name(c->args[k].type));
            }
        }
        fputc(')', out);
        if (c->variadic)
            fprintf(out, " variadic");
        if (c->ret_mem) {
            fprintf(out, " -> mem ");
            print_vreg(out, f, c->ret_mem);
        }
        break;
    }
    case IR_VA_ARG:
        fputc(' ', out);
        print_vreg(out, f, i->a);
        fprintf(out, ", ");
        print_ctype(out, i->ctype);
        if (i->b) {
            fprintf(out, " -> ");
            print_vreg(out, f, i->b);
        }
        break;
    case IR_ALLOCA:
        fputc(' ', out);
        print_vreg(out, f, i->a);
        fprintf(out, ", align %lld", (long long)i->imm);
        break;
    case IR_PHI:
        for (int k = 0; k < i->phi->n; k++) {
            fprintf(out, "%s[", k ? ", " : " ");
            print_block_ref(out, i->phi->preds[k]);
            fprintf(out, ": ");
            print_vreg(out, f, i->phi->vals[k]);
            fputc(']', out);
        }
        break;
    case IR_JMP:
        fputc(' ', out);
        print_block_ref(out, i->target);
        break;
    case IR_BR:
        fputc(' ', out);
        print_vreg(out, f, i->a);
        fprintf(out, ", ");
        print_block_ref(out, i->target);
        fprintf(out, ", ");
        print_block_ref(out, i->target2);
        break;
    case IR_SWITCH:
        fputc(' ', out);
        print_vreg(out, f, i->a);
        fprintf(out, ", lo %lld, default ", (long long)i->sw->lo);
        print_block_ref(out, i->sw->dflt);
        fprintf(out, " [");
        for (int64_t k = 0; k < i->sw->n; k++) {
            if (k)
                fputc(' ', out);
            print_block_ref(out, i->sw->targets[k]);
        }
        fputc(']', out);
        break;
    case IR_RET:
        if (i->a) {
            fputc(' ', out);
            print_vreg(out, f, i->a);
            if (i->ctype) {
                fprintf(out, " mem ");
                print_ctype(out, i->ctype);
            }
        }
        break;
    default:
        if (is_conversion(i->op))
            fprintf(out, ".%s", ir_type_name(i->src_type));
        if (i->a) {
            fputc(' ', out);
            print_vreg(out, f, i->a);
        }
        if (i->b) {
            fprintf(out, ", ");
            print_vreg(out, f, i->b);
        }
        break;
    }
    fputc('\n', out);
}

void ir_print_func(FILE *out, IrFunc *f)
{
    fprintf(out, "func @%s(", f->sym->name);
    for (int k = 0; k < f->nparams; k++) {
        IrParam *p = &f->params[k];
        if (k)
            fprintf(out, ", ");
        if (p->by_mem) {
            fprintf(out, "mem $%d ", p->slot->id);
            print_ctype(out, p->ctype);
        } else {
            print_vreg(out, f, p->vreg);
            fprintf(out, ":%s", ir_type_name(p->type));
        }
    }
    if (f->variadic)
        fprintf(out, f->nparams ? ", ..." : "...");
    fprintf(out, ") -> ");
    if (f->ret_mem) {
        fprintf(out, "mem ");
        print_ctype(out, f->ret_ctype);
    } else {
        fprintf(out, "%s", ir_type_name(f->ret_type));
    }
    fprintf(out, "%s {\n", f->sym->is_local ? " local" : "");
    for (IrSlot *s = f->slots; s; s = s->next) {
        fprintf(out, "  slot $%d size %lld align %d", s->id, (long long)s->size, s->align);
        if (s->var && s->var->name)
            fprintf(out, " ; %s", s->var->name);
        else if (s->note)
            fprintf(out, " ; %s", s->note);
        fputc('\n', out);
    }
    for (IrBlock *b = f->blocks; b; b = b->next) {
        fprintf(out, ".b%d:\n", b->id);
        for (IrInst *i = b->first; i; i = i->next)
            print_inst(out, f, i);
    }
    fprintf(out, "}\n\n");
}

static const char *section_name(IrSection s)
{
    switch (s) {
    case SEC_DATA: return "data";
    case SEC_RODATA: return "rodata";
    case SEC_BSS: return "bss";
    case SEC_TDATA: return "tdata";
    case SEC_TBSS: return "tbss";
    case SEC_STRING: return "string";
    }
    UNREACHABLE();
}

void ir_print_data(FILE *out, IrData *d)
{
    fprintf(out, "data @%s size %lld align %d %s", d->sym->name, (long long)d->size, d->align,
            section_name(d->section));
    if (d->section_name)
        fprintf(out, " \"%s\"", d->section_name);
    if (d->sym->is_local)
        fprintf(out, " local");
    fprintf(out, " {\n");
    if (d->bytes) {
        for (int64_t k = 0; k < d->size; k += 16) {
            fprintf(out, "  bytes");
            for (int64_t j = k; j < d->size && j < k + 16; j++)
                fprintf(out, " %02x", d->bytes[j]);
            fputc('\n', out);
        }
    }
    for (int k = 0; k < d->nrelocs; k++) {
        IrReloc *r = &d->relocs[k];
        fprintf(out, "  reloc %lld @%s", (long long)r->offset, r->sym->name);
        if (r->addend)
            fprintf(out, "%+lld", (long long)r->addend);
        if (r->sym->is_tls)
            fprintf(out, " tls");
        fputc('\n', out);
    }
    fprintf(out, "}\n\n");
}

/* ---- verifier ---- */

typedef struct Verifier {
    IrFunc *f;
    int *defs; /* definitions per vreg */
    IrBlock *block;
} Verifier;

static _Noreturn void vfail(Verifier *v, IrInst *i, const char *msg)
{
    internal_error("IR verifier: function '%s', block .b%d, %s: %s", v->f->sym->name,
                   v->block ? v->block->id : -1, i ? ir_op_name(i->op) : "-", msg);
}

static IrType vtype(Verifier *v, IrInst *i, int r)
{
    if (r <= 0 || r >= v->f->nvregs)
        vfail(v, i, "operand is not a virtual register");
    if (v->defs[r] == 0)
        vfail(v, i, "operand register is never defined");
    return v->f->vreg_types[r];
}

static void want(Verifier *v, IrInst *i, int r, IrType t)
{
    if (vtype(v, i, r) != t)
        vfail(v, i, "operand has the wrong type");
}

static void want_dst(Verifier *v, IrInst *i, IrType t)
{
    if (!i->dst)
        vfail(v, i, "result register missing");
    if (v->f->vreg_types[i->dst] != t)
        vfail(v, i, "result register has the wrong type");
}

static void want_no_dst(Verifier *v, IrInst *i)
{
    if (i->dst)
        vfail(v, i, "instruction has no result");
}

static void want_target(Verifier *v, IrInst *i, IrBlock *b)
{
    if (!b || !b->placed || b->mark != 1)
        vfail(v, i, "branch target is not a block of this function");
}

static void verify_conversion(Verifier *v, IrInst *i)
{
    IrType from = i->src_type, to = i->type;
    want(v, i, i->a, from);
    want_dst(v, i, to);
    int ok;
    switch (i->op) {
    case IR_SEXT: case IR_ZEXT:
        ok = ir_type_is_int(from) && ir_type_is_int(to) && ir_type_size(from) < ir_type_size(to);
        break;
    case IR_TRUNC:
        ok = ir_type_is_int(from) && ir_type_is_int(to) && ir_type_size(from) > ir_type_size(to);
        break;
    case IR_PTOI: ok = from == IT_PTR && to == IT_I64; break;
    case IR_ITOP: ok = from == IT_I64 && to == IT_PTR; break;
    case IR_SITOF: case IR_UITOF:
        ok = (from == IT_I32 || from == IT_I64) && ir_type_is_float(to);
        break;
    case IR_FTOSI: case IR_FTOUI:
        ok = ir_type_is_float(from) && (to == IT_I32 || to == IT_I64);
        break;
    case IR_FEXT:
        ok = ir_type_is_float(from) && ir_type_is_float(to) && from < to;
        break;
    case IR_FTRUNC:
        ok = ir_type_is_float(from) && ir_type_is_float(to) && from > to;
        break;
    default: ok = 0; break;
    }
    if (!ok)
        vfail(v, i, "conversion between these types is not allowed");
}

static void verify_inst(Verifier *v, IrInst *i)
{
    IrFunc *f = v->f;
    if (is_binary_int(i->op)) {
        if (!ir_type_is_int(i->type))
            vfail(v, i, "integer operation on a non-integer type");
        want(v, i, i->a, i->type);
        want(v, i, i->b, i->type);
        want_dst(v, i, i->type);
        return;
    }
    if (is_binary_float(i->op)) {
        if (!ir_type_is_float(i->type))
            vfail(v, i, "floating operation on a non-floating type");
        want(v, i, i->a, i->type);
        want(v, i, i->b, i->type);
        want_dst(v, i, i->type);
        return;
    }
    if (is_int_compare(i->op) || is_float_compare(i->op)) {
        int fl = is_float_compare(i->op);
        if (fl ? !ir_type_is_float(i->type) : !(ir_type_is_int(i->type) || i->type == IT_PTR))
            vfail(v, i, "comparison of the wrong type");
        want(v, i, i->a, i->type);
        want(v, i, i->b, i->type);
        want_dst(v, i, IT_I32);
        return;
    }
    if (is_conversion(i->op)) {
        verify_conversion(v, i);
        return;
    }
    switch (i->op) {
    case IR_CONST:
        if (!ir_type_is_int(i->type) && i->type != IT_PTR)
            vfail(v, i, "integer constant of a non-integer type");
        if (ir_wrap(i->type, i->imm) != i->imm)
            vfail(v, i, "constant is not normalized to its width");
        want_dst(v, i, i->type);
        break;
    case IR_FCONST:
        if (!ir_type_is_float(i->type))
            vfail(v, i, "floating constant of a non-floating type");
        want_dst(v, i, i->type);
        break;
    case IR_SLOT_ADDR:
        if (!i->slot)
            vfail(v, i, "missing slot");
        want_dst(v, i, IT_PTR);
        break;
    case IR_GLOBAL_ADDR:
        if (!i->sym)
            vfail(v, i, "missing symbol");
        want_dst(v, i, IT_PTR);
        break;
    case IR_COPY:
        want(v, i, i->a, i->type);
        want_dst(v, i, i->type);
        break;
    case IR_NEG: case IR_NOT:
        if (!ir_type_is_int(i->type))
            vfail(v, i, "integer operation on a non-integer type");
        want(v, i, i->a, i->type);
        want_dst(v, i, i->type);
        break;
    case IR_FNEG: case IR_FABS:
        if (!ir_type_is_float(i->type))
            vfail(v, i, "floating operation on a non-floating type");
        want(v, i, i->a, i->type);
        want_dst(v, i, i->type);
        break;
    case IR_PADD:
        want(v, i, i->a, IT_PTR);
        want(v, i, i->b, IT_I64);
        want_dst(v, i, IT_PTR);
        break;
    case IR_LOAD:
        if (i->type == IT_VOID)
            vfail(v, i, "load of void");
        want(v, i, i->a, IT_PTR);
        want_dst(v, i, i->type);
        if (i->align <= 0)
            vfail(v, i, "missing alignment");
        break;
    case IR_STORE:
        if (i->type == IT_VOID)
            vfail(v, i, "store of void");
        want(v, i, i->a, IT_PTR);
        want(v, i, i->b, i->type);
        want_no_dst(v, i);
        if (i->align <= 0)
            vfail(v, i, "missing alignment");
        break;
    case IR_MEMCPY:
        want(v, i, i->a, IT_PTR);
        want(v, i, i->b, IT_PTR);
        want_no_dst(v, i);
        if (i->imm < 0 || i->align <= 0)
            vfail(v, i, "bad size or alignment");
        break;
    case IR_MEMSET:
        want(v, i, i->a, IT_PTR);
        want_no_dst(v, i);
        if (i->imm < 0 || i->align <= 0 || i->imm2 < 0 || i->imm2 > 255)
            vfail(v, i, "bad size, byte or alignment");
        break;
    case IR_CALL: {
        IrCall *c = i->call;
        if (!c || !c->fn_type)
            vfail(v, i, "call without its description");
        if (!c->sym)
            want(v, i, c->callee, IT_PTR);
        if (c->nfixed > c->nargs)
            vfail(v, i, "more fixed arguments than arguments");
        for (int k = 0; k < c->nargs; k++) {
            IrArg *a = &c->args[k];
            if (a->by_mem) {
                want(v, i, a->val, IT_PTR);
                if (!a->ctype || !type_is_record(a->ctype))
                    vfail(v, i, "argument in memory is not a structure or union");
            } else {
                if (a->type == IT_VOID)
                    vfail(v, i, "void argument");
                want(v, i, a->val, a->type);
            }
        }
        if (c->ret_mem) {
            want(v, i, c->ret_mem, IT_PTR);
            want_no_dst(v, i);
        } else if (i->dst) {
            want_dst(v, i, i->type);
        }
        break;
    }
    case IR_VA_START:
        want(v, i, i->a, IT_PTR);
        want_no_dst(v, i);
        break;
    case IR_VA_ARG:
        want(v, i, i->a, IT_PTR);
        if (!i->ctype)
            vfail(v, i, "va_arg without a type");
        if (i->b) {
            want(v, i, i->b, IT_PTR);
            want_no_dst(v, i);
        } else {
            want_dst(v, i, i->type);
        }
        break;
    case IR_VA_COPY:
        want(v, i, i->a, IT_PTR);
        want(v, i, i->b, IT_PTR);
        want_no_dst(v, i);
        break;
    case IR_ALLOCA:
        want(v, i, i->a, IT_I64);
        want_dst(v, i, IT_PTR);
        if (i->imm <= 0 || (i->imm & (i->imm - 1)))
            vfail(v, i, "alignment is not a power of two");
        break;
    case IR_SP_SAVE:
        want_dst(v, i, IT_PTR);
        break;
    case IR_SP_RESTORE:
        want(v, i, i->a, IT_PTR);
        want_no_dst(v, i);
        break;
    case IR_PHI:
        if (!f->is_ssa)
            vfail(v, i, "phi before SSA construction");
        if (!i->phi || i->phi->n <= 0)
            vfail(v, i, "phi without operands");
        for (int k = 0; k < i->phi->n; k++) {
            want_target(v, i, i->phi->preds[k]);
            want(v, i, i->phi->vals[k], i->type);
        }
        want_dst(v, i, i->type);
        break;
    case IR_JMP:
        want_target(v, i, i->target);
        break;
    case IR_BR: {
        IrType t = vtype(v, i, i->a);
        if (!ir_type_is_int(t) && t != IT_PTR)
            vfail(v, i, "branch on a non-integer value");
        want_target(v, i, i->target);
        want_target(v, i, i->target2);
        break;
    }
    case IR_SWITCH: {
        IrType t = vtype(v, i, i->a);
        if (t != IT_I32 && t != IT_I64)
            vfail(v, i, "switch on a value that is not i32 or i64");
        if (!i->sw || i->sw->n <= 0)
            vfail(v, i, "empty jump table");
        for (int64_t k = 0; k < i->sw->n; k++)
            want_target(v, i, i->sw->targets[k]);
        want_target(v, i, i->sw->dflt);
        break;
    }
    case IR_RET:
        if (!i->a)
            break; /* falling off the end: the value is unspecified */
        if (f->ret_mem) {
            want(v, i, i->a, IT_PTR);
            if (!i->ctype)
                vfail(v, i, "aggregate return without its type");
        } else {
            if (f->ret_type == IT_VOID)
                vfail(v, i, "value returned from a void function");
            want(v, i, i->a, f->ret_type);
        }
        break;
    case IR_UNREACHABLE:
        break;
    default:
        vfail(v, i, "unknown operation");
    }
}

static void count_def(Verifier *v, IrInst *i, int r)
{
    if (r <= 0 || r >= v->f->nvregs)
        vfail(v, i, "result is not a virtual register");
    if (++v->defs[r] > 1 && !v->f->multi_def)
        vfail(v, i, "virtual register defined more than once");
}

void ir_verify_func(IrFunc *f)
{
    Verifier v = {f, xcalloc((size_t)f->nvregs, sizeof(int)), NULL};
    if (!f->entry || f->blocks != f->entry)
        vfail(&v, NULL, "the entry block is not the first block");
    for (IrBlock *b = f->blocks; b; b = b->next)
        b->mark = 1;
    for (int k = 0; k < f->nparams; k++) {
        IrParam *p = &f->params[k];
        if (p->by_mem) {
            if (!p->slot || !p->ctype)
                vfail(&v, NULL, "aggregate parameter without its slot");
        } else {
            count_def(&v, NULL, p->vreg);
            if (f->vreg_types[p->vreg] != p->type)
                vfail(&v, NULL, "parameter register has the wrong type");
        }
    }
    for (IrBlock *b = f->blocks; b; b = b->next) {
        v.block = b;
        for (IrInst *i = b->first; i; i = i->next)
            if (i->dst)
                count_def(&v, i, i->dst);
    }
    int id = 0;
    for (IrBlock *b = f->blocks; b; b = b->next, id++) {
        v.block = b;
        if (b->id != id)
            vfail(&v, NULL, "blocks are not numbered in layout order");
        if (!b->last || !ir_is_terminator(b->last->op))
            vfail(&v, b->last, "block does not end with a terminator");
        for (IrInst *i = b->first; i; i = i->next) {
            if (i != b->last && ir_is_terminator(i->op))
                vfail(&v, i, "terminator in the middle of a block");
            if (i->op == IR_PHI && i->prev && i->prev->op != IR_PHI)
                vfail(&v, i, "phi after a non-phi instruction");
            verify_inst(&v, i);
        }
    }
    for (IrBlock *b = f->blocks; b; b = b->next)
        b->mark = 0;
    free(v.defs);
}

void ir_verify_data(IrData *d)
{
    if (d->size < 0 || d->align <= 0 || (d->align & (d->align - 1)))
        internal_error("IR verifier: data '%s' has a bad size or alignment", d->sym->name);
    int64_t prev_end = 0;
    for (int k = 0; k < d->nrelocs; k++) {
        IrReloc *r = &d->relocs[k];
        if (r->offset < prev_end || r->offset + 8 > d->size)
            internal_error("IR verifier: data '%s' has a relocation out of place at %lld",
                           d->sym->name, (long long)r->offset);
        if ((d->section == SEC_BSS || d->section == SEC_TBSS) && d->nrelocs)
            internal_error("IR verifier: zero-filled data '%s' has relocations", d->sym->name);
        prev_end = r->offset + 8;
    }
}
