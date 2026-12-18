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

.PHONY: all check fetch verify clean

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

clean:
	rm -rf $(BUILDDIR) $(CHECK_BUILDDIR)
