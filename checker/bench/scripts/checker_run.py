# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""checker_run.py: the parts of run_checker.sh and gate.sh that read the scorer's data.

  gap CONTROLS_RUN
      The cases the controls miss (score.py's control-missed, valid), one per line:
      case<TAB>scoring snapshot<TAB>real (yes: gap-real, no: seeded, contract choice or exposed).
  agree RUN_DIR...
      The judge / Rule A agreement check (PLAN 4.4). Every finding of a producer that carries a
      witness and was given a Rule A row on a bug tree must have a first run that fails
      (rulea.tsv, column runs). Prints "agreement: checked N, disagree K, unchecked U"; exit 1
      when K > 0. A finding on a clean tree, or on a snapshot with no case, has no Rule A row:
      it is "unchecked".
  srcfiles OUTFILE
      Write the SHA-256 of every source file the checker is built from (checker/src, the
      CMakeLists.txt of the checker, ../tld.h and ../tld_doc.h) to OUTFILE and print the
      SHA-256 of that list.
  srcdiff SRCFILES
      Compare the current source files with a srcfiles.tsv; print the areas that changed
      (judge build proc record index prompts other), one per line.
  history --run RUN --results DIR --controls CTL --producer NAME --status run|baseline
          --history FILE --wall S --outbase DIR [--note TEXT] RUN_DIR...
      Write tables/{perrun,sets,artifacts}.tsv of results/RUN, read the multi-run tables and
      append the line of the run to the history file (header written when the file is new).
  models
      The model line of the history (names, digests, release dates, cutoffs), from the environment.
  baseline --history FILE [--run NAME]
      The frozen baseline of gate.sh: the one history line whose status is `baseline` (or, with
      --run, the one of that run). Prints key<TAB>value per column; exit 2 when there is not
      exactly one.
  verdicts-diff OLD NEW      the judge layer: the verdict records (id, function, category, verdict,
                             runs, status, file, line, kind, test_hash) of two verdicts.jsonl; exit 1
                             on any difference, which is shown.
  index-diff OLD NEW         the index layer: two index.jsonl; exit 1 when they differ, with the records
                             that were added, removed or changed.
  replay-check STATS_TSV     exit 1 when a model call was made (records - from_cache > 0 in any step).
  findings-same OLD NEW OLDOUT NEWOUT   the two findings.tsv, the out directory prefix replaced by
                             @OUT@, must be byte-identical; exit 1 and show the difference otherwise.
  compare --controls CTL BASE_RESULTS_DIR NEW_RESULTS_DIR [--bar N]
      The fresh-run layer of gate.sh: pass^R cases lost and gained, recall, reading cost.
      Exit 1 when a case of the baseline's pass^R set is lost or the reading cost of the new
      run is above the bar.

Standard library only; run with `uv run python -I`.
"""
import datetime
import hashlib
import json
import os
import subprocess
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # importing score.py must not leave a __pycache__ in the bench
sys.path.insert(0, HERE)
import score  # noqa: E402  (reads TLDCHECK_BENCH like the other scripts)

BENCH = score.BENCH
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))  # bench/scripts -> bench -> checker -> repository
CANARY = score.CANARY

# source file -> the area of the gate (PLAN 5.4) whose check covers a change in it
AREAS = {
    "judge": ["judge"],
    "build": ["build"],
    "proc": ["proc", "tmp"],
    "record": ["record", "report", "project"],
    "index": ["index"],
    "prompts": ["prompts", "cand", "claims", "testgen"],
}


def table(path):
    return score.table(path)


def scoring_snapshots():
    out = {}
    with open(os.path.join(BENCH, "devset.tsv")) as f:
        for line in f:
            p = line.rstrip("\n").split("\t")
            if p and p[0] == "case" and len(p) > 2 and p[1] != "case_columns":
                out[p[1]] = p[2]
    return out


def gap_cases(controls):
    truth = score.Truth()
    C = score.analyse(controls, truth)
    snaps = scoring_snapshots()
    rows = []
    for c in C["cases"]:
        if C["verdicts"][c.id].startswith("control-missed"):
            real = c.one("source") != "seeded" and c.one("contract") != "choice" and c.id not in truth.exposed
            rows.append((c.id, snaps.get(c.id, c.pre), "yes" if real else "no"))
    return truth, C, sorted(rows)


def cmd_gap(controls):
    for r in gap_cases(controls)[2]:
        print("\t".join(r))


# ------------------------------------------------------------------ agreement
def agreement(rundirs):
    checked = disagree = unchecked = 0
    detail = []
    for rd in rundirs:
        findings, _status, rulea, _k, _t = score.load_run(rd)
        runs = {}
        for r in table(os.path.join(rd, "rulea.tsv")):
            if r["verdict"] != "n/a":
                runs.setdefault(r["finding"], r["runs"])
        for label, rows in sorted(findings.items()):
            if "+" in label:
                continue
            for r in rows:
                if r["producer"] in score.CONTROLS or r.get("witness", "-") == "-":
                    continue
                h = score.finding_hash(r)
                if h not in runs:
                    unchecked += 1
                    continue
                checked += 1
                if runs[h].split(",")[0] != "fail":
                    disagree += 1
                    detail.append("%s %s:%s %s rulea runs %s" % (label, r["file"], r["line"], r["producer"], runs[h]))
    return checked, disagree, unchecked, detail


def cmd_agree(rundirs):
    checked, disagree, unchecked, detail = agreement(rundirs)
    for d in detail:
        print("disagree: " + d)
    print("agreement: checked %d, disagree %d, unchecked %d" % (checked, disagree, unchecked))
    sys.exit(1 if disagree else 0)


# ------------------------------------------------------------------ source files
def source_files():
    out = []
    src = os.path.join(REPO, "checker", "src")
    for f in sorted(os.listdir(src)):
        if f.endswith((".c", ".h")):
            out.append(os.path.join("checker", "src", f))
    for extra in ("checker/CMakeLists.txt", "tld.h", "tld_doc.h"):
        if os.path.exists(os.path.join(REPO, extra)):
            out.append(extra)
    return out


def sha_file(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def current_sources():
    return {rel: sha_file(os.path.join(REPO, rel)) for rel in source_files()}


def src_hash(d):
    h = hashlib.sha256()
    for k in sorted(d):
        h.update(("%s %s\n" % (k, d[k])).encode())
    return h.hexdigest()


def cmd_srcfiles(outfile):
    d = current_sources()
    with open(outfile, "w") as f:
        f.write(CANARY + "\n")
        for k in sorted(d):
            f.write("%s\t%s\n" % (k, d[k]))
    print(src_hash(d))


def area_of(rel):
    base = os.path.splitext(os.path.basename(rel))[0]
    if rel.startswith("checker/src/"):
        for area, names in AREAS.items():
            if base in names:
                return area
    return "other"


def cmd_srcdiff(path):
    old = {}
    with open(path) as f:
        for line in f:
            if line.strip() and not line.startswith("#"):
                k, v = line.rstrip("\n").split("\t")
                old[k] = v
    new = current_sources()
    changed = {area_of(k) for k in set(old) | set(new) if old.get(k) != new.get(k)}
    for a in sorted(changed):
        print(a)


# ------------------------------------------------------------------ measurement
def measure(controls, rundirs):
    """Per producer, per run: recall on gap-real, matched cases, findings by kind of tree."""
    truth, C, gaprows = gap_cases(controls)
    gap = [c for c in C["cases"] if any(r[0] == c.id and r[2] == "yes" for r in gaprows)]
    runs = [score.analyse(r, truth) for r in rundirs]
    producers = sorted({p for A in runs for p in A["producers"] if p not in score.CONTROLS})
    out = {}
    for p in producers:
        per = []
        for A in runs:
            hits = {c.id for c in gap if A["cells"].get((c.id, p), ("miss",))[0] == "hit"}
            total = ub = uc = fixed = 0
            for label, rows in A["findings"].items():
                if label in truth.snapshots:
                    neg = truth.snapshots[label].get("role") == "negative"
                    for r in rows:
                        if r["producer"] != p:
                            continue
                        total += 1
                        what, info = score.classify(r, label, truth, A["rulea"], A["wsha"])
                        if what == "fp" or (what == "adjudicated" and not info.startswith("real-bug")):
                            if neg:
                                uc += 1
                            else:
                                ub += 1
                elif "+" in label and not label.startswith("witness+"):
                    fixed += sum(1 for r in rows if r["producer"] == p)
            # the share of gap cases where the producer still reports in the patched function on
            # the fixed tree (a finding with a witness is never matched there by score.py)
            paired = 0
            for c in gap:
                post = c.pre + "+" + c.id
                if any(r["producer"] == p and score.in_window(r, c, post) for r in A["findings"].get(post, [])):
                    paired += 1
            matched = set(A["per"][p]["matched_cases"]) if p in A["per"] else set()
            per.append(dict(hits=hits, matched=matched, total=total, unmatched_bug=ub, unmatched_clean=uc,
                            fixed=fixed, paired=paired))
        out[p] = per
    return truth, gap, out


def reading_cost(total, matched):
    return float("inf") if matched == 0 and total > 0 else (0.0 if total == 0 else total / matched)


def fmt_cost(x):
    return "inf" if x == float("inf") else "%.2f" % x


# ------------------------------------------------------------------ models and cost
def http_json(url):
    try:
        with urllib.request.urlopen(url, timeout=5) as r:
            return json.load(r)
    except Exception:
        return None


def model_info():
    host = os.environ.get("TLD_AI_HOST") or "http://localhost:11434"
    tags = http_json(host.rstrip("/") + "/api/tags")
    ver = http_json(host.rstrip("/") + "/api/version")
    models = {}
    p = os.path.join(BENCH, "models.tsv")
    if os.path.exists(p):
        for r in table(p):
            models[r["model"]] = r
    digests = {}
    for m in (tags or {}).get("models", []):
        digests[m.get("name", "")] = m.get("digest", "-")
    desc = []
    for role, env in (("llm", "TLD_AI_LLM"), ("decider", "TLD_AI_DECIDER")):
        name = os.environ.get(env) or "-"
        d = digests.get(name) or digests.get(name + ":latest") or "-"
        base = name.split(":")[0]
        r = models.get(name) or models.get(base) or {}
        desc.append("%s=%s digest=%s release=%s cutoff=%s" % (
            role, name, d[:19].replace("sha256:", ""), r.get("release", "-") or "-", r.get("cutoff", "-") or "-"))
    return "; ".join(desc), (ver or {}).get("version", "-")


def cost(outbase, labels_runs):
    calls = cached = ptok = otok = 0
    secs = 0.0
    for rd in labels_runs:
        base = os.path.join(outbase, rd)
        if not os.path.isdir(base):
            continue
        for label in sorted(os.listdir(base)):
            p = os.path.join(base, label, "stats.tsv")
            if not os.path.exists(p):
                continue
            for r in table(p):
                calls += int(r["records"]) - int(r["from_cache"])
                cached += int(r["from_cache"])
                ptok += int(r["prompt_tokens"])
                otok += int(r["output_tokens"])
                secs += float(r["seconds"])
    return calls, cached, ptok, otok, secs


def artifacts(outbase, R, resdir):
    rows = []
    for i in range(1, R + 1):
        base = os.path.join(outbase, "run%d" % i)
        if not os.path.isdir(base):
            continue
        for label in sorted(os.listdir(base)):
            d = os.path.join(base, label)
            if not os.path.isdir(d):
                continue
            for name in ("index.jsonl", "claims.jsonl", "verdicts.jsonl"):
                p = os.path.join(d, name)
                if os.path.exists(p):
                    rows.append((i, label, name, sha_file(p)))
    with open(os.path.join(resdir, "tables", "artifacts.tsv"), "w") as f:
        f.write(CANARY + "\nrun\tlabel\tfile\tsha256\n")
        for r in rows:
            f.write("%d\t%s\t%s\t%s\n" % r)
    return rows


def run_json(outbase):
    p = os.path.join(outbase, "run1")
    if os.path.isdir(p):
        for label in sorted(os.listdir(p)):
            q = os.path.join(p, label, "run.json")
            if os.path.exists(q):
                with open(q) as f:
                    return json.load(f)
    return {}


def git(*a):
    try:
        return subprocess.run(["git", "-C", REPO] + list(a), capture_output=True, text=True, check=True).stdout.strip()
    except Exception:
        return ""


def prompt_changes():
    p = os.path.join(BENCH, "prompt_changes.tsv")
    if not os.path.exists(p):
        return "-"
    n = 0
    with open(p) as f:
        rows = [l for l in f if l.strip() and not l.startswith("#")]
    return str(max(len(rows) - 1, 0))


HISTORY_COLUMNS = [
    "date", "status", "run", "producer", "checker_commit", "checker_src_sha256", "devset_sha256", "controls_run",
    "R", "seeds", "models", "ollama_version", "num_ctx",
    "n_gap", "recall_mean", "recall_min", "recall_max", "recall_per_run", "pass_all", "pass_any", "flips",
    "unmatched_bug_per_run", "unmatched_fixed_per_run", "unmatched_clean_per_run", "paired_fixed_per_run",
    "reading_cost_per_run", "agreement", "wall_seconds", "calls", "cached", "prompt_tokens", "output_tokens",
    "sha_index", "sha_claims", "sha_verdicts", "prompt_changes", "out_dir", "note",
]


def cmd_history(args):
    opt = {}
    rundirs = []
    i = 0
    while i < len(args):
        if args[i].startswith("--"):
            opt[args[i][2:]] = args[i + 1]
            i += 2
        else:
            rundirs.append(args[i])
            i += 1
    R = len(rundirs)
    resdir = os.path.join(opt["results"], opt["run"])
    os.makedirs(os.path.join(resdir, "tables"), exist_ok=True)
    truth, gap, meas = measure(opt["controls"], rundirs)
    # the producer's own name is the one in its findings (the wrapper tldcheck.sh writes "tldcheck");
    # a producer that wrote no row has none
    pname = next(iter(meas)) if meas else os.path.basename(opt["producer"])
    per = meas.get(pname) or [dict(hits=set(), matched=set(), total=0, unmatched_bug=0, unmatched_clean=0, fixed=0,
                                    paired=0) for _ in rundirs]
    # per run and per case tables
    with open(os.path.join(resdir, "tables", "perrun.tsv"), "w") as f:
        f.write(CANARY + "\nrun\trecall_gap_real\tn_gap\tmatched_cases\tfindings\tunmatched_bug\tunmatched_fixed\tunmatched_clean\t"
                "paired_fixed\treading_cost\n")
        for i, m in enumerate(per, 1):
            f.write("%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n" % (
                i, len(m["hits"]), len(gap), len(m["matched"]), m["total"], m["unmatched_bug"], m["fixed"],
                m["unmatched_clean"], m["paired"], fmt_cost(reading_cost(m["total"], len(m["matched"])))))
    with open(os.path.join(resdir, "tables", "sets.tsv"), "w") as f:
        f.write(CANARY + "\ncase\tgap_real\truns_matched\truns\n")
        for c in gap:
            f.write("%s\tyes\t%d\t%d\n" % (c.id, sum(1 for m in per if c.id in m["hits"]), R))
    # the numbers of score.py --multi, recomputed from the same classification (its tables are in
    # tables/multi.tsv when the producer wrote a row)
    hit_sets = [m["hits"] for m in per]
    all_ = set.intersection(*hit_sets) if hit_sets else set()
    any_ = set.union(*hit_sets) if hit_sets else set()
    recalls = [len(h) for h in hit_sets]
    checked, disagree, unchecked, detail = agreement(rundirs)
    art = artifacts(opt["outbase"], R, resdir)

    def shas(fname):
        return ",".join("%s=%s" % (l, s[:12]) for i, l, n, s in art if i == 1 and n == fname and "+" not in l) or "-"

    calls, cached, ptok, otok, _secs = cost(opt["outbase"], ["run%d" % i for i in range(1, R + 1)])
    models, ollama = model_info()
    rj = run_json(opt["outbase"])
    src = current_sources()
    commit = git("rev-parse", "--short=12", "HEAD") or "-"
    if git("status", "--porcelain", "--", "checker/src", "checker/CMakeLists.txt"):
        commit += "+dirty"
    devset = ""
    with open(os.path.join(BENCH, "devset.tsv")) as f:
        for line in f:
            if line.startswith("inputs_sha256\t"):
                devset = line.split("\t")[1].strip()
    row = {
        "date": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "status": opt.get("status", "run"), "run": opt["run"], "producer": pname, "checker_commit": commit,
        "checker_src_sha256": src_hash(src)[:16], "devset_sha256": devset[:16],
        "controls_run": os.path.basename(os.path.abspath(opt["controls"])),
        "R": str(R), "seeds": ",".join(str(i) for i in range(1, R + 1)), "models": models, "ollama_version": ollama,
        "num_ctx": str(rj.get("num_ctx", "-")),
        "n_gap": str(len(gap)), "recall_mean": "%.3f" % (sum(recalls) / R if R else 0.0), "recall_min": str(min(recalls) if recalls else 0),
        "recall_max": str(max(recalls) if recalls else 0), "recall_per_run": "|".join(str(x) for x in recalls),
        "pass_all": str(len(all_)), "pass_any": str(len(any_)), "flips": ",".join(sorted(any_ - all_)) or "-",
        "unmatched_bug_per_run": "|".join(str(x["unmatched_bug"]) for x in per),
        "unmatched_fixed_per_run": "|".join(str(x["fixed"]) for x in per),
        "unmatched_clean_per_run": "|".join(str(x["unmatched_clean"]) for x in per),
        "paired_fixed_per_run": "|".join(str(x["paired"]) for x in per),
        "reading_cost_per_run": "|".join(fmt_cost(reading_cost(x["total"], len(x["matched"]))) for x in per),
        "agreement": "%d/%d (unchecked %d)" % (disagree, checked, unchecked),
        "wall_seconds": opt.get("wall", "-"), "calls": str(calls), "cached": str(cached),
        "prompt_tokens": str(ptok), "output_tokens": str(otok),
        "sha_index": shas("index.jsonl"), "sha_claims": shas("claims.jsonl"), "sha_verdicts": shas("verdicts.jsonl"),
        "prompt_changes": prompt_changes(), "out_dir": opt["outbase"] if opt.get("keep_out") == "yes" else "-",
        "note": opt.get("note", "-") or "-",
    }
    hp = opt["history"]
    new = not os.path.exists(hp)
    with open(hp, "a") as f:
        if new:
            f.write(CANARY + "\n" + "\t".join(HISTORY_COLUMNS) + "\n")
        f.write("\t".join(row[c].replace("\t", " ").replace("\n", " ") for c in HISTORY_COLUMNS) + "\n")
    with open(os.path.join(resdir, "tables", "history_line.tsv"), "w") as f:
        f.write(CANARY + "\n" + "\t".join(HISTORY_COLUMNS) + "\n" + "\t".join(row[c] for c in HISTORY_COLUMNS) + "\n")
    print("history: %s recall %s/%s (min %s, max %s), pass^%d %s, agreement %s" % (
        opt["run"], row["recall_mean"], row["n_gap"], row["recall_min"], row["recall_max"], R, row["pass_all"], row["agreement"]))


# ------------------------------------------------------------------ gate: fresh layer
def read_sets(resdir):
    return {r["case"]: (int(r["runs_matched"]), int(r["runs"])) for r in table(os.path.join(resdir, "tables", "sets.tsv"))}


def cmd_compare(args):
    controls = args[args.index("--controls") + 1]
    bar = float(args[args.index("--bar") + 1]) if "--bar" in args else 2.0
    pos, skip = [], False
    for i, x in enumerate(args):
        if skip:
            skip = False
        elif x in ("--controls", "--bar"):
            skip = True
        else:
            pos.append(x)
    base, new = pos[0], pos[1]
    bs, ns = read_sets(base), read_sets(new)
    b_all = {c for c, (k, n) in bs.items() if k == n and n > 0}
    n_all = {c for c, (k, n) in ns.items() if k == n and n > 0}
    lost, gained = sorted(b_all - n_all), sorted(n_all - b_all)
    pb = table(os.path.join(base, "tables", "perrun.tsv"))
    pn = table(os.path.join(new, "tables", "perrun.tsv"))

    def mean(rows, k):
        return sum(float(r[k]) for r in rows) / len(rows) if rows else 0.0

    print("pass^R set: baseline %d cases, new %d cases" % (len(b_all), len(n_all)))
    print("cases lost (in the baseline's pass^R set, not in the new one): %s" % (", ".join(lost) or "none"))
    print("cases gained: %s" % (", ".join(gained) or "none"))
    print("recall on gap-real, mean per run: baseline %.2f, new %.2f (of %s)" % (
        mean(pb, "recall_gap_real"), mean(pn, "recall_gap_real"), pn[0]["n_gap"] if pn else "-"))
    print("unmatched findings per run on bug trees: baseline %.1f, new %.1f; on clean trees: baseline %.1f, new %.1f" % (
        mean(pb, "unmatched_bug"), mean(pn, "unmatched_bug"), mean(pb, "unmatched_clean"), mean(pn, "unmatched_clean")))
    costs = [r["reading_cost"] for r in pn]
    worst = max((float("inf") if c == "inf" else float(c)) for c in costs) if costs else 0.0
    print("reading cost per run (findings on snapshot trees / cases matched): %s; bar %.2f" % (", ".join(costs), bar))
    bad = []
    if lost:
        bad.append("lost %d case(s) of the baseline's pass^R set" % len(lost))
    if worst > bar:
        bad.append("reading cost %s is above the bar %.2f" % (fmt_cost(worst), bar))
    for b in bad:
        print("FAIL: " + b)
    sys.exit(1 if bad else 0)


# ------------------------------------------------------------------ gate: the cheap layers
def cmd_baseline(args):
    opt = dict(zip(args[::2], args[1::2]))
    hp = opt["--history"]
    with open(hp) as f:
        lines = [l.rstrip("\n") for l in f if l.strip() and not l.startswith("#")]
    head = lines[0].split("\t")
    rows = [dict(zip(head, l.split("\t"))) for l in lines[1:]]
    rows = [r for r in rows if r["status"] == "baseline" and ("--run" not in opt or r["run"] == opt["--run"])]
    if len(rows) != 1:
        sys.stderr.write("gate: %s has %d baseline line(s), wanted exactly one (mark one with BASELINE=1, or name it "
                         "with --baseline RUN)\n" % (hp, len(rows)))
        sys.exit(2)
    for k in head:
        print("%s\t%s" % (k, rows[0][k]))


def jsonl(path):
    out = []
    if not os.path.exists(path):  # a label with no candidate that reached the judge has no file
        return out
    with open(path) as f:
        for l in f:
            l = l.strip()
            if l:
                out.append(json.loads(l))
    return [r for r in out if "format" not in r]


VERDICT_KEYS = ("function", "category", "n", "verdict", "runs", "status", "file", "line", "kind", "test_hash")


def cmd_verdicts_diff(old, new):
    a = {r["id"]: r for r in jsonl(old)}
    b = {r["id"]: r for r in jsonl(new)}
    diffs = []
    for i in sorted(set(a) | set(b)):
        if i not in b:
            diffs.append("%s: only in the stored run (%s %s)" % (i, a[i].get("function"), a[i].get("verdict")))
        elif i not in a:
            diffs.append("%s: only in the new judging (%s %s)" % (i, b[i].get("function"), b[i].get("verdict")))
        else:
            d = [k for k in VERDICT_KEYS if a[i].get(k) != b[i].get(k)]
            if d:
                diffs.append("%s %s|%s: %s" % (i, a[i].get("function"), a[i].get("category"),
                                              ", ".join("%s %s -> %s" % (k, a[i].get(k), b[i].get(k)) for k in d)))
    for d in diffs:
        print(d)
    sys.exit(1 if diffs else 0)


def cmd_index_diff(old, new):
    with open(old, "rb") as f1, open(new, "rb") as f2:
        if f1.read() == f2.read():
            sys.exit(0)
    a = {(r["name"], r["file"]): r for r in jsonl(old)}
    b = {(r["name"], r["file"]): r for r in jsonl(new)}
    n = 0
    for k in sorted(set(a) | set(b)):
        if k not in b:
            print("removed: %s (%s)" % k)
            n += 1
        elif k not in a:
            print("added: %s (%s)" % k)
            n += 1
        elif a[k] != b[k]:
            print("changed: %s (%s): %s" % (k + (", ".join(f for f in sorted(a[k]) if a[k].get(f) != b[k].get(f)),)))
            n += 1
    if n == 0:
        print("the files differ in bytes only (order or spacing)")
    sys.exit(1)


def cmd_replay_check(stats):
    miss = 0
    for r in table(stats):
        miss += int(r["records"]) - int(r["from_cache"])
    print("model calls made in the replay: %d" % miss)
    sys.exit(1 if miss else 0)


def cmd_findings_same(old, new, oldout, newout):
    def norm(path, out):
        if not os.path.exists(path):  # a run without findings has no findings.tsv
            return []
        with open(path) as f:
            return f.read().replace(out.rstrip("/") + "/", "@OUT@/").splitlines()
    a, b = norm(old, oldout), norm(new, newout)
    if a == b:
        sys.exit(0)
    import difflib
    for l in list(difflib.unified_diff(a, b, "stored", "replay", lineterm=""))[:20]:
        print(l)
    sys.exit(1)


def main():
    a = sys.argv[1:]
    if not a:
        sys.exit(__doc__)
    cmd, rest = a[0], a[1:]
    if cmd == "gap":
        cmd_gap(rest[0])
    elif cmd == "agree":
        cmd_agree(rest)
    elif cmd == "srcfiles":
        cmd_srcfiles(rest[0])
    elif cmd == "srcdiff":
        cmd_srcdiff(rest[0])
    elif cmd == "history":
        cmd_history(rest)
    elif cmd == "compare":
        cmd_compare(rest)
    elif cmd == "baseline":
        cmd_baseline(rest)
    elif cmd == "models":
        print(model_info()[0])
    elif cmd == "verdicts-diff":
        cmd_verdicts_diff(*rest)
    elif cmd == "index-diff":
        cmd_index_diff(*rest)
    elif cmd == "replay-check":
        cmd_replay_check(rest[0])
    elif cmd == "findings-same":
        cmd_findings_same(*rest)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
