# cincel: single entry points (see vault/CONTRACT.md, section 3).
# Until the product exists, `make check` only confirms there is nothing to build;
# the first K1 mini sprint replaces this target with the real build and tests.

.PHONY: check
check:
	@if [ -d src ]; then echo "make check: src/ exists but the check target was not replaced" >&2; exit 1; fi
	@echo "make check: no product sources yet"
