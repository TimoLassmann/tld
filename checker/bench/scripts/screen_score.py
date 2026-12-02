# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""screen_score.py BENCH OUT: score the light tldcheck screen (checker/PLAN.md, step 1).

Reads OUT/<snapshot>/screen.tsv and OUT/fixed-<case>/screen.tsv as written by
screen_eval.sh, and the bench's devset.tsv, window.tsv files and control results.

A function is "buggy" when it is the window definition of a gap-real case on that case's
scoring snapshot. Functions of the clean snapshots are "clean". The other functions of the
positive snapshots are "other": mostly correct, but not known to be. A case is flagged when
any of its window functions has p > 0.5 (the decision model's own yes) on a question.
"""
import json
import os
import sys
from collections import defaultdict


def rows(path):
    with open(path) as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            yield line.rstrip("\n").split("\t")


def load_screen(path):
    """(file, function) -> {question: p}; first/last lines per function."""
    p = defaultdict(dict)
    lines = {}
    head = None
    for r in rows(path):
        if head is None:
            head = r
            continue
        d = dict(zip(head, r))
        key = (d["file"], d["function"])
        p[key][d["question"]] = float(d["p"])
        lines[key] = (int(d["first"]), int(d["last"]))
    return p, lines


def auc(pos, neg):
    """Probability that a random positive scores above a random negative (ties count half)."""
    if not pos or not neg:
        return float("nan")
    wins = 0.0
    for a in pos:
        for b in neg:
            wins += 1.0 if a > b else 0.5 if a == b else 0.0
    return wins / (len(pos) * len(neg))


def maxp(qp):
    vals = [v for v in qp.values() if v >= 0]
    return max(vals) if vals else -1.0


def main():
    bench, out = sys.argv[1], sys.argv[2]
    dev = list(rows(os.path.join(bench, "devset.tsv")))
    run_set = {r[1]: r[2] for r in dev if r[0] == "run_set"}
    cases = {r[1]: dict(snap=r[2], valid=r[3], exposed=r[4], contract=r[5], source=r[6])
             for r in dev if r[0] == "case"}
    verdict = {}
    ctab = list(rows(os.path.join(bench, "results/v2-controls/tables/cases.tsv")))
    head = ctab[0]
    for r in ctab[1:]:
        d = dict(zip(head, r))
        verdict[d["case"]] = d["verdict"].split()[0]   # "control-missed silent": the first word

    def subset(c):
        m = cases[c]
        if m["valid"] != "yes" or verdict.get(c) != "control-missed":
            return None
        if m["source"] == "seeded":
            return "gap-seeded"
        if m["contract"] == "choice":
            return "gap-choice"
        return "gap-real"

    windows = defaultdict(list)    # case -> [(file, name, first, last, kind)]
    for c in cases:
        wp = os.path.join(bench, "cases", c, "window.tsv")
        if os.path.exists(wp):
            for r in rows(wp):
                if r[0] == "window":
                    windows[c].append((r[1], r[4], int(r[2]), int(r[3]), r[5]))

    screens = {}
    for s in run_set:
        path = os.path.join(out, s, "screen.tsv")
        if os.path.exists(path):
            screens[s] = load_screen(path)
    questions = sorted({q for p, _ in screens.values() for qp in p.values() for q in qp})

    out_lines = []
    say = out_lines.append

    # 1. the splitter against the bench's windows
    say("1. Splitter: window definitions of the scored cases found as functions")
    found = missing = linediff = 0
    miss_list = []
    for c, m in sorted(cases.items()):
        if subset(c) is None or m["snap"] not in screens:
            continue
        p, lines = screens[m["snap"]]
        for (f, name, a, b, kind) in windows[c]:
            if kind != "function":
                continue
            if (f, name) in p:
                found += 1
                if lines[(f, name)][1] != b:
                    linediff += 1
            else:
                missing += 1
                miss_list.append("%s:%s (%s)" % (c, name, f))
    say("   found %d, missing %d, last line differs %d" % (found, missing, linediff))
    if miss_list:
        say("   missing: " + ", ".join(miss_list))

    # labels
    buggy = defaultdict(set)   # snapshot -> {(file, name)} of gap-real cases
    case_funcs = {}            # case -> [(file, name)] present in the screen
    for c, m in cases.items():
        sub = subset(c)
        if sub is None or m["snap"] not in screens:
            continue
        p, _ = screens[m["snap"]]
        fs = [(f, n) for (f, n, a, b, k) in windows[c] if (f, n) in p]
        case_funcs[c] = fs
        if sub == "gap-real":
            buggy[m["snap"]].update(fs)

    def collect(kind):
        vals = []
        for s, (p, _) in screens.items():
            for key, qp in p.items():
                if kind == "clean" and run_set[s] == "negative":
                    vals.append(qp)
                elif kind == "buggy" and key in buggy[s]:
                    vals.append(qp)
                elif kind == "other" and run_set[s] == "positive" and key not in buggy[s]:
                    vals.append(qp)
        return vals

    groups = {k: collect(k) for k in ("buggy", "other", "clean")}
    say("")
    say("2. Functions screened: buggy %d (gap-real windows), other %d, clean %d"
        % tuple(len(groups[k]) for k in ("buggy", "other", "clean")))

    # 3. flag rates per question and for any question
    say("")
    say("3. Share of functions flagged (p > 0.5), per question")
    say("   %-12s %8s %8s %8s %10s" % ("question", "buggy", "other", "clean", "AUC b/c"))
    for q in questions + ["ANY (max)"]:
        cells = []
        scores = {}
        for k in ("buggy", "other", "clean"):
            if q == "ANY (max)":
                v = [maxp(qp) for qp in groups[k]]
            else:
                v = [qp.get(q, -1) for qp in groups[k]]
            v = [x for x in v if x >= 0]
            scores[k] = v
            cells.append("%7.0f%%" % (100.0 * sum(1 for x in v if x > 0.5) / len(v)) if v else "      -")
        say("   %-12s %s %s %s %10.2f" % (q, cells[0], cells[1], cells[2], auc(scores["buggy"], scores["clean"])))

    # 4. per case
    say("")
    say("4. Cases: flagged on any question (max p of the window functions), by subset")
    per_sub = defaultdict(lambda: [0, 0])
    detail = []
    for c in sorted(case_funcs):
        sub = subset(c)
        p, _ = screens[cases[c]["snap"]]
        best = max([maxp(p[k]) for k in case_funcs[c]], default=-1)
        bestq = ""
        for k in case_funcs[c]:
            for q, v in p[k].items():
                if v == best:
                    bestq = q
        hit = best > 0.5
        per_sub[sub][0] += hit
        per_sub[sub][1] += 1
        detail.append("   %-5s %-10s %-11s max p %.2f (%s)%s" % (c, sub, "flagged" if hit else "missed", best, bestq,
                                                            "  exposed" if cases[c]["exposed"] == "yes" else ""))
    for sub in ("gap-real", "gap-choice", "gap-seeded"):
        h, n = per_sub[sub]
        say("   %-10s %d of %d" % (sub, h, n))
    out_lines.extend(detail)

    # 5. paired: the same function before and after its fix
    say("")
    say("5. Paired: max p of the window function on the bug tree and on the fixed tree (gap-real)")
    down = same = up = 0
    diffs = []
    for c in sorted(case_funcs):
        if subset(c) != "gap-real":
            continue
        fp = os.path.join(out, "fixed-" + c, "screen.tsv")
        if not os.path.exists(fp):
            continue
        pf, _ = load_screen(fp)
        pb, _ = screens[cases[c]["snap"]]
        for k in case_funcs[c]:
            if k not in pf:
                continue
            a, b = maxp(pb[k]), maxp(pf[k])
            diffs.append(a - b)
            if a > b + 1e-9:
                down += 1
            elif b > a + 1e-9:
                up += 1
            else:
                same += 1
    if diffs:
        say("   lower after the fix %d, same %d, higher %d; mean drop %.3f" % (down, same, up, sum(diffs) / len(diffs)))

    # 6. cost and workload
    say("")
    say("6. Cost and the LLM workload")
    cache = os.path.join(out, "ai-cache.jsonl")
    if os.path.exists(cache):
        secs = [json.loads(l).get("seconds", 0) for l in open(cache)]
        if secs:
            say("   decision-model calls %d, %.1f s in total, %.3f s per call" % (len(secs), sum(secs), sum(secs) / len(secs)))
    for s, (p, _) in sorted(screens.items()):
        pairs = sum(1 for qp in p.values() for v in qp.values() if v > 0.5)
        funcs = sum(1 for qp in p.values() if maxp(qp) > 0.5)
        say("   %-14s %4d functions, %4d flagged, %5d of %5d (function, question) pairs flagged"
            % (s, len(p), funcs, pairs, len(p) * len(questions)))
    print("\n".join(out_lines))


if __name__ == "__main__":
    main()
