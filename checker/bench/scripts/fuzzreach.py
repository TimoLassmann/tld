# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""fuzzreach.py SNAPSHOT TREE LCOV...: did the libFuzzer targets execute each case's window?

For every case whose pre snapshot is SNAPSHOT, prints one line `case<TAB>value` where value is
    reached      some line of a function window of the case ran (count > 0) in a corpus replay
    not-reached  the window has instrumented lines and none of them ran
    no-code      the case has no function window with instrumented lines (file-scope or macro
                 windows only): reach cannot be read from line coverage
Only the pre windows are read (cases/<id>/window.tsv). `lcov` files are the output of
`llvm-cov export -format=lcov`; a window counts as executed when any of the files merges a
positive count on one of its lines. Standard library only; run with `uv run python -I`.
"""
import os
import sys

BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read_lcov(paths, tree):
    cov = {}  # relative file -> {line: count}
    tree = os.path.realpath(tree)
    for p in paths:
        cur = None
        with open(p, errors="replace") as f:
            for line in f:
                line = line.strip()
                if line.startswith("SF:"):
                    path = line[3:]
                    real = os.path.realpath(path) if os.path.isabs(path) else os.path.realpath(os.path.join(tree, path))
                    cur = os.path.relpath(real, tree) if real.startswith(tree + os.sep) else None
                elif line.startswith("DA:") and cur:
                    ln, cnt = line[3:].split(",")[:2]
                    d = cov.setdefault(cur, {})
                    d[int(ln)] = d.get(int(ln), 0) + int(cnt)
                elif line == "end_of_record":
                    cur = None
    return cov


def main():
    snap, tree, lcovs = sys.argv[1], sys.argv[2], sys.argv[3:]
    cov = read_lcov([p for p in lcovs if os.path.exists(p)], tree)
    cdir = os.path.join(BENCH, "cases")
    for c in sorted(os.listdir(cdir)):
        rows = [l.rstrip("\n").split("\t") for l in open(os.path.join(cdir, c, "case.tsv")) if "\t" in l and not l.startswith("#")]
        if dict(rows).get("pre") != snap:
            continue
        lines = total = 0
        reached = False
        wp = os.path.join(cdir, c, "window.tsv")
        for l in open(wp):
            f = l.rstrip("\n").split("\t")
            if f[0] != "window" or f[5] != "function":
                continue
            da = cov.get(f[1], {})
            for ln, cnt in da.items():
                if int(f[2]) <= ln <= int(f[3]):
                    total += 1
                    if cnt > 0:
                        reached = True
        print("%s\t%s" % (c, "reached" if reached else ("not-reached" if total else "no-code")))


if __name__ == "__main__":
    main()
