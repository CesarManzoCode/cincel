#!/usr/bin/env python3
"""Differential testing with Csmith (vault/CONTRACT.md, sections 6 and 7).

    python3 scripts/csmith.py [--seeds A-B] [--jobs N] [--out DIR]
                              [--generator PATH] [--runtime DIR ...] [--gcc PATH]
                              [--compile-timeout S] [--run-timeout S]

For each seed N of 1..5000: `csmith --seed N --no-packed-struct -o p.c`,
compiled with `$CINCEL -O1 -w -fpermissive -I<runtime>` and with
`gcc -O0 -w -I<runtime>` (120 s each), both binaries run with 10 s each. Every process runs with an
RLIMIT_AS of 2 GiB. The classification is the one of scripts/difftest.py.

Prints `CSMITH seeds=S mismatch=M cincel_crash=C timeouts=T gcc_fail=G` and
writes build/verify/csmith.tsv (`seed`, `status`, `detail`). The program and
both outputs of each mismatch or cincel_crash go to
build/verify/csmith-failures/<seed>/.

Without --generator, Csmith is built with cmake from the pristine tree
.cache/src/csmith/ into build/tools/csmith/ if it is not built yet; the
runtime headers are .cache/src/csmith/runtime and the generated ones of
build/tools/csmith/runtime. The other options exist for tests/driver/.

Exit: 0 if mismatch=0 and cincel_crash=0, 1 if not (or if the setup
fails), 77 if a system tool (cmake, make, m4, a C++ compiler, gcc, as, ld)
is missing.
"""

import argparse
import os
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import difftest as dt  # noqa: E402

SEEDS = "1-5000"
# Csmith's code compares pointers to distinct types and assigns between
# incompatible pointers, which gcc only warns about; -fpermissive turns them
# into warnings in cincel too (CONTRACT section 7 and D29).
CINCEL_FLAGS = ["-fpermissive"]
HEADER = ["seed", "status", "detail"]


def main():
    ap = argparse.ArgumentParser(description="Csmith against gcc -O0.")
    ap.add_argument("--seeds", default=SEEDS)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--out", default=dt.VERIFY)
    ap.add_argument("--generator")
    ap.add_argument("--runtime", action="append")
    ap.add_argument("--gcc", default="gcc")
    ap.add_argument("--compile-timeout", type=float, default=dt.COMPILE_TIMEOUT)
    ap.add_argument("--run-timeout", type=float, default=dt.RUN_TIMEOUT)
    args = ap.parse_args()
    seeds = dt.parse_seeds(args.seeds)
    out_dir = os.path.abspath(args.out)
    cincel = dt.cincel_path()

    try:
        dt.check_common(args.gcc, cincel)
        generator = args.generator and os.path.abspath(args.generator)
        if not generator:
            generator = dt.build_generator("csmith", os.path.join("src", "csmith"), ["m4"])
    except (dt.Missing, dt.Broken) as e:
        return dt.report_setup_error("csmith.py", e)
    runtime = args.runtime or [os.path.join(dt.CACHE_SRC, "csmith", "runtime"),
                               os.path.join(dt.TOOLS, "csmith", "runtime")]
    flags = []
    for d in runtime:
        flags += ["-I", os.path.abspath(d)]
    dt.limit_memory()

    def one_seed(seed):
        with tempfile.TemporaryDirectory(prefix="csmith-%d-" % seed) as work:
            g = dt.run([generator, "--seed", str(seed), "--no-packed-struct", "-o", "p.c"], work,
                       dt.GEN_TIMEOUT)
            if g.timed_out:
                return (seed, "timeout", "csmith: time out")
            if not g.ok or not os.path.isfile(os.path.join(work, "p.c")):
                return (seed, "gcc_fail", "csmith: " + g.describe())
            status, detail, _, outputs = dt.compare(work, ["p.c"], args.gcc, cincel, flags,
                                                    args.compile_timeout, args.run_timeout,
                                                    CINCEL_FLAGS)
            if status in ("mismatch", "cincel_crash"):
                dest = dt.save_discrepancy(out_dir, "csmith", seed, work, ["p.c"], outputs)
                detail += " (saved in %s)" % dest
            return (seed, status, detail)

    rows = dt.run_seeds(seeds, args.jobs, one_seed)
    dt.write_tsv(os.path.join(out_dir, "csmith.tsv"), HEADER, rows)
    c = {k: dt.count(rows, k) for k in ("mismatch", "cincel_crash", "timeout", "gcc_fail")}
    print("CSMITH seeds=%d mismatch=%d cincel_crash=%d timeouts=%d gcc_fail=%d"
          % (len(rows), c["mismatch"], c["cincel_crash"], c["timeout"], c["gcc_fail"]), flush=True)
    return 0 if c["mismatch"] == 0 and c["cincel_crash"] == 0 else 1


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import harnesslock  # noqa: E402
    if not any(a == "--out" or a.startswith("--out=") for a in sys.argv[1:]):  # an --out of its own shares nothing
        harnesslock.hold("csmith")
    sys.exit(main())
