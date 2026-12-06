/* Entry point of the compiler phases called by the driver. */
#include "cincel.h"

int compile_c(const Options *opt, const CompileJob *job)
{
    (void)opt;
    internal_error("%s: C compilation is not implemented yet", job->input);
}
