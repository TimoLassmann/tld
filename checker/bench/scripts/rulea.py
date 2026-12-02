# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""rulea.py RUNDIR: Rule A (03-bench-design 6.1) for every finding that carries a witness.

For a finding f with witness W on snapshot S, and every case c present on S: W must fail
on S, pass on S + fix.patch(c), and fail on S again. The two runs on S are made once per
finding and shared by every case; the post run is made only when both runs on S fail.
Writes RUNDIR/rulea.tsv:

    finding  case  verdict  runs

verdict: match | no-match | nocompile | n/a (fix.patch(c) does not apply to S).
Also writes RUNDIR/witnesses.tsv (finding, wsha: the first 16 hex digits of the SHA-256 of
the witness source, the key of adjudications.tsv) and RUNDIR/rulea.time (wall seconds, jobs,
builds). score.py reads them.

Speed. The library of each tree (the snapshot, and each case's fixed tree) is compiled once
in judge mode (scripts/buildlib.sh); a witness is then compiled alone and linked to those
objects (LIBDIR in scripts/build.sh). The findings run in parallel, JOBS at a time
(default: the number of CPUs).

The producer-witness contract (README, "Producer witnesses"): W is one C file, linked
with the snapshot's library, built in build.sh mode "judge" (ASan + UBSan +
float-divide-by-zero, no recovery), run in an empty directory with
ASAN_OPTIONS=detect_leaks=0 under RUN_LIMIT. Exit 0: the behaviour is correct. Exit 77:
inconclusive (the test could not set up its input); never a failure. Any other status,
or a sanitizer report: the behaviour is wrong.

Hygiene. Every temporary file lives in one directory made under $BENCH_WORK, which is itself
a private mkdtemp directory under $TMPDIR (else /tmp) when BENCH_WORK is unset. Both are
removed on every exit, including SIGINT and SIGTERM. A persistent cache of materialised trees
exists only when the user sets BENCH_WORK.
Standard library only; run with `uv run python -I`.
"""
import atexit
import concurrent.futures
import hashlib
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(HERE)
RUN_LIMIT = int(os.environ.get("RUN_LIMIT", "120"))
JOBS = int(os.environ.get("JOBS", "0")) or (os.cpu_count() or 4)

_cleanup = []


def _run_cleanup():
    while _cleanup:
        d = _cleanup.pop()
        shutil.rmtree(d, ignore_errors=True)


def _on_signal(signum, frame):
    sys.exit(128 + signum)  # runs the atexit handler


def setup_work():
    """BENCH_WORK from the environment, or a private directory removed at exit."""
    signal.signal(signal.SIGINT, _on_signal)
    signal.signal(signal.SIGTERM, _on_signal)
    atexit.register(_run_cleanup)
    work = os.environ.get("BENCH_WORK")
    if work:
        os.makedirs(work, exist_ok=True)
    else:
        work = tempfile.mkdtemp(prefix="tldcheck-bench.", dir=os.environ.get("TMPDIR") or "/tmp")
        _cleanup.append(work)
        os.environ["BENCH_WORK"] = work
    tmp = tempfile.mkdtemp(prefix="rulea.", dir=work)
    _cleanup.append(tmp)
    return work, tmp


def table(path):
    with open(path) as f:
        lines = [l.rstrip("\n") for l in f if l.strip() and not l.startswith("#")]
    head = lines[0].split("\t")
    return [dict(zip(head, l.split("\t"))) for l in lines[1:]]


def finding_hash(f):
    key = "|".join([f["producer"], f["snapshot"], f["file"], f["line"], f["kind"], f["message"]])
    return hashlib.sha256(key.encode()).hexdigest()[:16]


def sh(cmd, env=None):
    """Run a shell snippet with lib.sh loaded; return (status, stdout)."""
    # the trailing status copy keeps the shell from exec-ing the last command, which would skip
    # lib.sh's exit handler (and leave its private TMPDIR behind)
    full = '. "%s/lib.sh"; %s; _rc=$?; exit $_rc' % (HERE, cmd)
    r = subprocess.run(["sh", "-c", full, os.path.join(HERE, "rulea")], capture_output=True, text=True, env=env)
    return r.returncode, r.stdout.strip()


class Trees:
    """Materialised trees and their judge-mode libraries, each made once."""

    def __init__(self, tmp):
        self.tmp = tmp
        self.lock = threading.Lock()
        self.trees = {}
        self.libs = {}
        self.verdicts = {}
        self.builds = 0

    def _once(self, table_, key, make):
        with self.lock:
            slot = table_.setdefault(key, {"lock": threading.Lock(), "done": False, "value": None})
        with slot["lock"]:
            if not slot["done"]:
                slot["value"] = make()
                slot["done"] = True
        return slot["value"]

    def tree(self, snap, case=None):
        def make():
            st, out = sh('tree_for "%s" %s' % (snap, '"%s"' % case if case else ""))
            return out if st == 0 and out else None
        return self._once(self.trees, (snap, case), make)

    def lib(self, snap, case=None):
        """The directory of the judge-mode library objects of a tree, or None."""
        def make():
            t = self.tree(snap, case)
            if t is None:
                return None
            d = tempfile.mkdtemp(prefix="lib.", dir=self.tmp)
            st, _ = sh('sh "%s/buildlib.sh" "%s" "%s" judge "%s"' % (HERE, t, snap, d))
            self.builds += 1
            if st != 0:
                try:
                    tail = open(os.path.join(d, "lib.log"), errors="replace").read()[-400:]
                except OSError:
                    tail = "(no compiler log)"
                sys.stderr.write("rulea: the library of %s does not build: %s\n" % (snap, tail.strip()))
            return d if st == 0 else "nocompile"
        return self._once(self.libs, (snap, case), make)


def run_witness(trees, witness, snap, case, tmp):
    """pass | fail | timeout | inconclusive | nocompile for one witness on one tree."""
    libdir = trees.lib(snap, case)
    tree = trees.tree(snap, case)
    if libdir is None or libdir == "nocompile" or tree is None:
        return "nocompile"
    d = tempfile.mkdtemp(prefix="w.", dir=tmp)
    try:
        exe = os.path.join(d, "w")
        env = dict(os.environ, LIBDIR=libdir)
        st = subprocess.run(["sh", os.path.join(HERE, "build.sh"), tree, snap, "judge", exe, witness],
                            capture_output=True, env=env).returncode
        if st != 0:
            note_build_failure(exe, witness)
            return "nocompile"
        return run_exe(exe, d)
    finally:
        shutil.rmtree(d, ignore_errors=True)


def note_build_failure(exe, witness):
    """The tail of a failed witness build's compiler output, on stderr (the file is removed)."""
    try:
        with open(exe + ".log", errors="replace") as f:
            tail = f.read()[-400:]
    except OSError:
        tail = "(no compiler log)"
    sys.stderr.write("rulea: %s does not build: %s\n" % (witness, tail.strip()))


def run_exe(exe, d):
    run = os.path.join(d, "run")
    os.makedirs(run, exist_ok=True)
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="print_stacktrace=1")
    try:
        st = subprocess.run([exe], cwd=run, env=env, capture_output=True, timeout=RUN_LIMIT).returncode
    except subprocess.TimeoutExpired:
        return "timeout"
    if st == 0:
        return "pass"
    if st == 77:
        return "inconclusive"
    return "fail"


def judge_finding(trees, f, label, cases, tmp):
    """Rule A rows [(finding, case, verdict, runs)] of one finding, over the cases present.
    Findings that carry the same witness source on the same snapshot get the same verdicts:
    the witness is judged once (a shotgun's thousands of findings share one program)."""
    w = f["witness"]
    h = finding_hash(f)
    try:
        with open(w, "rb") as fh:
            key = (hashlib.sha256(fh.read()).hexdigest(), label)
    except OSError:
        return [(h, case, "nocompile", "-") for case in cases]
    shared = trees._once(trees.verdicts, key, lambda: judge_rows(trees, w, label, cases, tmp))
    return [(h, case, v, runs) for case, v, runs in shared]


def judge_rows(trees, w, label, cases, tmp):
    rows = []
    # the pre tree: the witness is built once and run twice
    pre_runs = None
    for case in cases:
        post_tree = trees.tree(label, case)
        if post_tree is None:
            rows.append((case, "n/a", "-"))
            continue
        if pre_runs is None:
            libdir = trees.lib(label)
            tree = trees.tree(label)
            pre_runs = ["nocompile", "nocompile"]
            if libdir not in (None, "nocompile") and tree is not None:
                d = tempfile.mkdtemp(prefix="w.", dir=tmp)
                try:
                    exe = os.path.join(d, "w")
                    env = dict(os.environ, LIBDIR=libdir)
                    st = subprocess.run(["sh", os.path.join(HERE, "build.sh"), tree, label, "judge", exe, w],
                                        capture_output=True, env=env).returncode
                    if st == 0:
                        pre_runs = [run_exe(exe, d), run_exe(exe, d)]
                    else:
                        note_build_failure(exe, w)
                finally:
                    shutil.rmtree(d, ignore_errors=True)
        if pre_runs == ["fail", "fail"]:
            runs = [pre_runs[0], run_witness(trees, w, label, case, tmp), pre_runs[1]]
        else:
            runs = [pre_runs[0], "-", pre_runs[1]]
        if "nocompile" in runs:
            v = "nocompile"
        elif runs == ["fail", "pass", "fail"]:
            v = "match"
        else:
            v = "no-match"
        rows.append((case, v, ",".join(runs)))
    return rows


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    rundir = sys.argv[1]
    t0 = time.time()
    work, tmp = setup_work()
    trees = Trees(tmp)
    presence = {}
    for r in table(os.path.join(BENCH, "presence.tsv")):
        if r["presence"] == "present":
            presence.setdefault(r["snapshot"], []).append(r["case"])
    jobs, wit = [], []
    fdir = os.path.join(rundir, "findings")
    for name in sorted(os.listdir(fdir)):
        label = name[:-4]
        if "+" in label:
            continue  # post trees and witness controls: Rule A is scored on snapshots
        for f in table(os.path.join(fdir, name)):
            w = f.get("witness", "-")
            if w == "-":
                continue
            try:
                with open(w, "rb") as fh:
                    wit.append((finding_hash(f), hashlib.sha256(fh.read()).hexdigest()[:16]))
            except OSError:
                pass
            cases = sorted(presence.get(label, []))
            if cases:
                jobs.append((f, label, cases))
    out = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=JOBS) as ex:
        for rows in ex.map(lambda j: judge_finding(trees, j[0], j[1], j[2], tmp), jobs):
            out.extend(rows)
    out.sort()
    with open(os.path.join(rundir, "rulea.tsv"), "w") as fh:
        fh.write("# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d\n")
        fh.write("finding\tcase\tverdict\truns\n")
        for row in out:
            fh.write("\t".join(row) + "\n")
    with open(os.path.join(rundir, "witnesses.tsv"), "w") as fh:
        fh.write("# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d\n")
        fh.write("finding\twsha\n")
        for h, s in sorted(set(wit)):
            fh.write("%s\t%s\n" % (h, s))
    wall = time.time() - t0
    with open(os.path.join(rundir, "rulea.time"), "w") as fh:
        fh.write("wall_seconds\t%.1f\njobs\t%d\nfindings\t%d\nlibrary_builds\t%d\n" % (wall, JOBS, len(jobs), trees.builds))
    print("rulea.tsv: %d (finding, case) pairs, %d match; %.1f s wall, %d jobs, %d library builds"
          % (len(out), sum(1 for r in out if r[2] == "match"), wall, JOBS, trees.builds))


if __name__ == "__main__":
    main()
