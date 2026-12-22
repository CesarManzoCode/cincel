#!/usr/bin/env python3
"""Differential testing with YARPGen (vault/CONTRACT.md, sections 6 and 7).

    python3 scripts/yarpgen.py [--seeds A-B] [--jobs N] [--out DIR]
                               [--generator PATH] [--gcc PATH]
                               [--compile-timeout S] [--run-timeout S]

For each seed N of 1..2000: `yarpgen --seed=N --std=c --emit-align-attr=none
--emit-pragmas=none -o <dir>`; if the generated code (init.h, driver.c and
func.c) is larger than 256 KiB the seed is `oversize` and is not compiled;
otherwise driver.c and func.c are compiled with `$CINCEL -O1 -w` and with
`gcc -O0 -w` (120 s each) and both binaries run with 10 s each. Every
process runs with an RLIMIT_AS of 2 GiB and at most 6 seeds run at once
(one process each at a time). The classification is the one of
scripts/difftest.py.

Prints `YARPGEN seeds=Y mismatch=M cincel_crash=C oversize=O timeouts=T
gcc_fail=G max_rss_mib=R` and writes build/verify/yarpgen.tsv (`seed`,
`status`, `detail`, `max_rss_kib`); max_rss_kib is the largest resident
memory of the processes of the seed (generator, compilers, binaries) and R
the largest of all seeds, rounded up to MiB. The program and both outputs of
each mismatch or cincel_crash go to build/verify/yarpgen-failures/<seed>/.

Without --generator, YARPGen is built with cmake from the pristine tree
.cache/src/yarpgen/ into build/tools/yarpgen/ if it is not built yet. The
other options exist for tests/driver/.

Exit: 0 if mismatch=0 and cincel_crash=0, 1 if not (or if the setup
fails), 77 if a system tool (cmake, make, a C++ compiler, gcc, as, ld) is
missing.
"""

import argparse
import os
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import difftest as dt  # noqa: E402

SEEDS = "1-2000"
MAX_JOBS = 6
MAX_BYTES = 256 * 1024
GENERATED = ["init.h", "driver.c", "func.c"]
SOURCES = ["driver.c", "func.c"]
HEADER = ["seed", "status", "detail", "max_rss_kib"]


def main():
    ap = argparse.ArgumentParser(description="YARPGen against gcc -O0.")
    ap.add_argument("--seeds", default=SEEDS)
    ap.add_argument("--jobs", type=int, default=MAX_JOBS)
    ap.add_argument("--out", default=dt.VERIFY)
    ap.add_argument("--generator")
    ap.add_argument("--gcc", default="gcc")
    ap.add_argument("--compile-timeout", type=float, default=dt.COMPILE_TIMEOUT)
    ap.add_argument("--run-timeout", type=float, default=dt.RUN_TIMEOUT)
    args = ap.parse_args()
    seeds = dt.parse_seeds(args.seeds)
    jobs = max(1, min(args.jobs, MAX_JOBS))
    out_dir = os.path.abspath(args.out)
    cincel = dt.cincel_path()

    try:
        dt.check_common(args.gcc, cincel)
        generator = args.generator and os.path.abspath(args.generator)
        if not generator:
            generator = dt.build_generator("yarpgen", "yarpgen", [])
    except (dt.Missing, dt.Broken) as e:
        return dt.report_setup_error("yarpgen.py", e)
    dt.limit_memory()

    def one_seed(seed):
        with tempfile.TemporaryDirectory(prefix="yarpgen-%d-" % seed) as work:
            g = dt.run([generator, "--seed=%d" % seed, "--std=c", "--emit-align-attr=none",
                        "--emit-pragmas=none", "-o", work], work, dt.GEN_TIMEOUT)
            if g.timed_out:
                return (seed, "timeout", "yarpgen: time out", g.rss_kib)
            missing = [n for n in GENERATED if not os.path.isfile(os.path.join(work, n))]
            if not g.ok or missing:
                return (seed, "gcc_fail", "yarpgen: %s%s" % (
                    g.describe(), (", missing " + " ".join(missing)) if missing else ""), g.rss_kib)
            size = sum(os.path.getsize(os.path.join(work, n)) for n in GENERATED)
            if size > MAX_BYTES:
                return (seed, "oversize", "%d bytes" % size, g.rss_kib)
            status, detail, rss, outputs = dt.compare(work, SOURCES, args.gcc, cincel, [],
                                                      args.compile_timeout, args.run_timeout)
            if status in ("mismatch", "cincel_crash"):
                dest = dt.save_discrepancy(out_dir, "yarpgen", seed, work, GENERATED, outputs)
                detail += " (saved in %s)" % dest
            return (seed, status, detail, max(rss, g.rss_kib))

    rows = dt.run_seeds(seeds, jobs, one_seed)
    dt.write_tsv(os.path.join(out_dir, "yarpgen.tsv"), HEADER, rows)
    c = {k: dt.count(rows, k)
         for k in ("mismatch", "cincel_crash", "oversize", "timeout", "gcc_fail")}
    max_kib = max([r[3] for r in rows] or [0])
    print("YARPGEN seeds=%d mismatch=%d cincel_crash=%d oversize=%d timeouts=%d gcc_fail=%d "
          "max_rss_mib=%d" % (len(rows), c["mismatch"], c["cincel_crash"], c["oversize"],
                              c["timeout"], c["gcc_fail"], (max_kib + 1023) // 1024), flush=True)
    return 0 if c["mismatch"] == 0 and c["cincel_crash"] == 0 else 1


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import harnesslock  # noqa: E402
    if not any(a == "--out" or a.startswith("--out=") for a in sys.argv[1:]):  # an --out of its own shares nothing
        harnesslock.hold("yarpgen")
    sys.exit(main())
