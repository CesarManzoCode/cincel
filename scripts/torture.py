#!/usr/bin/env python3
"""gcc.c-torture of GCC 16.2.0 (vault/CONTRACT.md, sections 6 and 7).

    python3 scripts/torture.py execute
    python3 scripts/torture.py compile
    python3 scripts/torture.py classify FILE...   (prints the skip reason)

`execute` compiles each top-level gcc.c-torture/execute/*.c (not ieee/ nor
builtins/) with `$CINCEL -O1 -w <mode> X.c -o X -lm`, runs it and prints
`TORTURE-EXEC total=N pass=P fail=F skip=S`; it writes
build/verify/torture-execute.tsv (`test`, `status`, `reason`, `flags`).
Skips are decided before compiling, from the dg- directives and from the
constructs of the source, and only with the closed list of reasons of
section 7.

`compile` compiles each gcc.c-torture/compile/*.c with `-c` and prints
`TORTURE-COMPILE total=N pass=P crash=C fail=F`; it writes
build/verify/torture-compile.tsv. `crash` is death by signal or time out; a
file with dg-error passes if cincel rejects it without a signal, the others
if cincel exits with 0.

<mode> comes from dg-options and dg-additional-options: -std=gnu89 for
-std=gnu89/c89/c90, -ansi, -traditional or -fpermissive; -std=gnu99 for
-std=c99/gnu99; every other option is ignored.

Limits: 60 s to compile, 10 s to run. Files run in parallel on every core,
and the results are written in the order of the file names.

Exit: 0 if the criterion of section 7 holds, 1 if not, 77 if a system tool
is missing.
"""

import concurrent.futures
import fnmatch
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TORTURE = os.path.join(ROOT, ".cache", "src", "gcc-16.2.0", "gcc", "testsuite", "gcc.c-torture")
VERIFY = os.path.join(ROOT, "build", "verify")

COMPILE_TIMEOUT = 60
RUN_TIMEOUT = 10
BASE_FLAGS = ["-O1", "-w"]

EXEC_TOTAL, COMPILE_TOTAL = 1692, 2003
EXEC_RATIO, EXEC_MAX_SKIP, COMPILE_RATIO = 0.90, 300, 0.80

REASONS = ("vector-ext", "int128", "complex", "nested-function", "label-values", "inline-asm",
           "untyped-call", "return-address", "atomic", "mode-attr", "scalar-storage-order",
           "float-ext", "setjmp-builtin", "expensive", "target-specific", "multi-file")

TARGET_TRIPLET = "x86_64-pc-linux-gnu"

# Effective targets (dg-require-effective-target, dg-do ... { target X })
# that hold for cincel on x86_64 Linux, and those that do not, with the
# reason the test is skipped for. Unknown ones count as not holding:
# target-specific.
TARGET_TRUE = {
    "c99_runtime", "double64", "double64plus", "fileio", "indirect_calls", "int16", "int32",
    "int32plus", "large_double", "lp64", "longlong64", "mmap", "nonpic", "ptr32plus",
    "size20plus", "size32plus", "stdint_types", "unwrapped", "alloca", "sync_int_long",
    "trapping", "signal", "pthread", "wchar", "le", "natural_alignment_32",
    "nonlocal_goto", "weak_undefined", "init_priority", "alias", "weak", "visibility",
}
TARGET_FALSE = {
    "int128": "int128",
    "trampolines": "nested-function",
    "label_values": "label-values",
    "indirect_jumps": "label-values",
    "untyped_assembly": "untyped-call",
    "return_address": "return-address",
    "run_expensive_tests": "expensive",
    "dfp": "float-ext",
    "dfprt": "float-ext",
}
# Words of dg-skip-if selectors that are effective targets, by truth value.
SELECTOR_WORDS = dict({w: True for w in TARGET_TRUE},
                      freestanding=False, ilp32=False, int16=False, avr_tiny=False,
                      newlib=False, vxworks_kernel=False)

# ---- reading the source ----


def read_source(path):
    with open(path, "rb") as f:
        return f.read().decode("latin-1")


def strip_code(text):
    """The source with comments, string and character literals blanked out
    (newlines kept), so that the construct patterns see only code."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "/" and text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif c == "/" and text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(c + re.sub(r"[^\n]", " ", text[i + 1:j]))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def directives(text, name):
    """Bodies of the `{ dg-NAME ... }` directives, as raw strings."""
    found = []
    for m in re.finditer(r"\{\s*dg-%s\b" % re.escape(name), text):
        depth, j = 1, m.end()
        while j < len(text) and depth:
            if text[j] == "{":
                depth += 1
            elif text[j] == "}":
                depth -= 1
            j += 1
        found.append(text[m.end():j - 1])
    return found


def mode_flags(text):
    """Language mode of section 7 from dg-options and dg-additional-options."""
    opts = " ".join(re.findall(r"dg-(?:additional-)?options\s+\"([^\"]*)\"", text))
    if re.search(r"-std=(?:gnu89|c89|c90)\b|-ansi\b|-traditional\b|-fpermissive\b", opts):
        return ["-std=gnu89"]
    if re.search(r"-std=(?:c99|gnu99)\b", opts):
        return ["-std=gnu99"]
    return []


# ---- dg-skip-if and target selectors ----


def tcl_words(s):
    """Splits a Tcl-like list into words; braces group (nested lists are
    returned as lists), quotes delimit strings."""
    words, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if c.isspace():
            i += 1
        elif c == "{":
            depth, j = 1, i + 1
            while j < n and depth:
                depth += {"{": 1, "}": -1}.get(s[j], 0)
                j += 1
            words.append(tcl_words(s[i + 1:j - 1]))
            i = j
        elif c == '"':
            j = s.find('"', i + 1)
            j = n if j < 0 else j
            words.append(s[i + 1:j])
            i = j + 1
        else:
            j = i
            while j < n and not s[j].isspace() and s[j] not in '{}"':
                j += 1
            words.append(s[i:j])
            i = j
    return words


def selector_true(sel):
    """Whether a target selector (a list of triplet patterns and effective
    targets, with ! && || and nested lists) holds for x86_64 Linux."""
    if isinstance(sel, str):
        if sel == "*" or "-" in sel:
            return fnmatch.fnmatchcase(TARGET_TRIPLET, sel)
        return SELECTOR_WORDS.get(sel, False)
    items = list(sel)
    if items and items[0] == "target":
        items = items[1:]
    # Left to right: ! binds to the next item; && and || combine; plain
    # juxtaposition is a list of alternatives (any of them).
    value, op, i = None, "||", 0
    while i < len(items):
        w = items[i]
        if w in ("&&", "||"):
            op = w
            i += 1
            continue
        neg = False
        while w == "!":
            neg = not neg
            i += 1
            if i >= len(items):
                return False
            w = items[i]
        v = selector_true(w) != neg
        value = v if value is None else (value and v if op == "&&" else value or v)
        op = "||"
        i += 1
    return bool(value)


def options_match(patterns, flags):
    return any(fnmatch.fnmatchcase(f, p) for p in patterns for f in flags) or "*" in patterns


def skip_if_applies(body, flags):
    """dg-skip-if "comment" { selector } { include-opts } { exclude-opts }."""
    words = tcl_words(body)
    if len(words) < 2:
        return False
    if not selector_true(words[1]):
        return False
    include = words[2] if len(words) > 2 else ["*"]
    exclude = words[3] if len(words) > 3 else []
    include = [include] if isinstance(include, str) else [w for w in include if isinstance(w, str)]
    exclude = [exclude] if isinstance(exclude, str) else [w for w in exclude if isinstance(w, str)]
    exclude = [w for w in exclude if w]
    if not options_match(include, flags):
        return False
    return not (exclude and any(fnmatch.fnmatchcase(f, p) for p in exclude for f in flags))


def target_reason(word):
    if word in TARGET_TRUE:
        return None
    if word in TARGET_FALSE:
        return TARGET_FALSE[word]
    return "target-specific"


def directive_reason(text, flags):
    """Skip reason from the dg- directives, or None."""
    if directives(text, "additional-sources"):
        return "multi-file", "dg-additional-sources"
    for body in directives(text, "require-effective-target"):
        words = tcl_words(body)
        if not words or not isinstance(words[0], str):
            continue
        if len(words) > 1 and isinstance(words[1], list) and not selector_true(words[1]):
            continue
        code = target_reason(words[0])
        if code == "float-ext" and not CONSTRUCTS[8][1].search(text):
            code = "target-specific"
        if code:
            return code, "dg-require-effective-target %s" % words[0]
    for body in directives(text, "do"):
        words = tcl_words(body)
        for w in words[1:]:
            if isinstance(w, list) and w and w[0] == "target":
                for t in w[1:]:
                    if isinstance(t, str) and "-" not in t and t not in ("!", "&&", "||"):
                        code = target_reason(t)
                        if code:
                            return code, "dg-do target %s" % t
    for body in directives(text, "skip-if"):
        if skip_if_applies(body, flags):
            comment = tcl_words(body)[0] if tcl_words(body) else ""
            comment = comment if isinstance(comment, str) else ""
            return "target-specific", "dg-skip-if %s" % (comment or "applies to x86_64 -O1")
    return None


# ---- constructs outside the scope of section 2.1 ----

TYPE_WORD = (r"(?:int|void|char|long|short|unsigned|signed|double|float|"
             r"struct\s+\w+|union\s+\w+)")
NESTED_DEF = re.compile(r"(?m)^[ \t]+(?:(?:static|inline|auto)\s+)*" + TYPE_WORD +
                        r"\s*\**\s*\w+\s*\([^;{)]*\)\s*\{")
ASM_WORD = re.compile(r"\b(?:asm|__asm__|__asm)\b")
LABEL_ADDR = re.compile(r"&&\s*([A-Za-z_]\w*)")
CONSTRUCTS = [
    ("vector-ext", re.compile(r"\bvector_size\b|__vector_size__|\b__vector\b|"
                              r"__builtin_convertvector")),
    ("int128", re.compile(r"__int128|__uint128_t")),
    ("complex", re.compile(r"\b_Complex\b|__complex__|__real__|__imag__")),
    ("untyped-call", re.compile(r"__builtin_apply\b|__builtin_apply_args\b")),
    ("return-address", re.compile(r"__builtin_return_address|__builtin_frame_address")),
    ("atomic", re.compile(r"\b__atomic_\w+|\b__sync_\w+|\b_Atomic\b")),
    ("mode-attr", re.compile(r"\bmode\s*\(")),
    ("scalar-storage-order", re.compile(r"scalar_storage_order")),
    ("float-ext", re.compile(r"\b_Float\d+x?\b|__float128|__float80|\b_Decimal\d+|__bf16|"
                             r"__fp16|\b_Fract\b|\b_Accum\b|__ibm128")),
    ("setjmp-builtin", re.compile(r"__builtin_setjmp|__builtin_longjmp")),
]


def depth_at(code):
    """Brace depth at each offset of `code` (comments and strings blanked)."""
    depths, d = [], 0
    for c in code:
        if c == "{":
            d += 1
        depths.append(d)
        if c == "}":
            d = max(d - 1, 0)
    return depths


def prev_char(code, pos):
    j = pos - 1
    while j >= 0 and code[j].isspace():
        j -= 1
    return code[j] if j >= 0 else ""


def prev_word(code, pos):
    m = re.search(r"([A-Za-z_]\w*)\s*$", code[:pos])
    return m.group(1) if m else ""


def has_inline_asm(code):
    """asm as a statement or at file scope; `__asm__("name")` after a
    declarator is an asm label, which is in scope (section 2.1)."""
    for m in ASM_WORD.finditer(code):
        p = prev_char(code, m.start())
        if p in ("", ";", "{", "}", ":") or prev_word(code, m.start()) == "__extension__":
            return True
        rest = code[m.end():m.end() + 40]
        if re.match(r"\s*(?:volatile|__volatile__|goto|inline)\b", rest):
            return True
    return False


def has_label_values(code):
    if re.search(r"\bgoto\s*\*", code):
        return True
    for m in LABEL_ADDR.finditer(code):
        p = prev_char(code, m.start())
        if p in ("", "=", "(", ",", "{", "?", ":", "[", ";") or \
                prev_word(code, m.start()) == "return":
            return True
    return False


def has_nested_function(code):
    depths = depth_at(code)
    return any(depths[m.start()] > 0 for m in NESTED_DEF.finditer(code))


def construct_reason(text):
    code = strip_code(text)
    for code_name, pat in CONSTRUCTS[:3]:
        m = pat.search(code)
        if m:
            return code_name, m.group(0)
    if re.search(r"#\s*include\s*<complex\.h>", text) and re.search(r"\bcomplex\b", code):
        return "complex", "<complex.h>"
    if has_nested_function(code):
        return "nested-function", "function defined inside a function"
    if has_label_values(code):
        return "label-values", "&&label or goto *"
    if has_inline_asm(code):
        return "inline-asm", "asm statement"
    for code_name, pat in CONSTRUCTS[3:]:
        m = pat.search(code)
        if m:
            return code_name, m.group(0)
    if re.search(r"#\s*include\s*<stdatomic\.h>", text):
        return "atomic", "<stdatomic.h>"
    return None


def skip_reason(text, flags):
    """`code: detail` if the execute test is skipped, else None."""
    r = directive_reason(text, flags) or construct_reason(text)
    return "%s: %s" % r if r else None


# ---- running ----


def cincel_path():
    c = os.environ.get("CINCEL", "build/cincel")
    if os.sep in c:
        return os.path.abspath(c)
    found = shutil.which(c)
    return found if found else os.path.join(ROOT, "build", c)


def run(argv, cwd, timeout):
    """(status, stderr); status is negative for a signal, None on time out."""
    try:
        p = subprocess.run(argv, cwd=cwd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, timeout=timeout)
    except subprocess.TimeoutExpired:
        return None, ""
    return p.returncode, p.stderr.decode("utf-8", "replace")


# Temporary directories that a message may name: cincel's own (mkdtemp
# with the template cincel-XXXXXX) and the work directories of this script.
# Their names change on every run, so a report that kept them would differ
# between two runs of the same compiler (scripts/stage-equiv.sh compares
# two such reports).
TEMP_NAMES = re.compile(r"(cincel-torture-|cincel-|/tmp)[A-Za-z0-9_]{6,}(?=/)")


def first_line(err):
    for line in err.splitlines():
        if line.strip():
            line = TEMP_NAMES.sub(lambda m: m.group(1) + "XXXXXX", line)
            return " ".join(line.split())[:200]
    return ""


def describe(status):
    if status is None:
        return "timed out"
    if status < 0:
        return "killed by signal %d" % -status
    return "exit status %d" % status


def run_execute(cincel, src, workdir):
    """(status, reason, flags) of one execute test."""
    text = read_source(src)
    flags = BASE_FLAGS + mode_flags(text)
    reason = skip_reason(text, flags)
    if reason:
        return "skip", reason, " ".join(flags)
    d = tempfile.mkdtemp(dir=workdir)
    try:
        exe = os.path.join(d, "t.exe")
        status, err = run([cincel] + flags + [src, "-o", exe, "-lm"], d, COMPILE_TIMEOUT)
        if status != 0:
            detail = first_line(err) if status is not None and status > 0 else ""
            return "fail", ("compile: %s %s" % (describe(status), detail)).strip(), " ".join(flags)
        status, err = run([exe], d, RUN_TIMEOUT)
        if status != 0:
            return "fail", "run: %s" % describe(status), " ".join(flags)
        return "pass", "", " ".join(flags)
    finally:
        shutil.rmtree(d, ignore_errors=True)


def run_compile(cincel, src, workdir):
    """(status, reason, flags) of one compile test."""
    text = read_source(src)
    flags = BASE_FLAGS + mode_flags(text)
    expect_error = bool(directives(text, "error"))
    d = tempfile.mkdtemp(dir=workdir)
    try:
        obj = os.path.join(d, "t.o")
        status, err = run([cincel] + flags + ["-c", src, "-o", obj], d, COMPILE_TIMEOUT)
        if status is None or status < 0:
            return "crash", describe(status), " ".join(flags)
        if expect_error:
            if status != 0:
                return "pass", "rejected (dg-error)", " ".join(flags)
            return "fail", "accepted a file with dg-error", " ".join(flags)
        if status == 0:
            return "pass", "", " ".join(flags)
        return "fail", ("%s %s" % (describe(status), first_line(err))).strip(), " ".join(flags)
    finally:
        shutil.rmtree(d, ignore_errors=True)


def clean_field(s):
    return s.replace("\t", " ").replace("\n", " ")


def run_suite(kind, cincel):
    sub = os.path.join(TORTURE, kind)
    files = sorted(f for f in os.listdir(sub)
                   if f.endswith(".c") and os.path.isfile(os.path.join(sub, f)))
    one = run_execute if kind == "execute" else run_compile
    with tempfile.TemporaryDirectory(prefix="cincel-torture-") as work:
        with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 1) as pool:
            results = list(pool.map(lambda f: one(cincel, os.path.join(sub, f), work), files))
    os.makedirs(VERIFY, exist_ok=True)
    tsv = os.path.join(VERIFY, "torture-%s.tsv" % kind)
    with open(tsv, "w") as out:
        out.write("test\tstatus\treason\tflags\n")
        for name, (status, reason, flags) in zip(files, results):
            out.write("%s\t%s\t%s\t%s\n" % (name, status, clean_field(reason), flags))
    return files, results


def main_execute(cincel):
    files, results = run_suite("execute", cincel)
    n = len(files)
    count = {k: sum(1 for r in results if r[0] == k) for k in ("pass", "fail", "skip")}
    p, f, s = count["pass"], count["fail"], count["skip"]
    print("TORTURE-EXEC total=%d pass=%d fail=%d skip=%d" % (n, p, f, s))
    ok = n == EXEC_TOTAL and s <= EXEC_MAX_SKIP and n > s and p / float(n - s) >= EXEC_RATIO
    if n != EXEC_TOTAL:
        print("torture.py: expected %d execute files, found %d" % (EXEC_TOTAL, n), file=sys.stderr)
    return 0 if ok else 1


def main_compile(cincel):
    files, results = run_suite("compile", cincel)
    n = len(files)
    count = {k: sum(1 for r in results if r[0] == k) for k in ("pass", "fail", "crash")}
    p, c, f = count["pass"], count["crash"], count["fail"]
    for name, r in zip(files, results):
        if r[0] == "crash":
            print("CRASH %s: %s" % (name, r[1]))
    print("TORTURE-COMPILE total=%d pass=%d crash=%d fail=%d" % (n, p, c, f))
    ok = n == COMPILE_TOTAL and c == 0 and n and p / float(n) >= COMPILE_RATIO
    if n != COMPILE_TOTAL:
        print("torture.py: expected %d compile files, found %d" % (COMPILE_TOTAL, n),
              file=sys.stderr)
    return 0 if ok else 1


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ("execute", "compile", "classify"):
        print("usage: torture.py execute|compile|classify FILE...", file=sys.stderr)
        return 2
    kind = sys.argv[1]
    if kind == "classify":
        for path in sys.argv[2:]:
            text = read_source(path)
            reason = skip_reason(text, BASE_FLAGS + mode_flags(text))
            print("%s\t%s" % (os.path.basename(path), reason or "run"))
        return 0
    cincel = cincel_path()
    if not os.access(cincel, os.X_OK):
        print("torture.py: %s is not an executable (run make first)" % cincel, file=sys.stderr)
        return 1
    for tool in ("as", "ld"):
        if shutil.which(tool) is None:
            print("torture.py: missing tool: " + tool, file=sys.stderr)
            return 77
    if not os.path.isdir(os.path.join(TORTURE, kind)):
        print("torture.py: %s is missing (run make fetch)" % os.path.join(TORTURE, kind),
              file=sys.stderr)
        return 1
    return main_execute(cincel) if kind == "execute" else main_compile(cincel)


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import harnesslock  # noqa: E402
    if sys.argv[1:2] in (["execute"], ["compile"]):  # classify writes nothing under build/
        harnesslock.hold("torture")
    sys.exit(main())
