# cincel: build and single entry points (vault/CONTRACT.md, section 3).
# Works with CC = gcc, clang, tcc or cincel; needs nothing beyond the libc.

CC ?= cc
BUILDDIR ?= build
EXTRA_CFLAGS ?=
EXTRA_LDFLAGS ?=
PYTHON ?= python3

CFLAGS_BASE = -std=c11 -O2
CHECK_FLAGS = -pedantic -Wall -Wextra -Werror
CHECK_BUILDDIR = build/check

SRCS := $(sort $(wildcard src/*.c))
OBJS := $(patsubst src/%.c,$(BUILDDIR)/obj/%.o,$(SRCS))
HDRS := $(wildcard src/*.h)

# Every output is written under a name of its own (the shell's PID) and then
# renamed over the target, so builds that share BUILDDIR at the same time
# never read or run a partial object or binary.
TMP = $@.$$$$.tmp

.PHONY: all check fetch verify measure results readme clean

all: $(BUILDDIR)/cincel

$(BUILDDIR)/cincel: $(OBJS)
	$(CC) -o $(TMP) $(OBJS) $(EXTRA_LDFLAGS) && mv -f $(TMP) $@

$(BUILDDIR)/obj/%.o: src/%.c $(HDRS)
	@mkdir -p $(BUILDDIR)/obj
	$(CC) $(CFLAGS_BASE) $(EXTRA_CFLAGS) -c -o $(TMP) $< && mv -f $(TMP) $@

check:
	$(MAKE) BUILDDIR=$(CHECK_BUILDDIR) EXTRA_CFLAGS="$(CHECK_FLAGS) $(EXTRA_CFLAGS)" all
	$(PYTHON) tests/run.py --cincel $(CHECK_BUILDDIR)/cincel

fetch:
	$(PYTHON) scripts/fetch.py

# Every harness of scripts/, without network; raw outputs in build/verify/.
verify: all
	CINCEL=$(BUILDDIR)/cincel $(PYTHON) scripts/verify.py

# Performance only (section 8): measure.json plus its instructions and
# perf_cycles_u blocks. Their thresholds are judged by scripts/ratios.py and
# make verify, so the exit status here is the one of the measurement.
measure: all
	CINCEL=$(BUILDDIR)/cincel $(PYTHON) scripts/measure.py
	-CINCEL=$(BUILDDIR)/cincel sh scripts/instructions.sh
	-CINCEL=$(BUILDDIR)/cincel sh scripts/perfstat.sh

# make verify, then results/ from the raw outputs and the README. results/
# and the README are written even when a step fails, so a negative result
# is published as such; the exit status is then the one of make verify.
results:
	@status=0; $(MAKE) verify || status=$$?; \
	$(PYTHON) scripts/results.py || { [ $$status -ne 0 ] || status=1; }; \
	$(PYTHON) scripts/readme.py || { [ $$status -ne 0 ] || status=1; }; \
	exit $$status

# The README results table from results/, without measuring anything.
readme:
	$(PYTHON) scripts/readme.py

clean:
	rm -rf $(BUILDDIR) $(CHECK_BUILDDIR)
