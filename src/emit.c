/* AT&T assembly text for GNU as (vault/CONTRACT.md, sections 2.7 and 2.8):
 * functions from their MIR, data with relocations, symbol attributes, the
 * .ident of the compiler and the non-executable stack note.
 *
 * Every entity names its section, so the output follows the order of the
 * source and nothing depends on what came before. Block labels are
 * .LBB<function>_<block>, printed only for blocks that a jump or a jump
 * table reaches, and jump tables .LJT<function>_<n>; both are local to the
 * unit and never reach the symbol table. */
#include "mir.h"

#include <string.h>

struct Emitter {
    FILE *out;
};

static const char *const reg_names[4][R_NUM] = {
    {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil",
     "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"},
    {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di",
     "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"},
    {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
     "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"},
    {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
     "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"},
};

static const char *const cond_names[] = {"e", "ne", "l", "le", "g", "ge", "b", "be", "a", "ae",
                                         "p", "np"};

static int size_index(int size)
{
    switch (size) {
    case 1: return 0;
    case 2: return 1;
    case 4: return 2;
    case 8: return 3;
    }
    internal_error("operand of %d bytes", size);
}

static char suffix(int size)
{
    return "bwlq"[size_index(size)];
}

/* ss / sd of the scalar SSE instructions. */
static char fp_suffix(int size)
{
    if (size != 4 && size != 8)
        internal_error("SSE operand of %d bytes", size);
    return size == 4 ? 's' : 'd';
}

/* s / l / t of the x87 memory forms: float, double, 80-bit extended. */
static char x87_suffix(int size)
{
    switch (size) {
    case 4: return 's';
    case 8: return 'l';
    case 16: return 't';
    }
    internal_error("x87 operand of %d bytes", size);
}

static const char *reg_name(int r, int size)
{
    static const char *const xmm_names[16] = {
        "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7",
        "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15"};
    if (r < 0 || r >= R_NUM)
        internal_error("bad physical register %d", r);
    if (REG_IS_XMM(r))
        return xmm_names[r - R_XMM0];
    return reg_names[size_index(size)][r];
}

Emitter *emit_begin(FILE *out, const char *source_name)
{
    Emitter *e = xcalloc(1, sizeof *e);
    e->out = out;
    fputs("\t.file\t\"", out);
    for (const char *p = source_name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\')
            fprintf(out, "\\%c", c);
        else if (c < 0x20 || c >= 0x7f)
            fprintf(out, "\\%03o", c);
        else
            fputc(c, out);
    }
    fputs("\"\n", out);
    return e;
}

void emit_end(Emitter *e)
{
    fprintf(e->out, "\t.ident\t\"cincel %s\"\n", CINCEL_VERSION);
    fprintf(e->out, "\t.section\t.note.GNU-stack,\"\",@progbits\n");
    free(e);
}

/* ---- symbols ---- */

static int is_internal_label(const char *name)
{
    return name[0] == '.' && name[1] == 'L';
}

static void emit_visibility(Emitter *e, const char *name, Attr *attrs)
{
    for (Attr *a = attrs; a; a = a->next) {
        if (strcmp(a->name, "visibility") != 0 || !a->string)
            continue;
        if (!strcmp(a->string, "hidden"))
            fprintf(e->out, "\t.hidden\t%s\n", name);
        else if (!strcmp(a->string, "protected"))
            fprintf(e->out, "\t.protected\t%s\n", name);
        else if (!strcmp(a->string, "internal"))
            fprintf(e->out, "\t.internal\t%s\n", name);
    }
}

static Attr *attr_named(Attr *attrs, const char *name)
{
    for (Attr *a = attrs; a; a = a->next)
        if (!strcmp(a->name, name))
            return a;
    return NULL;
}

/* Binding, visibility and type of a defined symbol. */
static void emit_binding(Emitter *e, IrGlobal *g, const char *type)
{
    Attr *attrs = g->obj ? g->obj->attrs : NULL;
    if (is_internal_label(g->name))
        return;
    if (g->is_local)
        fprintf(e->out, "\t.local\t%s\n", g->name);
    else if (g->is_weak)
        fprintf(e->out, "\t.weak\t%s\n", g->name);
    else
        fprintf(e->out, "\t.globl\t%s\n", g->name);
    emit_visibility(e, g->name, attrs);
    fprintf(e->out, "\t.type\t%s, @%s\n", g->name, type);
}

/* The .section line of a section attribute, with the flags gcc infers
 * from its name. */
static void emit_named_section(Emitter *e, const char *name, int is_code, int is_tls)
{
    const char *flags, *type = "@progbits";
    if (is_code || !strncmp(name, ".text", 5))
        flags = "ax";
    else if (!strncmp(name, ".rodata", 7))
        flags = "a";
    else if (!strncmp(name, ".bss", 4) || !strncmp(name, ".tbss", 5)) {
        flags = is_tls || !strncmp(name, ".tbss", 5) ? "awT" : "aw";
        type = "@nobits";
    } else
        flags = is_tls || !strncmp(name, ".tdata", 6) ? "awT" : "aw";
    fprintf(e->out, "\t.section\t%s,\"%s\",%s\n", name, flags, type);
}

/* ---- functions ---- */

static void print_label(Emitter *e, MFunc *mf, MBlock *b)
{
    fprintf(e->out, ".LBB%d_%d", mf->index, b->id);
}

static void print_operand(Emitter *e, MFunc *mf, MOperand *o, int size)
{
    FILE *out = e->out;
    switch (o->kind) {
    case MO_PREG:
        fprintf(out, "%%%s", reg_name(o->reg, size));
        return;
    case MO_IMM:
        if (o->sym) {
            fprintf(out, "$%s@tpoff", o->sym);
            if (o->imm)
                fprintf(out, "%+lld", (long long)o->imm);
            return;
        }
        fprintf(out, "$%lld", (long long)o->imm);
        return;
    case MO_MEM:
        switch (o->base_kind) {
        case MB_PREG:
            if (o->disp)
                fprintf(out, "%lld", (long long)o->disp);
            fprintf(out, "(%%%s", reg_name(o->base, 8));
            if (o->index >= 0)
                fprintf(out, ",%%%s,%d", reg_name(o->index, 8), o->scale);
            fputc(')', out);
            return;
        case MB_FRAME:
            fprintf(out, "%lld(%%rbp)", (long long)(mf->frame[o->base].offset + o->disp));
            return;
        case MB_SPILL:
            fprintf(out, "%lld(%%rbp)", (long long)(mf->spill_off[o->base] + o->disp));
            return;
        case MB_SYM:
            fprintf(out, "%s", o->sym);
            if (o->disp)
                fprintf(out, "%+lld", (long long)o->disp);
            fprintf(out, "(%%rip)");
            return;
        case MB_GOT:
            fprintf(out, "%s@GOTPCREL(%%rip)", o->sym);
            return;
        case MB_LABEL:
            fprintf(out, "%s", o->sym);
            if (o->disp)
                fprintf(out, "%+lld", (long long)o->disp);
            fprintf(out, "(%%rip)");
            return;
        case MB_FS:
            fprintf(out, "%%fs:%lld", (long long)o->disp);
            return;
        case MB_GOTTPOFF:
            fprintf(out, "%s@gottpoff(%%rip)", o->sym);
            return;
        case MB_VREG:
            break;
        }
        break;
    case MO_VREG:
    case MO_NONE:
        break;
    }
    internal_error("function '%s': operand without a machine location", mf->name);
}

static void print_two(Emitter *e, MFunc *mf, const char *mnemonic, MInst *i, int ssize, int dsize)
{
    fprintf(e->out, "\t%s\t", mnemonic);
    print_operand(e, mf, &i->ops[0], ssize);
    fputs(", ", e->out);
    print_operand(e, mf, &i->ops[1], dsize);
    fputc('\n', e->out);
}

static void print_one(Emitter *e, MFunc *mf, const char *mnemonic, MOperand *o, int size)
{
    fprintf(e->out, "\t%s\t", mnemonic);
    print_operand(e, mf, o, size);
    fputc('\n', e->out);
}

/* Pops the callee-saved registers that the prologue pushed. After alloca
 * or a VLA %rsp is first put back right below them. */
static void emit_restore_saved(Emitter *e, MFunc *mf)
{
    int64_t lowest = 0;
    for (int r = 0; r < R_NUM; r++)
        if ((mf->saved_regs & REG_BIT(r)) && mf->saved_off[r] < lowest)
            lowest = mf->saved_off[r];
    if (!lowest)
        return;
    if (mf->dynamic_sp)
        fprintf(e->out, "\tleaq\t%lld(%%rbp), %%rsp\n", (long long)lowest);
    for (int r = R_NUM - 1; r >= 0; r--)
        if (mf->saved_regs & REG_BIT(r))
            fprintf(e->out, "\tpopq\t%%%s\n", reg_name(r, 8));
}

static void emit_inst(Emitter *e, MFunc *mf, MBlock *b, MInst *i)
{
    FILE *out = e->out;
    char mn[16];
    switch (i->op) {
    case M_MOV:
        if (i->size == 8 && i->ops[0].kind == MO_IMM &&
            (i->ops[0].imm < INT32_MIN || i->ops[0].imm > INT32_MAX))
            snprintf(mn, sizeof mn, "movabsq");
        else
            snprintf(mn, sizeof mn, "mov%c", suffix(i->size));
        print_two(e, mf, mn, i, i->size, i->size);
        return;
    case M_MOVSX:
        snprintf(mn, sizeof mn, "movs%c%c", suffix(i->ssize), suffix(i->size));
        print_two(e, mf, mn, i, i->ssize, i->size);
        return;
    case M_MOVZX:
        if (i->ssize == 4)
            print_two(e, mf, "movl", i, 4, 4); /* writing a 32-bit register clears the rest */
        else {
            snprintf(mn, sizeof mn, "movz%c%c", suffix(i->ssize), suffix(i->size));
            print_two(e, mf, mn, i, i->ssize, i->size);
        }
        return;
    case M_LEA:
        /* leal: the peephole's three-address add of 32-bit values */
        print_two(e, mf, i->size == 4 ? "leal" : "leaq", i, i->size, i->size);
        return;
    case M_ADD: case M_SUB: case M_IMUL: case M_AND: case M_OR: case M_XOR:
    case M_CMP: case M_TEST: {
        static const char *const names[] = {
            [M_ADD] = "add", [M_SUB] = "sub", [M_IMUL] = "imul", [M_AND] = "and",
            [M_OR] = "or", [M_XOR] = "xor", [M_CMP] = "cmp", [M_TEST] = "test"};
        snprintf(mn, sizeof mn, "%s%c", names[i->op], suffix(i->size));
        print_two(e, mf, mn, i, i->size, i->size);
        return;
    }
    case M_SHL: case M_SAR: case M_SHR: {
        const char *name = i->op == M_SHL ? "shl" : i->op == M_SAR ? "sar" : "shr";
        snprintf(mn, sizeof mn, "%s%c", name, suffix(i->size));
        print_two(e, mf, mn, i, 1, i->size);
        return;
    }
    case M_FMOV: case M_ADDSF: case M_SUBSF: case M_MULSF: case M_DIVSF: case M_UCOMI: {
        static const char *const names[] = {
            [M_FMOV] = "mov", [M_ADDSF] = "add", [M_SUBSF] = "sub", [M_MULSF] = "mul",
            [M_DIVSF] = "div", [M_UCOMI] = "ucomi"};
        snprintf(mn, sizeof mn, "%ss%c", names[i->op], fp_suffix(i->size));
        print_two(e, mf, mn, i, i->size, i->size);
        return;
    }
    case M_XORPF: case M_ANDPF:
        print_two(e, mf, i->op == M_XORPF ? "xorps" : "andps", i, i->size, i->size);
        return;
    case M_CVTSI2F:
        snprintf(mn, sizeof mn, "cvtsi2s%c%c", fp_suffix(i->size), suffix(i->ssize));
        print_two(e, mf, mn, i, i->ssize, i->size);
        return;
    case M_CVTTF2SI:
        snprintf(mn, sizeof mn, "cvtts%c2si", fp_suffix(i->ssize));
        print_two(e, mf, mn, i, i->ssize, i->size);
        return;
    case M_CVTF2F:
        print_two(e, mf, i->ssize == 4 ? "cvtss2sd" : "cvtsd2ss", i, i->ssize, i->size);
        return;
    case M_FLD: case M_FSTP: {
        snprintf(mn, sizeof mn, "%s%c", i->op == M_FLD ? "fld" : "fstp", x87_suffix(i->size));
        print_one(e, mf, mn, &i->ops[0], 8);
        return;
    }
    case M_FILD: case M_FISTP: {
        const char *sfx = i->size == 2 ? "s" : i->size == 4 ? "l" : "ll";
        snprintf(mn, sizeof mn, "%s%s", i->op == M_FILD ? "fild" : "fistp", sfx);
        print_one(e, mf, mn, &i->ops[0], 8);
        return;
    }
    case M_FADDM: case M_FSUBM:
        snprintf(mn, sizeof mn, "%s%c", i->op == M_FADDM ? "fadd" : "fsub", x87_suffix(i->size));
        print_one(e, mf, mn, &i->ops[0], 8);
        return;
    case M_FNSTCW: case M_FLDCW:
        print_one(e, mf, i->op == M_FNSTCW ? "fnstcw" : "fldcw", &i->ops[0], 8);
        return;
    /* The AT&T mnemonics of GNU as for the popping forms with %st(1) as
     * destination swap the r: "fsubrp" and "fdivrp" encode the Intel FSUBP
     * and FDIVP, %st(1) = %st(1) - %st(0) and %st(1) / %st(0), as gcc
     * emits them for a - b and a / b (hypothesis from the binutils
     * documentation of the AT&T syntax; tests/c/fp_long_double.c checks
     * the operand order). */
    case M_FADDP:
        fprintf(out, "\tfaddp\t%%st, %%st(1)\n");
        return;
    case M_FSUBP:
        fprintf(out, "\tfsubrp\t%%st, %%st(1)\n");
        return;
    case M_FMULP:
        fprintf(out, "\tfmulp\t%%st, %%st(1)\n");
        return;
    case M_FDIVP:
        fprintf(out, "\tfdivrp\t%%st, %%st(1)\n");
        return;
    case M_FCHS:
        fprintf(out, "\tfchs\n");
        return;
    case M_FABS:
        fprintf(out, "\tfabs\n");
        return;
    case M_FLDZ:
        fprintf(out, "\tfldz\n");
        return;
    case M_FUCOMIP:
        fprintf(out, "\tfucomip\t%%st(1), %%st\n");
        return;
    case M_FPOP:
        fprintf(out, "\tfstp\t%%st(0)\n");
        return;
    case M_NEG: case M_NOT: case M_IDIV: case M_DIV: {
        const char *name = i->op == M_NEG ? "neg" : i->op == M_NOT ? "not"
                         : i->op == M_IDIV ? "idiv" : "div";
        snprintf(mn, sizeof mn, "%s%c", name, suffix(i->size));
        print_one(e, mf, mn, &i->ops[0], i->size);
        return;
    }
    case M_SETCC:
        snprintf(mn, sizeof mn, "set%s", cond_names[i->cc]);
        print_one(e, mf, mn, &i->ops[0], 1);
        return;
    case M_PUSH:
        print_one(e, mf, "pushq", &i->ops[0], 8);
        return;
    case M_CALL_IND: case M_JMP_IND:
        fprintf(out, "\t%s\t*", i->op == M_CALL_IND ? "call" : "jmp");
        print_operand(e, mf, &i->ops[0], 8);
        fputc('\n', out);
        return;
    case M_CEXT:
        fprintf(out, "\t%s\n", i->size == 8 ? "cqto" : "cltd");
        return;
    case M_REP_MOVSB:
        fprintf(out, "\trep movsb\n");
        return;
    case M_REP_STOSB:
        fprintf(out, "\trep stosb\n");
        return;
    case M_CALL:
        fprintf(out, "\tcall\t%s%s\n", i->sym, i->call_local ? "" : "@PLT");
        return;
    case M_JMP:
        if (i == b->last && b->next == i->target)
            return; /* falls through */
        fprintf(out, "\tjmp\t");
        print_label(e, mf, i->target);
        fputc('\n', out);
        return;
    case M_JCC: {
        MCond cc = i->cc;
        MBlock *target = i->target;
        MInst *n = i->next;
        if (n && n == b->last && n->op == M_JMP && target == b->next && n->target != b->next) {
            /* jcc next; jmp other  ->  jncc other */
            static const MCond inverse[] = {CC_NE, CC_E, CC_GE, CC_G, CC_LE, CC_L,
                                            CC_AE, CC_A, CC_BE, CC_B, CC_NP, CC_P};
            cc = inverse[cc];
            target = n->target;
            fprintf(out, "\tj%s\t", cond_names[cc]);
            print_label(e, mf, target);
            fputc('\n', out);
            /* the jmp that follows now goes to the next block and is
             * dropped when its turn comes */
            n->target = b->next;
            return;
        }
        fprintf(out, "\tj%s\t", cond_names[cc]);
        print_label(e, mf, target);
        fputc('\n', out);
        return;
    }
    case M_RET:
        emit_restore_saved(e, mf);
        fprintf(out, "\tleave\n\tret\n");
        return;
    case M_UD2:
        fprintf(out, "\tud2\n");
        return;
    case M_NUM_OPS:
        break;
    }
    internal_error("function '%s': unknown machine instruction %d", mf->name, (int)i->op);
}

static void emit_init_array(Emitter *e, IrGlobal *g, Attr *a, const char *section)
{
    if (a->value >= 0)
        fprintf(e->out, "\t.section\t%s.%05d,\"aw\"\n", section, (int)a->value);
    else
        fprintf(e->out, "\t.section\t%s,\"aw\"\n", section);
    fprintf(e->out, "\t.align\t8\n\t.quad\t%s\n", g->name);
}

void emit_func(Emitter *e, MFunc *mf)
{
    FILE *out = e->out;
    IrGlobal *g = mf->ir->sym;
    Attr *attrs = mf->ir->obj ? mf->ir->obj->attrs : NULL;
    Attr *sec = attr_named(attrs, "section");
    fputc('\n', out);
    if (sec && sec->string)
        emit_named_section(e, sec->string, 1, 0);
    else
        fprintf(out, "\t.text\n");
    emit_binding(e, g, "function");
    /* Functions start on 16 bytes, or on a larger __attribute__((aligned)). */
    int64_t align = 16;
    for (Attr *a = attrs; a; a = a->next)
        if (!strcmp(a->name, "aligned") && a->value > align)
            align = a->value;
    fprintf(out, "\t.align\t%lld\n", (long long)align);
    fprintf(out, "%s:\n", g->name);
    fprintf(out, "\tpushq\t%%rbp\n\tmovq\t%%rsp, %%rbp\n");
    if (mf->frame_size)
        fprintf(out, "\tsubq\t$%lld, %%rsp\n", (long long)mf->frame_size);
    for (int r = 0; r < R_NUM; r++)
        if (mf->saved_regs & REG_BIT(r))
            fprintf(out, "\tpushq\t%%%s\n", reg_name(r, 8));
    /* Only blocks that something jumps to get a label. */
    int maxid = 0;
    for (MBlock *b = mf->blocks; b; b = b->next)
        if (b->id > maxid)
            maxid = b->id;
    unsigned char *target = xcalloc((size_t)maxid + 1, 1);
    for (MBlock *b = mf->blocks; b; b = b->next)
        for (MInst *i = b->first; i; i = i->next)
            if ((i->op == M_JMP || i->op == M_JCC) && i->target)
                target[i->target->id] = 1;
    for (size_t k = 0; k < mf->tables.len; k++)
        for (int64_t j = 0; j < mf->tables.data[k]->n; j++)
            target[mf->tables.data[k]->targets[j]->id] = 1;
    for (MBlock *b = mf->blocks; b; b = b->next) {
        if (target[b->id]) {
            print_label(e, mf, b);
            fputs(":\n", out);
        }
        for (MInst *i = b->first; i; i = i->next)
            emit_inst(e, mf, b, i);
    }
    free(target);
    fprintf(out, "\t.size\t%s, .-%s\n", g->name, g->name);

    if (mf->tables.len) {
        fprintf(out, "\t.section\t.rodata\n\t.align\t4\n");
        for (size_t k = 0; k < mf->tables.len; k++) {
            MJumpTable *t = mf->tables.data[k];
            fprintf(out, "%s:\n", t->label);
            for (int64_t j = 0; j < t->n; j++) {
                fputs("\t.long\t", out);
                print_label(e, mf, t->targets[j]);
                fprintf(out, "-%s\n", t->label);
            }
        }
    }
    if (mf->consts.len) {
        fprintf(out, "\t.section\t.rodata\n");
        for (size_t k = 0; k < mf->consts.len; k++) {
            MConst *c = mf->consts.data[k];
            fprintf(out, "\t.align\t%d\n%s:\n\t.byte\t", c->align, c->label);
            for (int j = 0; j < c->size; j++)
                fprintf(out, "%s%u", j ? "," : "", c->bytes[j]);
            fputc('\n', out);
        }
    }
    vec_free(&mf->tables);
    vec_free(&mf->consts);
    Attr *ctor = attr_named(attrs, "constructor");
    if (ctor)
        emit_init_array(e, g, ctor, ".init_array");
    Attr *dtor = attr_named(attrs, "destructor");
    if (dtor)
        emit_init_array(e, g, dtor, ".fini_array");
}

/* ---- data ---- */

static void emit_bytes(Emitter *e, const unsigned char *p, int64_t n)
{
    int64_t k = 0;
    while (k < n) {
        int64_t zeros = 0;
        while (k + zeros < n && p[k + zeros] == 0)
            zeros++;
        if (zeros >= 8) {
            fprintf(e->out, "\t.zero\t%lld\n", (long long)zeros);
            k += zeros;
            continue;
        }
        fputs("\t.byte\t", e->out);
        for (int j = 0; j < 16 && k < n; j++, k++)
            fprintf(e->out, "%s%u", j ? "," : "", p[k]);
        fputc('\n', e->out);
    }
}

void emit_data(Emitter *e, IrData *d)
{
    FILE *out = e->out;
    IrGlobal *g = d->sym;
    fputc('\n', out);
    int tls = d->section == SEC_TDATA || d->section == SEC_TBSS;
    if (d->section_name) {
        emit_named_section(e, d->section_name, 0, tls);
    } else {
        switch (d->section) {
        case SEC_DATA: fprintf(out, "\t.data\n"); break;
        case SEC_RODATA: case SEC_STRING: fprintf(out, "\t.section\t.rodata\n"); break;
        case SEC_BSS: fprintf(out, "\t.bss\n"); break;
        case SEC_TDATA: fprintf(out, "\t.section\t.tdata,\"awT\",@progbits\n"); break;
        case SEC_TBSS: fprintf(out, "\t.section\t.tbss,\"awT\",@nobits\n"); break;
        }
    }
    emit_binding(e, g, tls ? "tls_object" : "object");
    if (!is_internal_label(g->name))
        fprintf(out, "\t.size\t%s, %lld\n", g->name, (long long)d->size);
    fprintf(out, "\t.align\t%d\n", d->align);
    fprintf(out, "%s:\n", g->name);
    if (ir_has_local_alias(g))
        fprintf(out, "%s:\n", ir_local_alias(g));
    if (!d->bytes) {
        if (d->size > 0)
            fprintf(out, "\t.zero\t%lld\n", (long long)d->size);
        return;
    }
    int64_t at = 0;
    for (int k = 0; k < d->nrelocs; k++) {
        IrReloc *r = &d->relocs[k];
        emit_bytes(e, d->bytes + at, r->offset - at);
        fprintf(out, "\t.quad\t%s", r->sym->name);
        if (r->addend)
            fprintf(out, "%+lld", (long long)r->addend);
        fputc('\n', out);
        at = r->offset + 8;
    }
    emit_bytes(e, d->bytes + at, d->size - at);
}

/* ---- declarations without a definition here ---- */

/* glibc keeps atexit, at_quick_exit and pthread_atfork in libc_nonshared.a,
 * where they pass the hidden __dso_handle, which crtbegin.o defines, to
 * __cxa_atexit. cincel links without crtbegin.o (CONTRACT 2.3), so a unit
 * that uses one of them defines it itself: weak and hidden, so that several
 * units share one and crtbegin.o wins when another driver links, and 0, the
 * value of crtbegin.o in an executable (the handlers belong to the program). */
static int uses_dso_handle(Obj *o)
{
    static const char *const users[] = {"atexit", "at_quick_exit", "pthread_atfork"};
    if (o->kind != OBJ_FUNC || !o->is_used || o->is_local || !o->name ||
        o->is_defined)
        return 0;
    for (size_t i = 0; i < sizeof users / sizeof users[0]; i++)
        if (!strcmp(o->name, users[i]))
            return 1;
    return 0;
}

void emit_symbols(Emitter *e, Program *prog)
{
    FILE *out = e->out;
    int first = 1;
    int dso_handle = 0;
    for (size_t k = 0; k < prog->objs.len; k++) {
        Obj *o = prog->objs.data[k];
        if (uses_dso_handle(o))
            dso_handle = 1;
        if (o->kind != OBJ_FUNC && o->kind != OBJ_VAR)
            continue;
        if (o->is_local || !o->name)
            continue;
        IrGlobal *g = o->ir;
        const char *name = g ? g->name : o->asm_name ? o->asm_name : o->name;
        Attr *alias = attr_named(o->attrs, "alias");
        int weak = attr_named(o->attrs, "weak") != NULL;
        int defined = g ? g->is_defined : 0;
        if (!alias && (!weak || defined))
            continue;
        if (first)
            fputc('\n', out);
        first = 0;
        if (alias && alias->string) {
            if (weak)
                fprintf(out, "\t.weak\t%s\n", name);
            else if (o->linkage != LINK_INTERNAL)
                fprintf(out, "\t.globl\t%s\n", name);
            emit_visibility(e, name, o->attrs);
            fprintf(out, "\t.type\t%s, @%s\n", name, o->kind == OBJ_FUNC ? "function" : "object");
            fprintf(out, "\t.set\t%s, %s\n", name, alias->string);
        } else {
            fprintf(out, "\t.weak\t%s\n", name);
        }
    }
    if (dso_handle)
        fprintf(out, "\n\t.section\t.bss\n\t.weak\t__dso_handle\n\t.hidden\t__dso_handle\n"
                     "\t.align\t8\n\t.type\t__dso_handle, @object\n\t.size\t__dso_handle, 8\n"
                     "__dso_handle:\n\t.zero\t8\n");
}
