/* Entry point of the compiler phases called by the driver. */
#include "ir.h"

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
    if (opt->dep_mode != DEP_NONE)
        pp_write_deps(job);
    /* -fdump-ir writes the verified IR where the assembly would go. */
    FILE *ir_out = NULL;
    if (opt->dump_ir) {
        ir_out = job->output ? fopen(job->output, "w") : stdout;
        if (!ir_out)
            fatal("cannot open '%s' for writing: %s", job->output, strerror(errno));
    }
    IrSink sink = {dump_func, dump_data, ir_out};
    lower_program(prog, &sink);
    if (ir_out) {
        if (ir_out == stdout ? fflush(ir_out) != 0 : fclose(ir_out) != 0)
            fatal("cannot write '%s': %s", job->output ? job->output : "standard output",
                  strerror(errno));
        return 0;
    }
    internal_error("%s: code generation is not implemented yet", job->input);
}
