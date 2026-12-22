"""Shared machinery of scripts/csmith.py and scripts/yarpgen.py.

Differential testing against gcc -O0 (vault/CONTRACT.md, sections 6 and 7):
building the pinned generator with cmake in build/tools/, running processes
with a time limit, RLIMIT_AS and their maximum resident memory, classifying
one seed, saving discrepancies and writing the raw TSV.

Classification of one seed (`status`, in this order):

- `gcc_fail`: the reference side did not give a program to compare: the
  generator failed (status or signal), gcc -O0 did not compile it (status,
  signal or time), or the gcc binary died by a signal.
- `cincel_crash`: gcc compiled the program and cincel -O1 did not (signal,
  time out or status other than 0).
- `timeout`: the generator, or either binary, ran past its time limit.
- `mismatch`: both binaries ended and their standard output or exit status
  differ, or the cincel binary died by a signal and the gcc one did not.
- `ok`: otherwise.

Each process runs in a session of its own; at its time limit the whole
process group is killed. Memory is ru_maxrss of os.wait4, which covers the
process and the descendants it waited for.
"""

import os
import resource
import shutil
import signal
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE_SRC = os.path.join(ROOT, ".cache", "src")
TOOLS = os.path.join(ROOT, "build", "tools")
VERIFY = os.path.join(ROOT, "build", "verify")

PINS = {
    "csmith": "0cdc710315cfee9035e22ef4363ca479270d1934",
    "yarpgen": "95bbeab657f1dbcbc37d3b55c6f06455aed02b54",
}

AS_LIMIT = 2 * 1024 * 1024 * 1024
COMPILE_TIMEOUT = 120
RUN_TIMEOUT = 10
GEN_TIMEOUT = 120

EXIT_MISSING = 77


class Missing(Exception):
    """A system tool is missing: the harness exits with 77."""


class Broken(Exception):
    """The setup cannot be done (missing cache, failed build): exit 1."""


def cincel_path():
    path = os.environ.get("CINCEL", os.path.join(ROOT, "build", "cincel"))
    return os.path.abspath(path) if os.sep in path else path


def clean_field(s):
    return " ".join(s.replace("\t", " ").split())


# ------------------------------------------------------------------ processes

class Result:
    """Outcome of one process: status (None on time out), signal, rss."""

    def __init__(self, status, sig, timed_out, rss_kib, out, err):
        self.status = status
        self.signal = sig
        self.timed_out = timed_out
        self.rss_kib = rss_kib
        self.out = out
        self.err = err

    @property
    def ok(self):
        return not self.timed_out and self.signal is None and self.status == 0

    def describe(self):
        if self.timed_out:
            return "time out"
        if self.signal is not None:
            return "signal %d" % self.signal
        return "status %d" % self.status


def limit_memory():
    """RLIMIT_AS of 2 GiB on this process; every process it starts inherits
    its own limit of 2 GiB (limits are per process, not shared). Set once in
    the parent instead of in preexec_fn, which is unsafe with threads."""
    soft, hard = resource.getrlimit(resource.RLIMIT_AS)
    limit = AS_LIMIT if hard == resource.RLIM_INFINITY else min(AS_LIMIT, hard)
    resource.setrlimit(resource.RLIMIT_AS, (limit, limit))


def run(argv, cwd, timeout, env=None):
    """Runs argv (with the inherited RLIMIT_AS), stdin from /dev/null and stdout/stderr
    captured through files; kills the process group at the time limit."""
    out_path = os.path.join(cwd, ".stdout")
    err_path = os.path.join(cwd, ".stderr")
    with open(out_path, "wb") as out, open(err_path, "wb") as err:
        try:
            proc = subprocess.Popen(argv, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                    stdout=out, stderr=err, start_new_session=True)
        except OSError as e:
            return Result(127, None, False, 0, b"", str(e).encode())
        deadline = time.monotonic() + timeout
        timed_out = False
        pause = 0.002
        while True:
            pid, wstatus, rusage = os.wait4(proc.pid, os.WNOHANG)
            if pid:
                break
            if time.monotonic() >= deadline:
                timed_out = True
                # The child is not reaped yet, so its group id is still ours.
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                _, wstatus, rusage = os.wait4(proc.pid, 0)
                break
            time.sleep(pause)
            pause = min(pause * 2, 0.05)
        proc.returncode = os.waitstatus_to_exitcode(wstatus)
    with open(out_path, "rb") as f:
        data_out = f.read()
    with open(err_path, "rb") as f:
        data_err = f.read()
    os.unlink(out_path)
    os.unlink(err_path)
    code = proc.returncode
    sig = -code if code < 0 and not timed_out else None
    return Result(None if timed_out else (code if code >= 0 else None), sig, timed_out,
                  rusage.ru_maxrss, data_out, data_err)


# ------------------------------------------------------------------ generator build

def build_generator(name, exe_rel, needs):
    """Builds the pinned generator with cmake into build/tools/<name>/ from
    the pristine tree .cache/src/<name>/; returns the path of the executable."""
    src = os.path.join(CACHE_SRC, name)
    if not os.path.isfile(os.path.join(src, "CMakeLists.txt")):
        raise Broken("%s is missing (run make fetch)" % src)
    bld = os.path.join(TOOLS, name)
    exe = os.path.join(bld, exe_rel)
    stamp = os.path.join(bld, ".built-" + PINS[name])
    if os.path.isfile(stamp) and os.access(exe, os.X_OK):
        return exe
    for tool in ["cmake", "make"] + needs:
        if shutil.which(tool) is None:
            raise Missing("missing tool: " + tool)
    if not (shutil.which("c++") or shutil.which("g++")):
        raise Missing("missing tool: a C++ compiler (c++ or g++)")
    shutil.rmtree(bld, ignore_errors=True)
    os.makedirs(bld)
    log = os.path.join(bld, "build.log")
    configure = ["cmake", "-S", src, "-B", bld, "-DCMAKE_BUILD_TYPE=Release",
                 "-DCMAKE_DISABLE_FIND_PACKAGE_Git=TRUE"]
    build = ["cmake", "--build", bld, "-j", str(os.cpu_count() or 1)]
    with open(log, "wb") as out:
        for argv in (configure, build):
            rc = subprocess.call(argv, cwd=bld, stdin=subprocess.DEVNULL, stdout=out,
                                 stderr=subprocess.STDOUT)
            if rc != 0:
                raise Broken("%s failed with %d (see %s)" % (" ".join(argv[:2]), rc, log))
    if not os.access(exe, os.X_OK):
        raise Broken("%s was not produced (see %s)" % (exe, log))
    open(stamp, "w").close()
    return exe


# ------------------------------------------------------------------ one seed

def compare(work, sources, gcc, cincel, flags, compile_timeout, run_timeout, cincel_flags=()):
    """Compiles sources (relative to work) with gcc -O0 and cincel -O1 and
    runs both binaries. `flags` go to both compilers, `cincel_flags` only to
    cincel (Csmith passes -fpermissive, CONTRACT section 7). Returns (status, detail, rss_kib, outputs) where
    outputs maps a name to bytes for saving a discrepancy."""
    rss = 0
    outputs = {}
    g = run([gcc, "-O0", "-w"] + flags + sources + ["-o", "gcc.exe"], work, compile_timeout)
    rss = max(rss, g.rss_kib)
    if not g.ok:
        return "gcc_fail", "gcc compile: " + g.describe(), rss, outputs
    c = run([cincel, "-O1", "-w"] + list(cincel_flags) + flags + sources + ["-o", "cincel.exe"], work, compile_timeout)
    rss = max(rss, c.rss_kib)
    outputs["cincel.stderr"] = c.err
    if not c.ok:
        first = c.err.decode("utf-8", "replace").strip().splitlines()
        detail = "cincel compile: " + c.describe()
        if first:
            detail += ": " + first[0][:200]
        return "cincel_crash", detail, rss, outputs
    gr = run([os.path.join(work, "gcc.exe")], work, run_timeout)
    rss = max(rss, gr.rss_kib)
    outputs["gcc.out"] = gr.out + b"\n-- exit: " + gr.describe().encode() + b"\n"
    if gr.timed_out:
        return "timeout", "gcc binary: time out", rss, outputs
    if gr.signal is not None:
        return "gcc_fail", "gcc binary: signal %d" % gr.signal, rss, outputs
    cr = run([os.path.join(work, "cincel.exe")], work, run_timeout)
    rss = max(rss, cr.rss_kib)
    outputs["cincel.out"] = cr.out + b"\n-- exit: " + cr.describe().encode() + b"\n"
    if cr.timed_out:
        return "timeout", "cincel binary: time out", rss, outputs
    if cr.signal is not None:
        return "mismatch", "cincel binary: signal %d" % cr.signal, rss, outputs
    if cr.status != gr.status:
        return "mismatch", "exit status %d vs gcc %d" % (cr.status, gr.status), rss, outputs
    if cr.out != gr.out:
        return "mismatch", "standard output differs", rss, outputs
    return "ok", "", rss, outputs


def save_discrepancy(out_dir, kind, seed, work, sources, outputs):
    """Copies the program and both outputs to <out_dir>/<kind>-failures/<seed>/."""
    dest = os.path.join(out_dir, kind + "-failures", str(seed))
    shutil.rmtree(dest, ignore_errors=True)
    os.makedirs(dest)
    for name in sources:
        path = os.path.join(work, name)
        if os.path.isfile(path):
            shutil.copy(path, os.path.join(dest, name))
    for name, data in outputs.items():
        with open(os.path.join(dest, name), "wb") as f:
            f.write(data)
    return dest


def parse_seeds(text):
    """'A-B' or 'N' -> list of seeds."""
    if "-" in text:
        a, b = text.split("-", 1)
        first, last = int(a), int(b)
    else:
        first = last = int(text)
    if first < 1 or last < first:
        raise ValueError("bad seed range %r" % text)
    return list(range(first, last + 1))


def count(rows, status):
    return sum(1 for r in rows if r[1] == status)


def write_tsv(path, header, rows):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w") as out:
        out.write("\t".join(header) + "\n")
        for r in rows:
            out.write("\t".join(clean_field(str(x)) for x in r) + "\n")
    os.replace(tmp, path)


def check_common(gcc, cincel):
    """Exits early: 77 for missing gcc/as/ld, 1 for a missing cincel."""
    for tool in (gcc, "as", "ld"):
        if shutil.which(tool) is None:
            raise Missing("missing tool: " + tool)
    if not (os.access(cincel, os.X_OK) or shutil.which(cincel)):
        raise Broken("%s is not an executable (run make first)" % cincel)


def report_setup_error(prog, exc):
    print("%s: %s" % (prog, exc), file=sys.stderr)
    return EXIT_MISSING if isinstance(exc, Missing) else 1


def run_seeds(seeds, jobs, one_seed):
    """Runs one_seed(seed) on a pool of `jobs` threads (each seed runs its
    processes one after another, so at most `jobs` processes of the harness
    run at once); returns the rows in seed order."""
    import concurrent.futures
    rows = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        for row in pool.map(one_seed, seeds):
            if row[1] not in ("ok",):
                print("seed %s: %s %s" % (row[0], row[1], row[2]), file=sys.stderr, flush=True)
            rows.append(row)
    return rows
