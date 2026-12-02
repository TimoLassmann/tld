# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""test_score_multi.py CONTROLS_RUN: test score.py --multi with a synthetic producer whose
flips are known. Exit 0 when every number matches, 1 otherwise.

The synthetic producer "synth" reports, in three runs, findings that Rule B credits (a finding
inside a case's window with one of its kinds):
  gap-real cases A, B, C1, C2, D (the first five of the controls' gap-real set, sorted)
  run 1: A, B          run 2: A, C1, C2          run 3: A, C1, C2        D: never
so recall per run is 2, 3, 3 (mean 2.667); pass^3 = {A}; pass@3 = {A, B, C1, C2}; the cases
that flip are B, C1, C2. It also reports, per run, 1/2/3 unmatched findings on a bug tree,
2/0/1 on the clean tree, a finding on D's fixed tree in runs 1 and 2 (paired false
positives 1, 1, 0), and 0/1/1 findings on another fixed tree. All of this is written into
temporary run directories made under $TMPDIR (else /tmp) and removed on every exit.
Standard library only; run with `uv run python -I`.
"""
import atexit
import io
import os
import shutil
import signal
import sys
import tempfile
from contextlib import redirect_stdout

sys.dont_write_bytecode = True  # no __pycache__ next to the scripts
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import score  # noqa: E402

_dirs = []


def _clean():
    while _dirs:
        shutil.rmtree(_dirs.pop(), ignore_errors=True)


def _sig(signum, frame):
    sys.exit(128 + signum)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    ctl = sys.argv[1]
    atexit.register(_clean)
    signal.signal(signal.SIGINT, _sig)
    signal.signal(signal.SIGTERM, _sig)
    truth = score.Truth()
    C = score.analyse(ctl, truth)
    gap = sorted(c.id for c in C["cases"] if C["verdicts"][c.id].startswith("control-missed")
                 and truth.cases[c.id].one("source") != "seeded"
                 and truth.cases[c.id].one("contract") != "choice" and c.id not in truth.exposed)
    def private_row(cid):
        """(file, line, kind) of a finding that Rule B credits to cid and to no other gap case."""
        c = truth.cases[cid]
        for kind in sorted(c.kinds):
            for file, a, b in c.window(c.pre):
                for line in range(a, b + 1):
                    f = {"file": file, "line": str(line), "kind": kind}
                    if [g for g in gap if score.rule_b(f, truth.cases[g], truth.cases[g].pre)] == [cid]:
                        return file, line, kind
        return None

    priv = {cid: private_row(cid) for cid in gap}
    usable = [cid for cid in gap if priv[cid]]
    if len(usable) < 5:
        print("test_score_multi: only %d gap-real cases have a window of their own; need 5" % len(usable))
        return 1
    A, B, C1, C2, D = usable[:5]
    in_run = [{A, B}, {A, C1, C2}, {A, C1, C2}]
    unm_bug, unm_clean, fixed_rows = [1, 2, 3], [2, 0, 1], [0, 1, 1]
    paired_d = [True, True, False]
    neg = [s for s, v in truth.snapshots.items() if v.get("role") == "negative"][0]
    other = next(c for c in truth.scored_cases() if c.id not in (A, B, C1, C2, D))
    root = tempfile.mkdtemp(prefix="tldcheck-testmulti.", dir=os.environ.get("TMPDIR") or "/tmp")
    _dirs.append(root)
    HEAD = "producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n"
    dirs = []

    def row(snap, file, line, kind, msg):
        return "synth\t-\t%s\t%s\t%d\t%s\t-\t%s\n" % (snap, file, line, kind, msg)

    for i in range(3):
        d = os.path.join(root, "run%d" % (i + 1))
        os.makedirs(os.path.join(d, "findings"))
        for name in ("tools", "kloc.tsv"):
            shutil.copy(os.path.join(ctl, name), d)
        rows = {}
        for cid in in_run[i]:
            c = truth.cases[cid]
            file, a, kind = priv[cid]
            rows.setdefault(c.pre, []).append(row(c.pre, file, a, kind, "synthetic hit for " + cid))
        pre_other = truth.cases[A].pre
        for k in range(unm_bug[i]):
            rows.setdefault(pre_other, []).append(row(pre_other, "nowhere.c", k + 1, "wrong-value", "synthetic false positive %d" % k))
        for k in range(unm_clean[i]):
            rows.setdefault(neg, []).append(row(neg, "nowhere.c", k + 1, "wrong-value", "synthetic clean-tree finding %d" % k))
        if paired_d[i]:
            c = truth.cases[D]
            file, a, kind = priv[D]
            lab = c.pre + "+" + D
            rows.setdefault(lab, []).append(row(lab, file, a, kind, "synthetic finding on the fixed tree"))
        for k in range(fixed_rows[i]):
            lab = other.pre + "+" + other.id
            rows.setdefault(lab, []).append(row(lab, "nowhere.c", 1, "wrong-value", "synthetic finding %d on a fixed tree" % k))
        for lab, rs in rows.items():
            with open(os.path.join(d, "findings", lab + ".tsv"), "w") as f:
                f.write(HEAD + "".join(rs))
        dirs.append(d)
    out = os.path.join(root, "out")
    buf = io.StringIO()
    with redirect_stdout(buf):
        rows = score.multi_run(dirs, ctl, out)
    r = {x[0]: x for x in rows}["synth"]
    # (producer, R, n, mean, min, max, pass_all, pass_any, flips, recalls, ub, uc, fixed, paired)
    expect = {
        "runs": 3, "recall_mean": "2.667", "recall_min": 2, "recall_max": 3, "pass_all": 1, "pass_any": 4,
        "flips": ",".join(sorted([B, C1, C2])), "recall_per_run": "2|3|3",
        "unmatched_bug_per_run": "1|2|3", "unmatched_clean_per_run": "2|0|1",
        "fixed_findings_per_run": "%s" % "|".join(str(x + (1 if paired_d[i] else 0)) for i, x in enumerate(fixed_rows)),
        "paired_fp_per_run": "1|1|0",
    }
    got = dict(zip(["producer", "runs", "n_gap", "recall_mean", "recall_min", "recall_max", "pass_all", "pass_any", "flips",
                    "recall_per_run", "unmatched_bug_per_run", "unmatched_clean_per_run", "fixed_findings_per_run",
                    "paired_fp_per_run"], r))
    bad = [(k, got[k], v) for k, v in expect.items() if str(got[k]) != str(v)]
    for k, g, v in bad:
        print("MISMATCH %s: got %s, expected %s" % (k, g, v))
    print("test_score_multi: %s (gap-real %d cases; A=%s B=%s C1=%s C2=%s D=%s)" % (
        "FAIL" if bad else "ok, %d numbers match" % len(expect), len(gap), A, B, C1, C2, D))
    # determinism: the same inputs give a byte-identical report
    a = open(os.path.join(out, "multi_report.txt")).read()
    with redirect_stdout(io.StringIO()):
        score.multi_run(dirs, ctl, out)
    if open(os.path.join(out, "multi_report.txt")).read() != a:
        print("MISMATCH: two runs of --multi differ")
        return 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
