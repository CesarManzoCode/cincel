#!/usr/bin/env python3
"""Replaces one top-level block of a measure.json (scripts/instructions.sh,
scripts/perfstat.sh).

    python3 scripts/jsonblock.py FILE KEY JSON   replaces FILE[KEY] with JSON
    python3 scripts/jsonblock.py FILE --binary PROGRAM COMPILER
                                                 prints that cell's binary path

Exit: 0 on success, 1 if FILE cannot be read or written or lacks the cell.
"""

import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    if len(sys.argv) == 5 and sys.argv[2] == "--binary":
        try:
            with open(sys.argv[1]) as f:
                rel = json.load(f)["results"][sys.argv[3]][sys.argv[4]]["binary"]
        except (OSError, ValueError, KeyError, TypeError) as e:
            print("jsonblock.py: %s: no binary for %s/%s (%s)" % (sys.argv[1], sys.argv[3], sys.argv[4], e),
                  file=sys.stderr)
            return 1
        print(os.path.join(ROOT, rel))
        return 0
    if len(sys.argv) != 4:
        print("usage: jsonblock.py FILE KEY JSON | FILE --binary PROGRAM COMPILER", file=sys.stderr)
        return 2
    path, key = sys.argv[1], sys.argv[2]
    try:
        with open(path) as f:
            data = json.load(f)
        data[key] = json.loads(sys.argv[3])
        tmp = path + ".tmp"
        with open(tmp, "w") as f:
            json.dump(data, f, indent=1)
            f.write("\n")
        os.replace(tmp, path)
    except (OSError, ValueError) as e:
        print("jsonblock.py: %s: %s" % (path, e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
