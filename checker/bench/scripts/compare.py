# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""compare.py: what the decision model and the LLM each find, on the same functions.

  compare.py lists BENCH OUT   write OUT/lists/<label>.tsv: the functions to ask about per tree
  compare.py score BENCH OUT   read OUT/<label>/screen.tsv and llm.tsv, print the tally and
                               write OUT/compare.md (one section per case)

Functions asked about:
  buggy  the window functions of every valid case, on its scoring snapshot (bug present)
  fixed  the same functions on the case's fixed tree
  clean  every function of the clean seeded module, and every 10th function of tld at HEAD
"""
import os
import sys
from collections import defaultdict

CLEAN_EVERY = 10   # sample size of the clean tld snapshot: every 10th function (about 40)

CAUSE_KIND = {     # the bench's cause -> the kind name both models use
    "input domain edge": "edge", "statistical property": "property", "standard conformance": "standard",
    "aliasing": "overlap", "error path": "status", "side effect or build": "side-effect",
    "concurrency": "-", "large-size overflow": "edge", "local logic": "-",
}


def rows(path):
    with open(path) as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            yield line.rstrip("\n").split("\t")


def table(path):
    it = rows(path)
    head = next(it)
    return [dict(zip(head, r)) for r in it]


def bench_info(bench):
    dev = list(rows(os.path.join(bench, "devset.tsv")))
    run_set = {r[1]: r[2] for r in dev if r[0] == "run_set"}
    cases = {r[1]: dict(snap=r[2], valid=r[3], exposed=r[4], contract=r[5], source=r[6]) for r in dev if r[0] == "case"}
    verdict = {d["case"]: d["verdict"].split()[0] for d in table(os.path.join(bench, "results/v2-controls/tables/cases.tsv"))}
    for c, m in cases.items():
        meta = {r[0]: r[1] for r in rows(os.path.join(bench, "cases", c, "case.tsv")) if len(r) > 1}
        m["cause"] = meta.get("cause", "")
        m["expected"] = meta.get("expected", "")
        m["verdict"] = verdict.get(c, "")
        m["windows"] = [(r[1], r[4]) for r in rows(os.path.join(bench, "cases", c, "window.tsv"))
                        if r[0] == "window" and r[5] == "function"]
        if m["valid"] != "yes":
            m["subset"] = None
        elif m["verdict"] != "control-missed":
            m["subset"] = "caught-by-controls"
        elif m["source"] == "seeded":
            m["subset"] = "gap-seeded"
        elif m["contract"] == "choice":
            m["subset"] = "gap-choice"
        else:
            m["subset"] = "gap-real"
    return run_set, cases


def lists(bench, out):
    run_set, cases = bench_info(bench)
    want = defaultdict(set)
    for c, m in cases.items():
        if m["subset"] is None:
            continue
        for w in m["windows"]:
            want[m["snap"]].add(w)
            want["fixed-" + c].add(w)
    os.makedirs(os.path.join(out, "lists"), exist_ok=True)
    for label, ws in want.items():
        with open(os.path.join(out, "lists", label + ".tsv"), "w") as f:
            for (fi, fn) in sorted(ws):
                f.write("%s\t%s\n" % (fi, fn))
    # clean snapshots: their functions come from a split-only listing the shell script made
    for s, role in run_set.items():
        if role != "negative":
            continue
        listing = os.path.join(out, "split-" + s, "functions.tsv")
        fs = [(d["file"], d["function"]) for d in table(listing)]
        if s.startswith("tld-"):
            fs = fs[::CLEAN_EVERY]
        with open(os.path.join(out, "lists", s + ".tsv"), "w") as f:
            for (fi, fn) in fs:
                f.write("%s\t%s\n" % (fi, fn))


def load(out, label):
    """(file, function) -> dict(p={question: p}, llm=dict or None)"""
    d = {}
    sp = os.path.join(out, label, "screen.tsv")
    if not os.path.exists(sp):
        return d
    for r in table(sp):
        e = d.setdefault((r["file"], r["function"]), dict(p={}, llm=None))
        e["p"][r["question"]] = float(r["p"])
    lp = os.path.join(out, label, "llm.tsv")
    if os.path.exists(lp):
        for r in table(lp):
            key = (r["file"], r["function"])
            if key in d:
                d[key]["llm"] = r
    return d


def flag(e):
    return max(e["p"].values()) > 0.5


def top(e):
    q = max(e["p"], key=lambda k: e["p"][k])
    return q, e["p"][q]


def llm_bug(e):
    return e["llm"] is not None and e["llm"]["bug"] == "1"


def tally(title, items, say):
    """items: list of (decider flagged, llm bug)"""
    n = len(items)
    both = sum(1 for a, b in items if a and b)
    donly = sum(1 for a, b in items if a and not b)
    lonly = sum(1 for a, b in items if b and not a)
    neither = n - both - donly - lonly
    say("%-34s %4d   decider %3d   LLM %3d   both %3d   decider only %3d   LLM only %3d   neither %3d"
        % (title, n, both + donly, both + lonly, both, donly, lonly, neither))


def score(bench, out):
    run_set, cases = bench_info(bench)
    lines = []
    say = lines.append
    md = ["# tldcheck: decision model and LLM, case by case", "",
          "Each case: the known bug (from the bench), what the decision model said on the buggy and on "
          "the fixed function (highest question and its probability; flagged when > 0.5), and what the "
          "LLM said. A case is found by a model when it flags or calls buggy one of the case's functions.",
          ""]
    per_subset = defaultdict(list)
    fixed_items = []
    disc = defaultdict(lambda: [0, 0])     # subset -> [decider, llm]: says bug on bug tree, not on fixed
    kind_match = [0, 0]
    for c in sorted(cases):
        m = cases[c]
        if m["subset"] is None:
            continue
        bug = load(out, m["snap"])
        fix = load(out, "fixed-" + c)
        es = [bug[w] for w in m["windows"] if w in bug]
        fs = [fix[w] for w in m["windows"] if w in fix]
        d_hit = any(flag(e) for e in es)
        l_hit = any(llm_bug(e) for e in es)
        per_subset[m["subset"]].append((d_hit, l_hit))
        if fs:
            d_fix = any(flag(e) for e in fs)
            l_fix = any(llm_bug(e) for e in fs)
            fixed_items.append((d_fix, l_fix))
            disc[m["subset"]][0] += d_hit and not d_fix
            disc[m["subset"]][1] += l_hit and not l_fix
        if l_hit and m["subset"] == "gap-real":
            kinds = {e["llm"]["kind"] for e in es if llm_bug(e)}
            kind_match[1] += 1
            kind_match[0] += CAUSE_KIND.get(m["cause"], "?") in kinds
        md.append("## %s  (%s, %s%s)" % (c, m["subset"], m["cause"], ", exposed" if m["exposed"] == "yes" else ""))
        md.append("")
        md.append("Known bug: %s" % m["expected"])
        md.append("")
        if not es:
            md.append("Not screened: the case's functions were not found (a macro window, or the tree did not build a listing).")
            md.append("")
            continue
        for w in m["windows"]:
            if w not in bug:
                continue
            e = bug[w]
            ef = fix.get(w)
            q, p = top(e)
            line = "- `%s` (%s): decider %s %.2f%s" % (w[1], w[0], q, p, " **flagged**" if p > 0.5 else "")
            if ef is not None:
                qf, pf = top(ef)
                line += "; after the fix %s %.2f%s" % (qf, pf, " **flagged**" if pf > 0.5 else "")
            md.append(line)
            l = e["llm"]
            if l is None:
                md.append("  - LLM: not asked")
            elif l["bug"] == "1":
                md.append("  - LLM: **bug** (%s): %s" % (l["kind"], l["why"]))
                md.append("    - input: %s; expected: %s; actual: %s" % (l["input"], l["expected"], l["actual"]))
            elif l["bug"] == "0":
                md.append("  - LLM: no bug")
            else:
                md.append("  - LLM: call failed: %s" % l["why"])
            if ef is not None and ef["llm"] is not None:
                lf = ef["llm"]
                md.append("  - LLM after the fix: %s" % ({"1": "**bug** (%s): %s" % (lf["kind"], lf["why"]),
                                                          "0": "no bug"}.get(lf["bug"], "call failed")))
        md.append("")

    clean = []
    for s, role in run_set.items():
        if role == "negative":
            clean += [(flag(e), llm_bug(e)) for e in load(out, s).values()]

    say("Who finds what (a case counts when a model flags or calls buggy one of its functions)")
    say("")
    for sub in ("gap-real", "gap-choice", "gap-seeded", "caught-by-controls"):
        if per_subset[sub]:
            tally("buggy, " + sub, per_subset[sub], say)
    tally("the same functions after the fix", fixed_items, say)
    tally("clean functions", clean, say)
    say("")
    say("Says bug on the buggy version and not on the fixed one (decider / LLM):")
    for sub in ("gap-real", "gap-choice", "gap-seeded", "caught-by-controls"):
        if per_subset[sub]:
            say("   %-20s %d / %d of %d" % (sub, disc[sub][0], disc[sub][1], len(per_subset[sub])))
    if kind_match[1]:
        say("")
        say("gap-real cases the LLM calls buggy: its kind matches the bench's cause in %d of %d" % tuple(kind_match))
    llm_secs = []
    for label in os.listdir(out):
        lp = os.path.join(out, label, "llm.tsv")
        if os.path.exists(lp):
            llm_secs += [float(r["seconds"]) for r in table(lp)]
    if llm_secs:
        say("")
        say("LLM calls %d, %.1f s each on average (wall time of one call; calls run on several threads)"
            % (len(llm_secs), sum(llm_secs) / len(llm_secs)))
    say("")
    say("Case by case: %s" % os.path.join(out, "compare.md"))
    with open(os.path.join(out, "compare.md"), "w") as f:
        f.write("\n".join(md + ["## Tally", "", "```"] + lines + ["```", ""]))
    print("\n".join(lines))


if __name__ == "__main__":
    {"lists": lists, "score": score}[sys.argv[1]](sys.argv[2], sys.argv[3])
