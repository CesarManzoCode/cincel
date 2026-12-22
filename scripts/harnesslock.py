"""One run of each Python harness at a time (the same rule as scripts/lib.sh).

Two runs of the same harness (two checkers started together, or make verify
beside a single harness) share its directories under build/ and would
delete or overwrite each other's files. hold(name) blocks until no other
process holds build/locks/<name>.lock and keeps it until this process
exits.
"""

import fcntl
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_held = []


def hold(name):
    locks = os.path.join(ROOT, "build", "locks")
    os.makedirs(locks, exist_ok=True)
    f = open(os.path.join(locks, name + ".lock"), "w")
    fcntl.flock(f, fcntl.LOCK_EX)
    _held.append(f)
