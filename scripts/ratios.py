#!/usr/bin/env python3
"""Performance thresholds (vault/CONTRACT.md, sections 6 and 7).

    python3 scripts/ratios.py [build/measure/measure.json]

Reads a `cincel-measure/1` file and, over the five programs, computes the
geometric mean of median(cincel) / median(gcc-O0) for run_s and for
compile_s. Prints

    RUNTIME geomean=<x> threshold=1.00
    COMPILE geomean=<x> threshold=1.00

Exit: 0 only if both geometric means are at most 1.00; 1 if one is not, or
if the file is missing, has another schema or lacks a needed cell.
"""

import json
import os
import statistics
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT = os.path.join(ROOT, "build", "measure", "measure.json")
THRESHOLD = 1.00


class Bad(Exception):
    pass


def geomean_ratio(data, key):
    ratios = []
    for program in data.get("programs", []):
        cells = data.get("results", {}).get(program, {})
        values = []
        for compiler in ("cincel", "gcc-O0"):
            v = cells.get(compiler, {}).get(key)
            if not isinstance(v, list) or not v or not all(
                    isinstance(x, (int, float)) and x > 0 for x in v):
                raise Bad("%s/%s has no %s" % (program, compiler, key))
            values.append(statistics.median(v))
        ratios.append(values[0] / values[1])
    if not ratios:
        raise Bad("no programs")
    return statistics.geometric_mean(ratios)


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT
    try:
        with open(path) as f:
            data = json.load(f)
        if data.get("schema") != "cincel-measure/1":
            raise Bad("schema is %r, not cincel-measure/1" % data.get("schema"))
        run = geomean_ratio(data, "run_s")
        comp = geomean_ratio(data, "compile_s")
    except (OSError, ValueError, Bad) as e:
        print("ratios.py: FAIL: %s: %s" % (path, e), file=sys.stderr)
        return 1
    print("RUNTIME geomean=%.4f threshold=%.2f" % (run, THRESHOLD))
    print("COMPILE geomean=%.4f threshold=%.2f" % (comp, THRESHOLD))
    return 0 if run <= THRESHOLD and comp <= THRESHOLD else 1


if __name__ == "__main__":
    sys.exit(main())
