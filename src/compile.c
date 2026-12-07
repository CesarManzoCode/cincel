/* Entry point of the compiler phases called by the driver. */
#include "cincel.h"

#include <errno.h>
#include <string.h>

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
    (void)prog;
    if (opt->dep_mode != DEP_NONE)
        pp_write_deps(job);
    internal_error("%s: code generation is not implemented yet", job->input);
}
