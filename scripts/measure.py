#!/usr/bin/env python3
"""Performance measurement (vault/CONTRACT.md, section 8; decisions D11, D12).

    python3 scripts/measure.py [--out FILE] [--programs P,...] [--compilers C,...]

Builds the five fixed programs with the six compilers in build/measure/,
unit by unit, and writes build/measure/measure.json with the schema
`cincel-measure/1`:

- programs: speedtest1 (SQLite 3.54.1 amalgamation plus test/speedtest1.c;
  load `--size 25 --memdb`), lua (Lua 5.4.9 sources but luac.c, with
  -DLUA_USE_POSIX; load `lua -e"_U=true" constructs.lua` in a copy of the
  official tests directory), zlib (zlib 1.4 sources plus test/minigzip.c;
  load: compress with -9 and decompress the amalgamation's sqlite3.c),
  bzip2 (bzip2 1.0.8; load: `-9 -c` and `-d -c` on the same file) and
  cincel (its own sources; load `cincel -O2 -S sqlite3.c -o /dev/null`);
- compilers: `$CINCEL -O2`, `gcc -O0`, `gcc -O2`, `clang -O0`, `clang -O2`
  and `tcc`, without -std and with the same definitions per program;
- per cell: compile_s (5 repetitions of the wall time of compiling every
  unit to an object, one after the other, without linking), run_s (one
  discarded warm-up run and 5 repetitions under `taskset -c 2`),
  binary_bytes (size of a copy after `strip --strip-all`) and
  compiler_maxrss_kib (maximum of the compiler's process tree, by
  os.wait4, over every unit and repetition).

Every run checks its output so that a broken binary is never timed:
speedtest1 must exit 0 and print its TOTAL line, lua must print `OK` last,
zlib and bzip2 must give back the original file byte for byte (cmp), and
the warm-up run of each cincel writes its assembly to a file that must be
identical to the one $CINCEL writes for sqlite3.c.

The `instructions` and `perf_cycles_u` blocks are left pending here and
filled by scripts/instructions.sh and scripts/perfstat.sh.

Exit: 0 if every cell was built, run and checked; 1 if not (the cell then
has an `error` instead of numbers); 77 if a system tool is missing.
"""

import argparse
import filecmp
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = os.path.join(ROOT, ".cache", "src")
OUT_DIR = os.path.join(ROOT, "build", "measure")
SCHEMA = "cincel-measure/1"

PROGRAMS = ["speedtest1", "lua", "zlib", "bzip2", "cincel"]
COMPILERS = ["cincel", "gcc-O0", "gcc-O2", "clang-O0", "clang-O2", "tcc"]
REPS = 5
CPU = "2"
COMPILE_TIMEOUT = 1800
RUN_TIMEOUT = 600

AMALGAMATION = os.path.join(CACHE, "sqlite-amalgamation-3540100")
SQLITE_SRC = os.path.join(CACHE, "sqlite-src-3540100")
LUA = os.path.join(CACHE, "lua-5.4.9")
LUA_TESTS = os.path.join(CACHE, "lua-5.4.9-tests")
ZLIB = os.path.join(CACHE, "zlib-1.4")
BZIP2 = os.path.join(CACHE, "bzip2-1.0.8")

BZIP2_UNITS = ["blocksort.c", "huffman.c", "crctable.c", "randtable.c", "compress.c",
               "decompress.c", "bzlib.c", "bzip2.c"]

# Same definitions for every compiler of a program (section 8). zlib's
# ./configure turns `#if HAVE_UNISTD_H-0` and `#if HAVE_STDARG_H-0` of
# zconf.h into `#if 1` on Linux; the measurement compiles the pristine
# zconf.h, so it passes both as definitions. Without HAVE_UNISTD_H, zconf.h
# does not include <unistd.h> and gzlib.c calls lseek without a declaration,
# which every compiler but tcc rejects.
DEFINES = {
    "speedtest1": [],
    "lua": ["-DLUA_USE_POSIX"],
    "zlib": ["-DHAVE_UNISTD_H=1", "-DHAVE_STDARG_H=1"],
    "bzip2": ["-D_FILE_OFFSET_BITS=64"],
    "cincel": [],
}

TOOLS_NEEDED = ["gcc", "clang", "tcc", "as", "ld", "strip", "taskset"]


class Failure(Exception):
    pass


def cincel_path():
    c = os.environ.get("CINCEL", os.path.join("build", "cincel"))
    if os.sep in c:
        return os.path.abspath(c)
    found = shutil.which(c)
    return found if found else os.path.join(ROOT, "build", c)


def compiler_argv(name, cincel):
    return {
        "cincel": [cincel, "-O2"],
        "gcc-O0": ["gcc", "-O0"],
        "gcc-O2": ["gcc", "-O2"],
        "clang-O0": ["clang", "-O0"],
        "clang-O2": ["clang", "-O2"],
        "tcc": ["tcc"],
    }[name]


def clean_env():
    env = dict(os.environ)
    for var in ("MAKEFLAGS", "MFLAGS", "MAKELEVEL", "CPATH", "C_INCLUDE_PATH"):
        env.pop(var, None)
    env["LC_ALL"] = "C"
    return env


def timed(argv, cwd, timeout, stdin=None, stdout=None, env=None):
    """Runs argv; returns (exit status, max_rss_kib of its tree, seconds, stderr)."""
    fin = open(stdin, "rb") if stdin else subprocess.DEVNULL
    fout = open(stdout, "wb") if stdout else subprocess.DEVNULL
    errpath = os.path.join(cwd, ".stderr")
    ferr = open(errpath, "wb")
    try:
        start = time.perf_counter()
        proc = subprocess.Popen(argv, cwd=cwd, env=env or clean_env(), stdin=fin,
                                stdout=fout, stderr=ferr)
        # A blocking wait4 keeps the timing exact; a timer kills a process
        # that runs too long.
        timer = threading.Timer(timeout, proc.kill)
        timer.start()
        try:
            _, wstatus, rusage = os.wait4(proc.pid, 0)
        finally:
            timer.cancel()
        seconds = time.perf_counter() - start
        if seconds >= timeout:
            raise Failure("%s: timed out after %d s" % (" ".join(argv[:3]), timeout))
    finally:
        for f in (fin, fout):
            if f is not subprocess.DEVNULL:
                f.close()
        ferr.close()
    proc.returncode = os.waitstatus_to_exitcode(wstatus)
    with open(errpath, "rb") as f:
        err = f.read().decode("utf-8", "replace")
    return proc.returncode, rusage.ru_maxrss, seconds, err


# ------------------------------------------------------------------ sources

def prepare_sources(program, src_dir):
    """Copies the program's sources to src_dir; returns the list of units."""
    shutil.rmtree(src_dir, ignore_errors=True)
    os.makedirs(src_dir)
    if program == "speedtest1":
        for name in ("sqlite3.c", "sqlite3.h", "sqlite3ext.h"):
            shutil.copy(os.path.join(AMALGAMATION, name), src_dir)
        shutil.copy(os.path.join(SQLITE_SRC, "test", "speedtest1.c"), src_dir)
        return ["sqlite3.c", "speedtest1.c"]
    if program == "lua":
        src = os.path.join(LUA, "src")
        for name in sorted(os.listdir(src)):
            if name.endswith((".c", ".h")):
                shutil.copy(os.path.join(src, name), src_dir)
        return sorted(n for n in os.listdir(src_dir) if n.endswith(".c") and n != "luac.c")
    if program == "zlib":
        for name in sorted(os.listdir(ZLIB)):
            if name.endswith((".c", ".h")):
                shutil.copy(os.path.join(ZLIB, name), src_dir)
        shutil.copy(os.path.join(ZLIB, "test", "minigzip.c"), src_dir)
        return sorted(n for n in os.listdir(src_dir) if n.endswith(".c"))
    if program == "bzip2":
        for name in sorted(os.listdir(BZIP2)):
            if name.endswith((".c", ".h")):
                shutil.copy(os.path.join(BZIP2, name), src_dir)
        return list(BZIP2_UNITS)
    if program == "cincel":
        src = os.path.join(ROOT, "src")
        for name in sorted(os.listdir(src)):
            if name.endswith((".c", ".h")):
                shutil.copy(os.path.join(src, name), src_dir)
        return sorted(n for n in os.listdir(src_dir) if n.endswith(".c"))
    raise ValueError(program)


def check_sources():
    for path in (os.path.join(AMALGAMATION, "sqlite3.c"),
                 os.path.join(SQLITE_SRC, "test", "speedtest1.c"),
                 os.path.join(LUA, "src", "lua.c"), os.path.join(LUA_TESTS, "constructs.lua"),
                 os.path.join(ZLIB, "test", "minigzip.c"), os.path.join(BZIP2, "bzip2.c")):
        if not os.path.isfile(path):
            raise Failure("%s is missing (run make fetch)" % os.path.relpath(path, ROOT))


# ------------------------------------------------------------------ build

def build(program, compiler, argv, src_dir, cell_dir, units):
    """Compiles every unit REPS times and links; returns the cell's build data."""
    obj_dir = os.path.join(cell_dir, "obj")
    shutil.rmtree(cell_dir, ignore_errors=True)
    os.makedirs(obj_dir)
    defs = DEFINES[program]
    compile_s, maxrss = [], 0
    for _ in range(REPS):
        total = 0.0
        for unit in units:
            obj = os.path.join(obj_dir, unit[:-2] + ".o")
            cmd = argv + defs + ["-c", os.path.join(src_dir, unit), "-o", obj]
            rc, rss, secs, err = timed(cmd, src_dir, COMPILE_TIMEOUT)
            if rc != 0:
                raise Failure("%s failed to compile %s (exit %s): %s"
                              % (compiler, unit, rc, err.strip()[-300:]))
            total += secs
            maxrss = max(maxrss, rss)
        compile_s.append(total)
    exe = os.path.join(cell_dir, program)
    objs = [os.path.join(obj_dir, u[:-2] + ".o") for u in units]
    rc, _, _, err = timed(argv + objs + ["-o", exe, "-lm"], cell_dir, COMPILE_TIMEOUT)
    if rc != 0 or not os.path.isfile(exe):
        raise Failure("%s failed to link %s (exit %s): %s" % (compiler, program, rc, err.strip()[-300:]))
    return exe, compile_s, maxrss


def stripped_size(exe, scratch):
    copy = os.path.join(scratch, "stripped")
    shutil.copy(exe, copy)
    rc = subprocess.call(["strip", "--strip-all", copy], stdin=subprocess.DEVNULL)
    if rc != 0:
        raise Failure("strip --strip-all failed on %s" % exe)
    size = os.path.getsize(copy)
    os.remove(copy)
    return size


# ------------------------------------------------------------------ loads

def pinned(argv):
    return ["taskset", "-c", CPU] + argv


def run_load(program, exe, run_dir, warmup, reference):
    """Runs the program's load once, checks its output; returns seconds."""
    if program == "speedtest1":
        out = os.path.join(run_dir, "speedtest1.out")
        rc, _, secs, err = timed(pinned([exe, "--size", "25", "--memdb"]), run_dir, RUN_TIMEOUT,
                                 stdout=out)
        if rc != 0:
            raise Failure("speedtest1 exited %s: %s" % (rc, err.strip()[-300:]))
        with open(out, errors="replace") as f:
            if not re.search(r"^\s*TOTAL\b", f.read(), re.M):
                raise Failure("speedtest1 did not print its TOTAL line")
        return secs
    if program == "lua":
        tests = os.path.join(run_dir, "tests")
        out = os.path.join(run_dir, "lua.out")
        rc, _, secs, err = timed(pinned([exe, "-e_U=true", "constructs.lua"]), tests, RUN_TIMEOUT,
                                 stdout=out)
        if rc != 0:
            raise Failure("lua constructs.lua exited %s: %s" % (rc, err.strip()[-300:]))
        with open(out, errors="replace") as f:
            lines = f.read().split()
        if not lines or lines[-1] != "OK":
            raise Failure("lua constructs.lua did not print OK last")
        return secs
    if program in ("zlib", "bzip2"):
        packed = os.path.join(run_dir, "sqlite3.c.z")
        back = os.path.join(run_dir, "sqlite3.c.back")
        if program == "zlib":
            first = ([exe, "-9"], reference, packed)
            second = ([exe, "-d"], packed, back)
        else:
            first = ([exe, "-9", "-c", reference], None, packed)
            second = ([exe, "-d", "-c", packed], None, back)
        total = 0.0
        for argv, stdin, stdout in (first, second):
            rc, _, secs, err = timed(pinned(argv), run_dir, RUN_TIMEOUT, stdin=stdin, stdout=stdout)
            if rc != 0:
                raise Failure("%s %s exited %s: %s" % (program, " ".join(argv[1:3]), rc,
                                                       err.strip()[-300:]))
            total += secs
        if not filecmp.cmp(reference, back, shallow=False):
            raise Failure("%s: the decompressed file differs from sqlite3.c (cmp)" % program)
        return total
    if program == "cincel":
        sqlite3 = os.path.join(AMALGAMATION, "sqlite3.c")
        target = os.path.join(run_dir, "sqlite3.s") if warmup else "/dev/null"
        rc, _, secs, err = timed(pinned([exe, "-O2", "-S", sqlite3, "-o", target]), run_dir,
                                 RUN_TIMEOUT)
        if rc != 0:
            raise Failure("cincel -O2 -S sqlite3.c exited %s: %s" % (rc, err.strip()[-300:]))
        if warmup and not filecmp.cmp(target, reference, shallow=False):
            raise Failure("cincel built by this compiler writes a different sqlite3.s than $CINCEL")
        return secs
    raise ValueError(program)


def measure_cell(program, compiler, cincel, src_dir, units, reference):
    cell_dir = os.path.join(OUT_DIR, program, compiler)
    exe, compile_s, maxrss = build(program, compiler, compiler_argv(compiler, cincel), src_dir,
                                   cell_dir, units)
    run_dir = os.path.join(cell_dir, "run")
    os.makedirs(run_dir)
    if program == "lua":
        shutil.copytree(LUA_TESTS, os.path.join(run_dir, "tests"))
    run_load(program, exe, run_dir, True, reference)
    run_s = [run_load(program, exe, run_dir, False, reference) for _ in range(REPS)]
    return {
        "compile_s": [round(x, 6) for x in compile_s],
        "run_s": [round(x, 6) for x in run_s],
        "binary_bytes": stripped_size(exe, run_dir),
        "compiler_maxrss_kib": maxrss,
        "binary": os.path.relpath(exe, ROOT),
    }


# ------------------------------------------------------------------ metadata

def first_line(argv):
    try:
        p = subprocess.run(argv, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=60)
    except (OSError, subprocess.TimeoutExpired):
        return "missing"
    text = p.stdout.decode("utf-8", "replace").strip()
    return text.splitlines()[0].strip() if text else "missing"


def tool_versions(cincel):
    return {
        "cincel": first_line([cincel, "--version"]),
        "gcc": first_line(["gcc", "--version"]),
        "clang": first_line(["clang", "--version"]),
        "tcc": first_line(["tcc", "-v"]),
        "as": first_line(["as", "--version"]),
        "ld": first_line(["ld", "--version"]),
        "glibc": first_line(["ldd", "--version"]),
        "valgrind": first_line(["valgrind", "--version"]),
        "perf": first_line(["perf", "--version"]),
    }


def machine():
    cpu = platform.processor() or "unknown"
    try:
        with open("/proc/cpuinfo") as f:
            m = re.search(r"^model name\s*:\s*(.+)$", f.read(), re.M)
            if m:
                cpu = m.group(1).strip()
    except OSError:
        pass
    mem = 0
    try:
        with open("/proc/meminfo") as f:
            m = re.search(r"^MemTotal:\s*(\d+)\s*kB", f.read(), re.M)
            if m:
                mem = int(m.group(1))
    except OSError:
        pass
    return {"cpu": cpu, "kernel": platform.release(), "mem_kib": mem}


def write_json(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(data, f, indent=1, sort_keys=False)
        f.write("\n")
    os.replace(tmp, path)


# ------------------------------------------------------------------ main

def main():
    ap = argparse.ArgumentParser(description="Performance measurement of section 8.")
    ap.add_argument("--out", default=os.path.join(OUT_DIR, "measure.json"))
    ap.add_argument("--programs", default=",".join(PROGRAMS))
    ap.add_argument("--compilers", default=",".join(COMPILERS))
    args = ap.parse_args()
    programs = [p for p in args.programs.split(",") if p]
    compilers = [c for c in args.compilers.split(",") if c]
    if set(programs) - set(PROGRAMS) or set(compilers) - set(COMPILERS):
        print("measure.py: unknown program or compiler", file=sys.stderr)
        return 2

    cincel = cincel_path()
    missing = [t for t in TOOLS_NEEDED if not shutil.which(t)]
    if missing:
        print("measure.py: missing tool: %s" % " ".join(missing), file=sys.stderr)
        return 77
    if not os.access(cincel, os.X_OK):
        print("measure.py: FAIL: %s is not an executable (run make first)" % cincel, file=sys.stderr)
        return 1
    try:
        check_sources()
    except Failure as e:
        print("measure.py: FAIL: %s" % e, file=sys.stderr)
        return 1

    os.makedirs(OUT_DIR, exist_ok=True)
    reference = os.path.join(AMALGAMATION, "sqlite3.c")
    # What the cincel under test writes for sqlite3.c: every cincel built
    # for the measurement must write exactly the same assembly.
    ref_dir = os.path.join(OUT_DIR, "reference")
    shutil.rmtree(ref_dir, ignore_errors=True)
    os.makedirs(ref_dir)
    cincel_ref = os.path.join(ref_dir, "sqlite3.s")
    rc, _, _, err = timed([cincel, "-O2", "-S", reference, "-o", cincel_ref], ref_dir, RUN_TIMEOUT)
    if rc != 0:
        print("measure.py: FAIL: $CINCEL -O2 -S sqlite3.c exited %s: %s" % (rc, err.strip()[-300:]),
              file=sys.stderr)
        return 1

    results, failed = {}, []
    for program in programs:
        src_dir = os.path.join(OUT_DIR, "src", program)
        units = prepare_sources(program, src_dir)
        results[program] = {}
        for compiler in compilers:
            ref = cincel_ref if program == "cincel" else reference
            try:
                cell = measure_cell(program, compiler, cincel, src_dir, units, ref)
                print("MEASURE %s %s compile_s=%.3f run_s=%.3f binary_bytes=%d maxrss_kib=%d" % (
                    program, compiler, sorted(cell["compile_s"])[REPS // 2],
                    sorted(cell["run_s"])[REPS // 2], cell["binary_bytes"],
                    cell["compiler_maxrss_kib"]), flush=True)
            except Failure as e:
                cell = {"error": str(e)}
                failed.append("%s/%s" % (program, compiler))
                print("MEASURE %s %s FAIL: %s" % (program, compiler, e), flush=True)
            results[program][compiler] = cell

    pending = lambda script: {"status": 1, "reason": "not measured yet: run %s" % script}
    data = {
        "schema": SCHEMA,
        "machine": machine(),
        "tools": tool_versions(cincel),
        "programs": programs,
        "compilers": compilers,
        "results": results,
        "instructions": pending("scripts/instructions.sh"),
        "perf_cycles_u": pending("scripts/perfstat.sh"),
    }
    write_json(os.path.abspath(args.out), data)
    print("measure.py: wrote %s" % os.path.relpath(os.path.abspath(args.out), ROOT))
    if failed:
        print("measure.py: FAIL: %d cells failed: %s" % (len(failed), " ".join(failed)), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import harnesslock  # noqa: E402
    harnesslock.hold("measure")
    sys.exit(main())
