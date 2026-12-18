/* Entry point of the compiler phases called by the driver (vault/CONTRACT.md,
 * section 4.1): preprocessing, parsing, lowering to the IR, selection of the
 * MIR, placement of virtual registers and emission of the assembly text. */
#include "mir.h"

#include <errno.h>
#include <string.h>

static void dump_func(IrFunc *f, void *ctx)
{
    if (ctx)
        ir_print_func(ctx, f);
}

static void dump_data(IrData *d, void *ctx)
{
    if (ctx)
        ir_print_data(ctx, d);
}

typedef struct Codegen {
    Emitter *emitter;
    int nfuncs;
    const Options *opt;
} Codegen;

/* -O0 and, until the optimizer of K3 exists, every other level: each
 * virtual register lives in a stack slot. */
static void gen_func(IrFunc *f, void *ctx)
{
    Codegen *cg = ctx;
    MFunc *mf = x86_select(f, cg->nfuncs++);
    x86_spill_all(mf);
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
    /* -fdump-ir writes the verified IR where the assembly would go. */
    FILE *ir_out = NULL;
    if (opt->dump_ir) {
        ir_out = job->output ? fopen(job->output, "w") : stdout;
        if (!ir_out)
            fatal("cannot open '%s' for writing: %s", job->output, strerror(errno));
    }
    if (ir_out) {
        IrSink sink = {dump_func, dump_data, ir_out};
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
