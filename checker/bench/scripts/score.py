# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""score.py RUNDIR [--write-controls] [--compare A B]
score.py --multi RUN1 RUN2 ... --controls CONTROLS_RUN --out DIR [--aggregate]   (R producer runs, see multi_run)
score.py --check-controls TOOLS_FILE

Score every producer in a run against the truth of the bench (03-bench-design sections
6 and 7). A pure function of the committed files: the same inputs give the same tables.

Inputs
  RUNDIR/findings/<label>.tsv   findings rows (normalise.py, or any producer). label:
                                <snapshot>          the snapshot's tree
                                <snapshot>+<case>   the case's post tree (paired negative)
                                witness+<case>      the *-witness controls of the case
  RUNDIR/status/<label>.tsv     control<TAB>unit<TAB>status, written by run_controls.sh
                                (timeouts, programs that did not build, OOM sweep reach)
  RUNDIR/tools                  tool versions of the run
  RUNDIR/kloc.tsv               snapshot<TAB>non-blank lines<TAB>files (run_controls.sh)
  RUNDIR/rulea.tsv              optional, from rulea.py: Rule A results of findings that
                                carry a witness
  RUNDIR/witnesses.tsv          optional, from rulea.py: finding -> hash of its witness source
                                (adjudications.tsv may key a finding as "w:<hash>")
  bench: cases/*/case.tsv, cases/*/window*.tsv, presence.tsv, validation.tsv,
         snapshots/*/snapshot.tsv, adjudications.tsv, exposure.tsv

Outputs (RUNDIR/tables/)
  cases.tsv        case x control: hit <line> | miss | timeout | n/a | not-run, verdict
  producers.tsv    per producer: recall (Wilson 95%), precision, FP/KLOC (exact
                   Poisson 95%), paired FP rate, duplicates, set aside
  report.txt       the same as readable text
--write-controls   also writes cases/<id>/controls.tsv (the measured manifest columns)
--compare A B      McNemar's exact test between producers A and B on the valid cases
--aggregate        no per-case output (heldout.sh): cases.tsv is not written and case ids
                   are replaced by counts

Matching (section 6.1). One rule per finding. A finding f on snapshot S matches case c
when c is present on S and
  (Rule A) f has a witness: rulea.tsv records fail/pass/fail for (f, c); or
  (Rule B) f has no witness (witness "-"): f's file and line lie in a window of c on S
           and f's kind is one of c's kinds.
Recall is scored on the case's pre snapshot. A Rule B hit of a control counts as a catch
only when it separates the bug from the fix: some fitting finding (same producer, kind
and message) in the case's window on pre occurs fewer times in the window on the post
tree. A Rule B hit that stays on the post tree is shown as "stays <line>" and is not a
catch (it is an unrelated warning in the same function). Findings in a window of a case
whose presence on S is unknown, or whose fix does not apply on S (Rule A "n/a"), are set
aside, never counted as false positives.
Standard library only; run with `uv run python -I`.
"""
import hashlib
import math
import os
import sys

BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CANARY = "# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d"

STATIC = ["clang-W", "gcc-W", "gcc-An", "clang-An", "tidy", "clang-An-max", "tidy-max"]
TESTS = ["asan-tests", "ubx-tests", "tsan-tests", "oom-tests", "fuzz-tests"]
WITNESS = ["asan-witness", "ubx-witness", "tsan-witness"]
CONTROLS = STATIC + TESTS + WITNESS
Z = 1.959963984540054  # the 97.5% point of the standard normal: 95% two-sided intervals


# ---------------------------------------------------------------- reading
def kv(path):
    rows = []
    with open(path) as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#") or "\t" not in line:
                continue
            k, v = line.split("\t", 1)
            rows.append((k, v))
    return rows


def table(path):
    """Rows of a headed TSV as dicts (comment lines skipped)."""
    out = []
    if not os.path.exists(path):
        return out
    with open(path) as f:
        lines = [l.rstrip("\n") for l in f if l.strip() and not l.startswith("#")]
    if not lines:
        return out
    head = lines[0].split("\t")
    for l in lines[1:]:
        out.append(dict(zip(head, l.split("\t"))))
    return out


def sha(*paths):
    h = hashlib.sha256()
    for p in paths:
        with open(p, "rb") as f:
            h.update(f.read())
    return h.hexdigest()


class Case:
    def __init__(self, cid):
        self.id = cid
        self.dir = os.path.join(BENCH, "cases", cid)
        rows = kv(os.path.join(self.dir, "case.tsv"))
        self.f = {}
        for k, v in rows:
            self.f.setdefault(k, []).append(v)
        self.pre = self.one("pre")
        self.kinds = set(self.f.get("kind", []))
        self.windows = {}

    def one(self, k, default="-"):
        return self.f.get(k, [default])[0]

    def window(self, label):
        """Windows of this case on a tree: [(file, first, last)]."""
        if label not in self.windows:
            if label == self.pre:
                name = "window.tsv"
            elif label == self.pre + "+" + self.id:
                name = "window.post.tsv"
            else:
                name = "window.%s.tsv" % label
            p = os.path.join(self.dir, name)
            w = []
            if os.path.exists(p):
                for k, v in kv(p):
                    if k == "window":
                        file, a, b = v.split("\t")[:3]
                        w.append((file, int(a), int(b)))
            self.windows[label] = w
        return self.windows[label]

    def inputs_hash(self):
        files = ["case.tsv", self.one("fix"), self.one("witness"), "window.tsv"]
        return sha(*[os.path.join(self.dir, x) for x in files if os.path.exists(os.path.join(self.dir, x))])


def load_cases():
    cdir = os.path.join(BENCH, "cases")
    return {c: Case(c) for c in sorted(os.listdir(cdir)) if os.path.isdir(os.path.join(cdir, c))}


# ---------------------------------------------------------------- statistics
def wilson(k, n):
    if n == 0:
        return (float("nan"), float("nan"))
    p = k / n
    d = 1 + Z * Z / n
    c = (p + Z * Z / (2 * n)) / d
    h = Z * math.sqrt(p * (1 - p) / n + Z * Z / (4 * n * n)) / d
    return (max(0.0, c - h), min(1.0, c + h))


def pois_cdf(k, mu):
    """P(X <= k) for X ~ Poisson(mu)."""
    if mu == 0:
        return 1.0
    s = 0.0
    for i in range(k + 1):
        s += math.exp(i * math.log(mu) - mu - math.lgamma(i + 1))
    return min(1.0, s)


def poisson_exact(k, alpha=0.05):
    """Exact (Garwood) 95% interval for a Poisson count k, by bisection on the CDF."""
    def solve(f):  # f increasing in mu from negative to positive
        lo, hi = 0.0, max(10.0, 10.0 * (k + 1))
        while f(hi) < 0:
            hi *= 2
        for _ in range(200):
            mid = (lo + hi) / 2
            if f(mid) < 0:
                lo = mid
            else:
                hi = mid
        return (lo + hi) / 2
    lower = 0.0 if k == 0 else solve(lambda mu: (1 - pois_cdf(k - 1, mu)) - alpha / 2)
    upper = solve(lambda mu: alpha / 2 - pois_cdf(k, mu))
    return lower, upper


def mcnemar_exact(b, c):
    """Two-sided exact McNemar p-value from the discordant counts b and c."""
    n = b + c
    if n == 0:
        return 1.0
    k = min(b, c)
    tail = sum(math.comb(n, i) for i in range(k + 1)) / 2 ** n
    return min(1.0, 2 * tail)


def fmt_rate(k, n):
    if n == 0:
        return "%d/%d" % (k, n)
    lo, hi = wilson(k, n)
    return "%d/%d = %.2f [%.2f, %.2f]" % (k, n, k / n, lo, hi)


# ---------------------------------------------------------------- matching
def finding_hash(f):
    key = "|".join([f["producer"], f["snapshot"], f["file"], f["line"], f["kind"], f["message"]])
    return hashlib.sha256(key.encode()).hexdigest()[:16]


def adjudication(f, truth, wsha):
    """The adjudication of a finding, or None. A finding with a witness is keyed by the hash
    of its witness source ("w:<16 hex>", from witnesses.tsv, written by rulea.py), so the same
    test is judged once however its message reads; any other finding by finding_hash."""
    w = wsha.get(finding_hash(f))
    if w and ("w:" + w) in truth.adjud:
        return truth.adjud["w:" + w]
    return truth.adjud.get(finding_hash(f))


def rule_b(f, case, label):
    if f["kind"] not in case.kinds or f["file"] == "-":
        return False
    line = int(f["line"])
    return any(f["file"] == file and a <= line <= b for file, a, b in case.window(label))


def in_window(f, case, label):
    if f["file"] == "-":
        return False
    line = int(f["line"])
    return any(f["file"] == file and a <= line <= b for file, a, b in case.window(label))


class Truth:
    def __init__(self):
        self.cases = load_cases()
        self.presence = {}
        for r in table(os.path.join(BENCH, "presence.tsv")):
            self.presence[(r["case"], r["snapshot"])] = r["presence"]
        self.valid = {r["case"]: r["valid"] for r in table(os.path.join(BENCH, "validation.tsv"))}
        self.snapshots = {}
        sdir = os.path.join(BENCH, "snapshots")
        for s in sorted(os.listdir(sdir)):
            p = os.path.join(sdir, s, "snapshot.tsv")
            if os.path.exists(p):
                self.snapshots[s] = dict((k, v) for k, v in kv(p) if k in ("role", "source"))
        self.adjud = {r["finding"]: r for r in table(os.path.join(BENCH, "adjudications.tsv"))}
        self.exposed = {r["case"] for r in table(os.path.join(BENCH, "exposure.tsv"))}

    def scored_cases(self):
        """Cases that count: positive, FAIL_TO_PASS valid on this machine."""
        return [c for c in self.cases.values() if self.valid.get(c.id) == "yes"]

    def state(self, cid, snap):
        """present | absent | unknown, on a snapshot or a post tree (absent by FAIL_TO_PASS)."""
        if "+" in snap:
            s, c = snap.split("+", 1)
            if c == cid:
                return "absent"
            snap = s
        return self.presence.get((cid, snap), "unknown")


def classify(f, label, truth, rulea, wsha=None):
    """('match', [case ids]) | ('aside', [case ids]) | ('adjudicated', verdict) | ('fp', [])."""
    matched, aside = [], []
    for c in truth.cases.values():
        st = truth.state(c.id, label)
        if st == "absent":
            continue
        hit = False
        unscorable = False
        if f.get("witness", "-") != "-":
            ra = rulea.get((finding_hash(f), c.id))
            hit = ra == "match"
            unscorable = ra == "n/a"  # the case's fix does not apply on this snapshot
        else:
            hit = rule_b(f, c, label)
        if st == "present" and hit and truth.valid.get(c.id) == "yes":
            matched.append(c.id)
        elif (st in ("unknown", "unscorable") or unscorable or truth.valid.get(c.id) != "yes") and in_window(f, c, label):
            aside.append(c.id)
    if matched:
        return "match", matched
    if aside:
        return "aside", aside
    a = adjudication(f, truth, wsha or {})
    if a:
        return "adjudicated", a.get("verdict", "fp")
    return "fp", []


# ---------------------------------------------------------------- scoring
def load_run(rundir):
    findings = {}
    fdir = os.path.join(rundir, "findings")
    for name in sorted(os.listdir(fdir)):
        if name.endswith(".tsv"):
            findings[name[:-4]] = table(os.path.join(fdir, name))
    status = {}
    sdir = os.path.join(rundir, "status")
    if os.path.isdir(sdir):
        for name in sorted(os.listdir(sdir)):
            if name.endswith(".tsv"):
                rows = []
                with open(os.path.join(sdir, name)) as f:
                    for l in f:
                        if l.strip() and not l.startswith("#"):
                            rows.append(l.rstrip("\n").split("\t"))
                status[name[:-4]] = rows
    rulea = {}
    for r in table(os.path.join(rundir, "rulea.tsv")):
        rulea[(r["finding"], r["case"])] = r["verdict"]
    kloc = {r["snapshot"]: int(r["lines"]) for r in table(os.path.join(rundir, "kloc.tsv"))}
    tools = ""
    if os.path.exists(os.path.join(rundir, "tools")):
        with open(os.path.join(rundir, "tools")) as f:
            tools = f.read().strip()
    return findings, status, rulea, kloc, tools


def load_wsha(rundir):
    """finding hash -> hash of its witness source (witnesses.tsv, written by rulea.py)."""
    return {r["finding"]: r["wsha"] for r in table(os.path.join(rundir, "witnesses.tsv"))}


def producers_of(findings, status):
    ps = set()
    for rows in findings.values():
        for r in rows:
            ps.add(r["producer"])
    for rows in status.values():
        for r in rows:
            ps.add(r[0])
    order = [p for p in CONTROLS if p in ps]
    return order + sorted(ps - set(CONTROLS))


def fits(r, case, tree, rulea):
    """Does finding r match case on tree? Rule A for a finding with a witness, else Rule B."""
    if r.get("witness", "-") != "-":
        return rulea.get((finding_hash(r), case.id)) == "match"
    return rule_b(r, case, tree)


def cell(case, producer, findings, status, truth, label, rulea):
    """The case x producer cell on one tree: ('hit', line) | ('miss',) | ('timeout',) | ..."""
    threads = case.one("threads") == "yes"
    if producer.startswith("tsan-") and not threads:
        return ("n/a",)
    if producer in WITNESS:
        label_f = "witness+" + case.id
        st = {r[1]: r[2] for r in status.get(label_f, []) if r[0] == producer}
        rows = findings.get(label_f, [])
        tree = case.pre if label == case.pre else label
    else:
        label_f = label
        st = {}
        rows = findings.get(label_f, [])
        tree = label
    lines = sorted(int(r["line"]) for r in rows if r["producer"] == producer and fits(r, case, tree, rulea))
    if lines:
        return ("hit", lines[0])
    sts = [r for r in status.get(label_f, []) if r[0] == producer]
    if producer in WITNESS:
        w = st.get("witness", "")
        if w.startswith("not-run"):
            return ("not-run",)
        if w == "nocompile":
            return ("nocompile",)
        if w == "timeout":
            return ("timeout",)
    if producer == "fuzz-tests":
        # libFuzzer: n/a on a snapshot without targets; "not-reached" (the targets never ran
        # the case's window) is not a miss and is reported apart
        if any(r[1] == "targets" and r[2] == "none" for r in sts):
            return ("n/a",)
        if any(r[1] == "reach " + case.id and r[2] == "not-reached" for r in sts):
            return ("not-reached",)
        if any(r[1] == "reach " + case.id and r[2] == "no-code" for r in sts):
            return ("n/a",)
    # a control ran when its status lists it (run_one.sh writes "control ran"); any other
    # producer ran on every tree that has a findings file
    if producer in CONTROLS and not sts:
        return ("not-run",)
    if producer not in CONTROLS and label_f not in findings:
        return ("not-run",)
    if any(r[2] == "timeout" for r in sts):
        return ("timeout",)
    return ("miss",)


def separating(case, producer, findings):
    """Lines of the Rule B findings of producer in case's window on pre whose (kind, message)
    occurs fewer times in the case's window on the post tree. Empty: nothing separates."""
    post = case.pre + "+" + case.id
    pre_rows = [r for r in findings.get(case.pre, [])
                if r["producer"] == producer and r.get("witness", "-") == "-" and rule_b(r, case, case.pre)]
    post_rows = [r for r in findings.get(post, [])
                 if r["producer"] == producer and r.get("witness", "-") == "-" and rule_b(r, case, post)]
    count = {}
    for r in post_rows:
        k = (r["kind"], r["message"])
        count[k] = count.get(k, 0) + 1
    out = []
    for r in sorted(pre_rows, key=lambda r: int(r["line"])):
        k = (r["kind"], r["message"])
        if count.get(k, 0) > 0:
            count[k] -= 1
        else:
            out.append(int(r["line"]))
    return sorted(out)


def analyse(rundir, truth):
    """Everything score() and multi_run() need from one run: the case x producer cells on the
    pre trees and the post trees, the control verdicts, and the per-producer finding counts."""
    findings, status, rulea, kloc, tools = load_run(rundir)
    wsha = load_wsha(rundir)
    producers = producers_of(findings, status)
    cases = truth.scored_cases()
    all_cases = list(truth.cases.values())
    # case x producer table on the pre tree, and on the post tree (paired)
    cells, paired = {}, {}
    for c in all_cases:
        for p in producers:
            cells[(c.id, p)] = cell(c, p, findings, status, truth, c.pre, rulea)
            if p in WITNESS:
                paired[(c.id, p)] = ("n/a",)
            else:
                post = c.pre + "+" + c.id
                paired[(c.id, p)] = cell(c, p, findings, status, truth, post, rulea) if post in findings or post in status else ("not-run",)
            # A Rule B hit is a catch only when it separates the bug from the fix: some
            # fitting finding on pre is missing (or rarer) in the window on the post tree.
            # Witness findings are scored by Rule A, which is a separation test already.
            if cells[(c.id, p)][0] == "hit" and p not in WITNESS and paired[(c.id, p)][0] == "hit":
                sep = separating(c, p, findings)
                cells[(c.id, p)] = ("hit", sep[0]) if sep else ("stays", cells[(c.id, p)][1])

    def verdict(cid):
        caught = any(cells[(cid, p)][0] == "hit" for p in STATIC + TESTS if (cid, p) in cells)
        if caught:
            return "caught"
        wit = [cells[(cid, p)] for p in WITNESS if (cid, p) in cells]
        if any(x[0] == "hit" for x in wit):
            return "control-missed"
        return "control-missed silent"

    verdicts = {c.id: verdict(c.id) for c in all_cases}

    # per-finding classification on every tree that is a snapshot (not post, not witness)
    per = {p: {"match": 0, "fp": 0, "aside": 0, "adjfp": 0, "adjreal": 0, "neg_fp": 0,
               "matched_cases": set(), "neg_findings": 0} for p in producers}
    for label, rows in findings.items():
        if label not in truth.snapshots:
            continue
        neg = truth.snapshots[label].get("role") == "negative"
        for r in rows:
            p = r["producer"]
            what, info = classify(r, label, truth, rulea, wsha)
            if what == "match":
                per[p]["match"] += 1
                per[p]["matched_cases"].update(info)
            elif what == "aside":
                per[p]["aside"] += 1
            elif what == "adjudicated":
                if info.startswith("real-bug"):
                    per[p]["adjreal"] += 1
                else:
                    per[p]["adjfp"] += 1
                    if neg:
                        per[p]["neg_fp"] += 1
            else:
                per[p]["fp"] += 1
                if neg:
                    per[p]["neg_fp"] += 1
            if neg:
                per[p]["neg_findings"] += 1

    return dict(findings=findings, status=status, rulea=rulea, kloc=kloc, tools=tools, wsha=wsha,
                producers=producers, cases=cases, all_cases=all_cases, cells=cells, paired=paired,
                verdicts=verdicts, per=per)


def score(rundir, write_controls=False, compare=None, aggregate=False):
    truth = Truth()
    A = analyse(rundir, truth)
    findings, status, rulea, kloc, tools = A["findings"], A["status"], A["rulea"], A["kloc"], A["tools"]
    producers, cases, all_cases = A["producers"], A["cases"], A["all_cases"]
    cells, paired, verdicts, per = A["cells"], A["paired"], A["verdicts"], A["per"]
    outdir = os.path.join(rundir, "tables")
    os.makedirs(outdir, exist_ok=True)

    neg_lines = sum(v for s, v in kloc.items() if truth.snapshots.get(s, {}).get("role") == "negative")

    # write cases.tsv
    with open(os.path.join(outdir, "cases.tsv") if not aggregate else os.devnull, "w") as f:
        f.write(CANARY + "\n")
        f.write("case\tcause\tcontract\tvalid\t" + "\t".join(producers) + "\tverdict\tpaired\n")
        for c in all_cases:
            vals = [" ".join(str(x) for x in cells[(c.id, p)]) for p in producers]
            pair = ",".join(p for p in producers if paired[(c.id, p)][0] == "hit") or "-"
            f.write("%s\t%s\t%s\t%s\t%s\t%s\t%s\n" % (c.id, c.one("cause"), c.one("contract"),
                                                   truth.valid.get(c.id, "-"), "\t".join(vals),
                                                   verdicts[c.id], pair))

    # per-producer metrics
    missed = [c for c in cases if verdicts[c.id].startswith("control-missed")]
    subsets = {
        "all": [c for c in cases],
        "all-no-choice": [c for c in cases if c.one("contract") != "choice"],
        "caught": [c for c in cases if verdicts[c.id] == "caught"],
        "control-missed": missed,
        "silent": [c for c in cases if verdicts[c.id].endswith("silent")],
        # the headline subset for a new producer: real bugs, not a contract choice,
        # missed by every control
        "gap-real": [c for c in missed if c.one("source") != "seeded" and c.one("contract") != "choice"],
        "gap-choice": [c for c in missed if c.one("source") != "seeded" and c.one("contract") == "choice"],
        "gap-seeded": [c for c in missed if c.one("source") == "seeded"],
    }
    lines = []
    with open(os.path.join(outdir, "producers.tsv"), "w") as f:
        f.write(CANARY + "\n")
        f.write("producer\tsubset\thits\tn\trecall\tlow\thigh\n")
        for p in producers:
            control = p in CONTROLS
            for name, cs in subsets.items():
                if not control:
                    cs = [c for c in cs if c.id not in truth.exposed]
                k = sum(1 for c in cs if cells[(c.id, p)][0] == "hit")
                n = len(cs)
                lo, hi = wilson(k, n)
                f.write("%s\t%s\t%d\t%d\t%.4f\t%.4f\t%.4f\n" % (p, name, k, n, k / n if n else float("nan"), lo, hi))

    # report
    out = []
    out.append(CANARY)
    out.append("score.py report for run %s" % os.path.basename(os.path.abspath(rundir)))
    out.append("tools: %s" % tools)
    out.append("")
    out.append("Cases: %d in the bench, %d valid (FAIL_TO_PASS on this machine) and scored." % (len(all_cases), len(cases)))
    nv = [c.id + " (" + truth.valid.get(c.id, "?") + ")" for c in all_cases if truth.valid.get(c.id) != "yes"]
    if nv:
        out.append("Not scored: " + (", ".join(nv) if not aggregate else "%d cases" % len(nv)))
    for name in ("caught", "control-missed", "silent"):
        out.append("  %-15s %d" % (name, len(subsets[name])))
    out.append("")
    out.append("Recall on the scored cases (Wilson 95%), and the paired false-positive rate on post trees")
    out.append("%-13s %-27s %-27s %-27s" % ("producer", "all", "all without choice", "paired FP rate"))
    for p in producers:
        cs = cases if p in CONTROLS else [c for c in cases if c.id not in truth.exposed]
        cs2 = [c for c in subsets["all-no-choice"] if p in CONTROLS or c.id not in truth.exposed]
        k = sum(1 for c in cs if cells[(c.id, p)][0] == "hit")
        n = sum(1 for c in cs if cells[(c.id, p)][0] not in ("n/a", "not-reached"))
        k2 = sum(1 for c in cs2 if cells[(c.id, p)][0] == "hit")
        n2 = sum(1 for c in cs2 if cells[(c.id, p)][0] not in ("n/a", "not-reached"))
        pk = sum(1 for c in cs if paired[(c.id, p)][0] == "hit")
        pn = sum(1 for c in cs if paired[(c.id, p)][0] not in ("n/a", "not-run"))
        out.append("%-13s %-27s %-27s %-27s" % (p, fmt_rate(k, n), fmt_rate(k2, n2),
                                                fmt_rate(pk, pn) if pn else "n/a"))
    out.append("(n excludes n/a and not-reached cells: tsan columns count only cases with threads yes; producers that")
    out.append(" are not controls are scored without the exposed cases)")
    out.append("")
    if "fuzz-tests" in producers:
        cnt = {}
        for c in cases:
            v = cells[(c.id, "fuzz-tests")][0]
            cnt[v] = cnt.get(v, 0) + 1
        out.append("libFuzzer (fuzz-tests) over the %d scored cases: %s" % (len(cases), ", ".join(
            "%d %s" % (cnt[k], k.replace("-", " ") if k != "n/a" else "n/a (no targets on the snapshot)") for k in sorted(cnt))))
        out.append("  hit = a fitting sanitizer report in the window that the fixed tree lacks; miss = the window ran, no report;")
        out.append("  not reached = no target executed the window (not a miss); n/a = the snapshot has no targets.")
    out.append("A control hit that stays on the post tree is not a catch (cases.tsv: \"stays <line>\").")
    stays = sorted(c.id for c in cases if verdicts[c.id].startswith("control-missed")
                   and any(cells[(c.id, p)][0] == "stays" for p in STATIC + TESTS if (c.id, p) in cells))
    out.append("Control-missed cases with such a staying hit: " + (", ".join(stays) if not aggregate else "%d cases" % len(stays)) if stays else "Control-missed cases with such a staying hit: none")
    others = [p for p in producers if p not in CONTROLS]
    if others:
        out.append("")
        out.append("Gap recall of producers that are not controls (exposed cases left out)")
        out.append("%-13s %-27s %-27s %-27s %s" % ("producer", "gap-real (headline)", "gap-choice", "gap-seeded", "gap-real by CSV row"))
        for p in others:
            vals = []
            for name in ("gap-real", "gap-choice", "gap-seeded"):
                cs = [c for c in subsets[name] if c.id not in truth.exposed]
                vals.append(fmt_rate(sum(1 for c in cs if cells[(c.id, p)][0] == "hit"), len(cs)))
            rows = {}
            for c in subsets["gap-real"]:
                if c.id in truth.exposed:
                    continue
                rows.setdefault(c.one("csv_row"), []).append(cells[(c.id, p)][0] == "hit")
            vals.append("%d/%d rows" % (sum(1 for v in rows.values() if any(v)), len(rows)))
            out.append("%-13s %-27s %-27s %-27s %s" % tuple([p] + vals))
    out.append("")
    out.append("Findings on snapshot trees (post trees and witness runs excluded)")
    out.append("%-13s %8s %8s %8s %8s %-27s %8s %s" % ("producer", "findings", "match", "fp", "aside", "precision", "neg fp", "FP/KLOC on negatives [exact Poisson 95%]"))
    for p in producers:
        if p in WITNESS:
            continue
        d = per[p]
        tot = d["match"] + d["fp"] + d["adjfp"] + d["adjreal"]
        tp = d["match"] + d["adjreal"]
        if neg_lines:
            lo, hi = poisson_exact(d["neg_fp"])
            kl = neg_lines / 1000.0
            fpk = "%.2f [%.2f, %.2f]" % (d["neg_fp"] / kl, lo / kl, hi / kl)
        else:
            fpk = "n/a (no negative snapshot run)"
        dup = (d["match"] / len(d["matched_cases"])) if d["matched_cases"] else float("nan")
        out.append("%-13s %8d %8d %8d %8d %-27s %8d %s" % (p, tot + d["aside"], tp, d["fp"] + d["adjfp"],
                                                       d["aside"], fmt_rate(tp, tot), d["neg_fp"], fpk))
        if d["matched_cases"]:
            out.append("%-13s   duplicates: %.2f matched findings per matched case (%d cases)" % ("", dup, len(d["matched_cases"])))
    out.append("Negative snapshots: %s; %d non-blank lines of library code." % (
        ", ".join(s for s, v in truth.snapshots.items() if v.get("role") == "negative"), neg_lines))
    out.append("")
    out.append("Recall by cause (counts: hits by any static or *-tests control / cases; then *-witness)")
    causes = {}
    for c in cases:
        causes.setdefault(c.one("cause"), []).append(c)
    for cause in sorted(causes):
        cs = causes[cause]
        k = sum(1 for c in cs if verdicts[c.id] == "caught")
        kw = sum(1 for c in cs if not verdicts[c.id].endswith("silent"))
        out.append("  %-28s %2d/%-2d caught, %2d/%-2d caught or witness-caught" % (cause, k, len(cs), kw, len(cs)))
    if truth.exposed:
        out.append("")
        out.append("Exposure (left out of non-control recall): " + (", ".join(sorted(truth.exposed)) if not aggregate else "%d cases" % len(truth.exposed)))
    if compare:
        a, b = compare
        bb = sum(1 for c in cases if cells[(c.id, a)][0] == "hit" and cells[(c.id, b)][0] != "hit")
        cc = sum(1 for c in cases if cells[(c.id, a)][0] != "hit" and cells[(c.id, b)][0] == "hit")
        out.append("")
        out.append("McNemar exact, %s vs %s: %d cases only %s, %d only %s, p = %.4g" % (a, b, bb, a, cc, b, mcnemar_exact(bb, cc)))
    text = "\n".join(out) + "\n"
    with open(os.path.join(outdir, "report.txt"), "w") as f:
        f.write(text)
    sys.stdout.write(text)

    if write_controls:
        run = os.path.basename(os.path.abspath(rundir))
        for c in all_cases:
            with open(os.path.join(c.dir, "controls.tsv"), "w") as f:
                f.write(CANARY + "\n")
                f.write("# Generated by scripts/score.py --write-controls from results/%s. Measured, not typed.\n" % run)
                f.write("# control: value on the pre tree; paired: the same control on the post tree.\n")
                f.write("tools\t%s\n" % tools)
                f.write("run\t%s\n" % run)
                f.write("inputs_sha256\t%s\n" % c.inputs_hash())
                for p in CONTROLS:
                    if (c.id, p) in cells:
                        f.write("control\t%s\t%s\n" % (p, " ".join(str(x) for x in cells[(c.id, p)])))
                for p in CONTROLS:
                    if (c.id, p) in paired and paired[(c.id, p)][0] != "n/a":
                        f.write("paired\t%s\t%s\n" % (p, " ".join(str(x) for x in paired[(c.id, p)])))
                f.write("verdict\t%s\n" % verdicts[c.id])


def multi_run(rundirs, controls_dir, out_dir, aggregate=False):
    """R runs of the same producer(s) against one controls run (stage 0, deliverable 4).

    controls_dir  a run with the controls: it fixes the gap-real set (control-missed, real,
                  not a contract choice, not exposed), the headline denominator.
    rundirs       R run directories (findings/, optional rulea.tsv and witnesses.tsv), run i
                  made with seed i. Their producers are the ones that are not controls.
    Per producer: recall on gap-real per run (mean, min, max), pass^R (cases matched in every
    run), pass@R (matched in at least one), the cases that flip, and per run the unmatched
    findings on bug trees and clean trees, the findings on fixed trees and the cases whose
    hit is also on the fixed tree (paired false positives). Cases made from the checker's own
    findings are not in cases/: they are credited in precision only (adjudications.tsv,
    verdict real-bug) and never in recall. Writes OUT/multi.tsv and OUT/multi_report.txt.
    aggregate (heldout.sh): case ids are replaced by counts, as in `score.py RUN --aggregate`."""
    truth = Truth()
    C = analyse(controls_dir, truth)
    gap = [c for c in C["cases"] if C["verdicts"][c.id].startswith("control-missed")
           and c.one("source") != "seeded" and c.one("contract") != "choice" and c.id not in truth.exposed]
    runs = [analyse(r, truth) for r in rundirs]
    R = len(runs)
    producers = sorted({p for A in runs for p in A["producers"] if p not in CONTROLS})
    os.makedirs(out_dir, exist_ok=True)
    rows, text = [], []
    text.append(CANARY)
    text.append("score.py multi-run report: %d runs (%s)" % (R, ", ".join(os.path.basename(os.path.abspath(r)) for r in rundirs)))
    text.append("controls: %s; gap-real: %d cases%s" % (os.path.basename(os.path.abspath(controls_dir)), len(gap),
                                                      "" if aggregate else " (" + " ".join(c.id for c in gap) + ")"))
    for p in producers:
        hits, unm_bug, unm_clean, fixed_rows, paired_fp = [], [], [], [], []
        for A in runs:
            hits.append({c.id for c in gap if A["cells"].get((c.id, p), ("miss",))[0] == "hit"})
            ub = uc = fr = 0
            for label, frows in A["findings"].items():
                if label in truth.snapshots:
                    neg = truth.snapshots[label].get("role") == "negative"
                    for r in frows:
                        if r["producer"] != p:
                            continue
                        what, _ = classify(r, label, truth, A["rulea"], A["wsha"])
                        if what in ("fp",) or (what == "adjudicated" and not _.startswith("real-bug")):
                            if neg:
                                uc += 1
                            else:
                                ub += 1
                elif "+" in label and not label.startswith("witness+"):
                    fr += sum(1 for r in frows if r["producer"] == p)
            unm_bug.append(ub)
            unm_clean.append(uc)
            fixed_rows.append(fr)
            paired_fp.append(sum(1 for c in A["cases"] if A["paired"].get((c.id, p), ("n/a",))[0] == "hit"))
        n = len(gap)
        recalls = [len(h) for h in hits]
        all_ = set.intersection(*hits) if hits else set()
        any_ = set.union(*hits) if hits else set()
        flips = sorted(any_ - all_)
        mean = sum(recalls) / R if R else 0.0
        rows.append((p, R, n, "%.3f" % mean, min(recalls), max(recalls), len(all_), len(any_),
                     (str(len(flips)) if aggregate else ",".join(flips) or "-"), "|".join(str(x) for x in recalls),
                     "|".join(str(x) for x in unm_bug), "|".join(str(x) for x in unm_clean),
                     "|".join(str(x) for x in fixed_rows), "|".join(str(x) for x in paired_fp)))
        text.append("")
        text.append("producer %s" % p)
        text.append("  recall per run on gap-real: %s of %d; mean %.2f, min %d, max %d" % (
            ", ".join(str(x) for x in recalls), n, mean, min(recalls), max(recalls)))
        text.append("  pass^%d (matched in every run): %d   pass@%d (matched in at least one): %d" % (R, len(all_), R, len(any_)))
        text.append("  cases that flip: %s" % (str(len(flips)) if aggregate else ", ".join(flips) or "none"))
        text.append("  unmatched findings per run on bug trees: %s; on clean trees: %s" % (
            ", ".join(str(x) for x in unm_bug), ", ".join(str(x) for x in unm_clean)))
        text.append("  findings per run on fixed trees: %s; cases whose hit is also on the fixed tree: %s" % (
            ", ".join(str(x) for x in fixed_rows), ", ".join(str(x) for x in paired_fp)))
    with open(os.path.join(out_dir, "multi.tsv"), "w") as f:
        f.write(CANARY + "\n")
        f.write("producer\truns\tn_gap\trecall_mean\trecall_min\trecall_max\tpass_all\tpass_any\tflips\t"
                "recall_per_run\tunmatched_bug_per_run\tunmatched_clean_per_run\tfixed_findings_per_run\tpaired_fp_per_run\n")
        for r in rows:
            f.write("\t".join(str(x) for x in r) + "\n")
    t = "\n".join(text) + "\n"
    with open(os.path.join(out_dir, "multi_report.txt"), "w") as f:
        f.write(t)
    sys.stdout.write(t)
    return rows


def check_controls(tools_file):
    """Refuse controls.tsv files measured with other tools or on other case inputs."""
    with open(tools_file) as f:
        tools = f.read().strip()
    bad = []
    for c in load_cases().values():
        p = os.path.join(c.dir, "controls.tsv")
        if not os.path.exists(p):
            bad.append("%s: no controls.tsv" % c.id)
            continue
        d = dict(kv(p))
        if d.get("tools") != tools:
            bad.append("%s: measured with other tools" % c.id)
        if d.get("inputs_sha256") != c.inputs_hash():
            bad.append("%s: case files changed since measured" % c.id)
    return bad


def main():
    args = sys.argv[1:]
    if args and args[0] == "--check-controls":
        bad = check_controls(args[1])
        for b in bad:
            print(b)
        sys.exit(1 if bad else 0)
    if args and args[0] == "--multi":
        # score.py --multi RUN1 RUN2 ... --controls CONTROLS_RUN --out DIR
        if "--controls" not in args or "--out" not in args:
            sys.exit("score.py --multi RUN... --controls CONTROLS_RUN --out DIR")
        runs, ctl, out, i = [], None, None, 1
        while i < len(args):
            if args[i] == "--controls":
                ctl, i = args[i + 1], i + 2
            elif args[i] == "--out":
                out, i = args[i + 1], i + 2
            elif args[i] == "--aggregate":
                i += 1
            else:
                runs.append(args[i])
                i += 1
        multi_run(runs, ctl, out, "--aggregate" in args)
        return
    if not args:
        sys.exit(__doc__)
    rundir = args[0]
    write = "--write-controls" in args
    compare = None
    if "--compare" in args:
        i = args.index("--compare")
        compare = (args[i + 1], args[i + 2])
    score(rundir, write and "--aggregate" not in args, compare, "--aggregate" in args)


if __name__ == "__main__":
    main()
