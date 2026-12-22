/* Entry point of the compiler phases called by the driver (vault/CONTRACT.md,
 * section 4.1): preprocessing, parsing, lowering to the IR, the -O1
 * optimizer, selection of the MIR, register allocation (or stack slots at
 * -O0) and emission of the assembly text. */
#include "mir.h"

#include <errno.h>
#include <string.h>

/* With -fverify-ssa, the verifier that fits the state of f. */
static void check_ir(IrFunc *f, const Options *opt)
{
    if (!opt->verify_ssa)
        return;
    if (f->is_ssa)
        ssa_verify(f);
    else
        ir_verify_func(f);
}

/* Rounds of steps 2 to 5 of section 4.3 at most; a round that changes
 * nothing ends the loop earlier. */
#define OPT_ROUNDS 4

/* The SSA part of the -O1 pipeline (section 4.3, D03), which every level
 * but -O0 runs, in the order of the contract: promotion to SSA (step 1),
 * then rounds of SCCP (2), copy propagation (3), value numbering (4),
 * dead stores, dead code and control flow simplification (5). A round
 * after the first starts by promoting again, because removing a branch or
 * a store can leave a slot whose address no longer escapes. With
 * -fverify-ssa the verifier runs after every pass. A function that calls
 * setjmp or a relative stays as at -O0: its locals must keep their memory
 * across the second return. Returns whether f is in SSA. */
static int optimize_ssa(IrFunc *f, const Options *opt)
{
    if (opt->opt_level == 0 || ir_calls_returns_twice(f))
        return 0;
    ssa_build(f);
    check_ir(f, opt);
    for (int round = 0; round < OPT_ROUNDS; round++) {
        int changed = 0;
        if (round > 0) {
            changed |= ssa_build(f) > 0;
            check_ir(f, opt);
        }
        changed |= opt_sccp(f);
        check_ir(f, opt);
        changed |= opt_copy_prop(f);
        check_ir(f, opt);
        changed |= opt_value_number(f);
        check_ir(f, opt);
        changed |= opt_dead_stores(f);
        check_ir(f, opt);
        changed |= ssa_dce(f);
        check_ir(f, opt);
        changed |= ssa_simplify_cfg(f);
        check_ir(f, opt);
        if (!changed)
            break;
    }
    /* folded branches leave their conditions unused */
    ssa_dce(f);
    check_ir(f, opt);
    return 1;
}

/* The whole machine-independent pipeline: f leaves it out of SSA, ready
 * for selection. */
static void optimize(IrFunc *f, const Options *opt)
{
    if (!optimize_ssa(f, opt))
        return;
    ssa_destroy(f);
    check_ir(f, opt);
}

typedef struct Dump {
    FILE *out;
    const Options *opt;
} Dump;

/* -fdump-ir writes the IR that selection would receive; -fdump-ssa, the
 * IR in SSA form after the last SSA pass. At -O0 both are the lowered IR. */
static void dump_func(IrFunc *f, void *ctx)
{
    Dump *d = ctx;
    if (d->opt->dump_ssa)
        optimize_ssa(f, d->opt);
    else
        optimize(f, d->opt);
    ir_print_func(d->out, f);
}

static void dump_data(IrData *d, void *ctx)
{
    Dump *dump = ctx;
    ir_print_data(dump->out, d);
}

typedef struct Codegen {
    Emitter *emitter;
    int nfuncs;
    const Options *opt;
} Codegen;

/* -O1 runs the optimizer, the register allocator and the peephole pass
 * (section 4.3, steps 7 and 8); at -O0, and in a
 * function that calls setjmp or a relative (whose locals must survive the
 * second return in memory, as optimize_ssa says), every virtual register
 * lives in a stack slot. */
static void gen_func(IrFunc *f, void *ctx)
{
    Codegen *cg = ctx;
    optimize(f, cg->opt);
    int opt_regs = cg->opt->opt_level != 0 && !ir_calls_returns_twice(f);
    MFunc *mf = x86_select(f, cg->nfuncs++, opt_regs);
    if (opt_regs) {
        mir_fold_operands(mf);
        regalloc(mf);
        mir_peephole(mf);
    } else {
        x86_spill_all(mf);
    }
    x86_layout_frame(mf);
    emit_func(cg->emitter, mf);
}

static void gen_data(IrData *d, void *ctx)
{
    Codegen *cg = ctx;
    emit_data(cg->emitter, d);
}

static void close_output(FILE *out, const char *name)
{
    if (out == stdout ? fflush(out) != 0 : fclose(out) != 0)
        fatal("cannot write '%s': %s", name ? name : "standard output", strerror(errno));
}

int compile_c(const Options *opt, const CompileJob *job)
{
    int deps_only = opt->dep_mode == DEP_ONLY_ALL || opt->dep_mode == DEP_ONLY_USER;
    FILE *out = NULL;
    if (job->stage == STAGE_PREPROCESS && !deps_only) {
        out = job->output ? fopen(job->output, "w") : stdout;
        if (!out)
            fatal("cannot open '%s' for writing: %s", job->output, strerror(errno));
    }
    pp_begin(opt, job->input, job->lang == LANG_ASM_CPP, out);

    if (job->stage == STAGE_PREPROCESS) {
        pp_run();
        if (out && (out == stdout ? fflush(out) != 0 : fclose(out) != 0))
            fatal("cannot write '%s': %s", job->output ? job->output : "standard output",
                  strerror(errno));
        if (opt->dep_mode != DEP_NONE)
            pp_write_deps(job);
        return 0;
    }

    Program *prog = parse_program(opt);
    if (diag_soft_errors)
        die(EXIT_ERROR);
    if (opt->dep_mode != DEP_NONE)
        pp_write_deps(job);
    /* -fdump-ir and -fdump-ssa write the verified IR where the assembly
     * would go. */
    FILE *ir_out = NULL;
    if (opt->dump_ir || opt->dump_ssa) {
        ir_out = job->output ? fopen(job->output, "w") : stdout;
        if (!ir_out)
            fatal("cannot open '%s' for writing: %s", job->output, strerror(errno));
    }
    if (ir_out) {
        Dump dump = {ir_out, opt};
        IrSink sink = {dump_func, dump_data, &dump};
        lower_program(prog, &sink);
        close_output(ir_out, job->output);
        return 0;
    }

    FILE *asm_out = job->output ? fopen(job->output, "w") : stdout;
    if (!asm_out)
        fatal("cannot open '%s' for writing: %s", job->output, strerror(errno));
    /* .file names the input as given on the command line (CONTRACT 2.8). */
    Codegen cg = {emit_begin(asm_out, strcmp(job->input, "-") ? job->input : "<stdin>"), 0, opt};
    IrSink sink = {gen_func, gen_data, &cg};
    lower_program(prog, &sink);
    emit_symbols(cg.emitter, prog);
    emit_end(cg.emitter);
    close_output(asm_out, job->output);
    return 0;
}
