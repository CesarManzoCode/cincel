#!/bin/sh
# Sanitizers (vault/CONTRACT.md, section 6). Builds
#   make CC=gcc BUILDDIR=build/asan
#        EXTRA_CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer'
#        EXTRA_LDFLAGS='-fsanitize=address,undefined'
# runs c-testsuite (scripts/c-testsuite.sh) and tests/run.py with that
# binary and requires zero lines with AddressSanitizer, LeakSanitizer or
# `runtime error:` in their error output. The sanitizers also write their
# reports to build/verify/sanitize/ (log_path), so a report of a run whose
# output the suites keep to themselves is counted too; both harnesses must
# also pass. Logs: build/verify/sanitize-*.log.
# Exit: 0 pass, 1 fail, 77 missing system tool (gcc or its sanitizer
# runtimes).
set -u
HARNESS=sanitize.sh
. "$(dirname -- "$0")/lib.sh"
need gcc make python3

PATTERN='AddressSanitizer|LeakSanitizer|runtime error:'
logs="$VERIFY/sanitize"
rm -rf "$logs" && mkdir -p "$logs" || exit 1

# The sanitizer runtimes are part of the system's gcc installation.
probe="$logs/probe"
printf 'int main(void){return 0;}\n' > "$probe.c"
gcc -fsanitize=address,undefined "$probe.c" -o "$probe" > /dev/null 2>&1 || {
    echo "$HARNESS: gcc cannot link with -fsanitize=address,undefined" >&2
    exit 77
}
rm -f "$probe" "$probe.c"

cd "$ROOT" || exit 1
make CC=gcc BUILDDIR=build/asan \
    EXTRA_CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
    EXTRA_LDFLAGS='-fsanitize=address,undefined' > "$VERIFY/sanitize-build.log" 2>&1 \
    || die "the sanitized build failed (see build/verify/sanitize-build.log)"
ASAN_BIN="$ROOT/build/asan/cincel"

ASAN_OPTIONS="log_path=$logs/asan:detect_leaks=1"
UBSAN_OPTIONS="log_path=$logs/ubsan:print_stacktrace=1"
export ASAN_OPTIONS UBSAN_OPTIONS

CINCEL="$ASAN_BIN" sh scripts/c-testsuite.sh > "$VERIFY/sanitize-c-testsuite.log" 2>&1
cts=$?
python3 tests/run.py --cincel "$ASAN_BIN" > "$VERIFY/sanitize-run.log" 2>&1
run=$?

hits=$(cat "$VERIFY/sanitize-c-testsuite.log" "$VERIFY/sanitize-run.log" "$VERIFY/c-testsuite.tap" \
    "$logs"/asan* "$logs"/ubsan* 2> /dev/null | grep -E -c "$PATTERN")
echo "SANITIZE reports=$hits c-testsuite=$cts run=$run"
[ "$hits" -eq 0 ] || {
    cat "$logs"/asan* "$logs"/ubsan* 2> /dev/null | grep -E "$PATTERN" | sort | uniq -c | head -20 >&2
    die "$hits sanitizer report lines"
}
[ "$cts" -eq 0 ] || die "c-testsuite with the sanitized cincel exited with $cts"
[ "$run" -eq 0 ] || die "tests/run.py with the sanitized cincel exited with $run"
exit 0
