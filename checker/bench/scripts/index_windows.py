# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""index_windows.py WORKDIR: the comparison of index_windows.sh (PLAN 5.2).

WORKDIR/ix/<snapshot>/index.jsonl is the index `tldcheck index` made of the project of the snapshot
(WORKDIR/proj/<snapshot>/, with its tldcheck.tsv). For every window of type `function` of every valid
case on that snapshot (cases/<id>/window.tsv, the scoring snapshot is the case's `pre`), the index must
list the function with the same first and last line. One row per window:

  ok              listed, same first and last line
  lines-differ    listed, other lines (a failure)
  internal        not listed: the definition or a forward declaration is `static` (not public)
  not-in-header   not listed: external linkage, but no header of the project mentions the name
                  (public means: external linkage and declared in a header)
  missing         not listed, external, and a header mentions the name (a failure)
  macro           a window of type `macro` (macro-generated functions are reported apart)

Prints the rows as TSV on stdout and the counts on stderr. Exit 1 when a row is lines-differ or missing.
Standard library only; run with `uv run python -I`.
"""
import json
import os
import re
import sys

BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def rows(path):
    out = []
    with open(path) as f:
        for l in f:
            l = l.rstrip("\n")
            if l and not l.startswith("#"):
                out.append(l.split("\t"))
    return out


def main():
    work = sys.argv[1]
    cases = [r[1:] for r in rows(os.path.join(BENCH, "devset.tsv")) if r[0] == "case" and r[1] != "case_columns" and r[3] == "yes"]
    index = {}
    texts = {}
    headers = {}
    counts = {}
    print("case\tsnapshot\tdefinition\tfile\twindow\tindex\tstatus")
    bad = 0
    for cid, snap, *_ in cases:
        if snap not in index:
            p = os.path.join(work, "ix", snap, "index.jsonl")
            index[snap] = {}
            with open(p) as f:
                for l in f:
                    d = json.loads(l)
                    if "name" in d:
                        index[snap][(d["name"], d["file"])] = (d["line"], d["end_line"])
            proj = os.path.join(work, "proj", snap)
            headers[snap] = "".join(open(os.path.join(proj, r[1]), errors="replace").read()
                                    for r in rows(os.path.join(proj, "tldcheck.tsv")) if r[0] == "header")
        for r in rows(os.path.join(BENCH, "cases", cid, "window.tsv")):
            if r[0] != "window" or r[5] not in ("function", "macro"):
                continue
            _, file, a, b, name, how = r[:6]
            if how == "macro":
                status, got = "macro", None
            else:
                got = index[snap].get((name, file))
                if got is not None:
                    status = "ok" if got == (int(a), int(b)) else "lines-differ"
                else:
                    src = os.path.join(work, "proj", snap, file)
                    if (snap, file) not in texts:
                        texts[(snap, file)] = open(src, errors="replace").read()
                    static = re.search(r"\bstatic\b[^;{}()]*\b%s\s*\(" % re.escape(name), texts[(snap, file)]) is not None
                    if static:
                        status = "internal"
                    elif re.search(r"\b%s\b" % re.escape(name), headers[snap]) is None:
                        status = "not-in-header"
                    else:
                        status = "missing"
            counts[status] = counts.get(status, 0) + 1
            if status in ("lines-differ", "missing"):
                bad += 1
            print("%s\t%s\t%s\t%s\t%s-%s\t%s\t%s" % (cid, snap, name, file, a, b, "%s-%s" % got if got else "-", status))
    sys.stderr.write("index_windows: %d windows of type function or macro: %s\n" % (
        sum(counts.values()), ", ".join("%s %d" % (k, counts[k]) for k in sorted(counts))))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
