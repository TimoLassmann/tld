# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""test_harness.py TLDCHECK: the stage 6 scripts run end to end, and leave nothing behind (rule C).

TLDCHECK is the tldcheck program. No real model is used: where a producer needs one, a mock server
(checker/tests/mock_model.py) answers. Every scenario runs with TMPDIR set to a fresh empty
directory and BENCH_WORK unset, so a script makes its own private work directory; afterwards TMPDIR
must be empty again. The scratch files (bench copy, mini held-out archive, results, history, the
checker's output directory) are in one directory under the caller's $TMPDIR (else /tmp), removed on
every exit. Scenarios:

  project_tree.sh      success, an existing DEST (error), SIGTERM
  index_windows.sh     success, no TLDCHECK (error)
  judge_truth.sh       SIGTERM mid-run
  judge_clean.sh       SIGINT to the process group mid-run, no TLDCHECK (error)
  run_checker.sh       the null producer (success: results and one history line), SIGTERM mid-run, the
                       tldcheck producer under the mock with a user-named CHECKER_OUT (success, then
                       only result files in it) and SIGTERM mid-run
  gate.sh              no baseline (error)
  heldout.sh           on a mini held-out archive made of dev files: the name check refuses and prints
                       the name; HELDOUT_ALLOW_NAMES lets it through; null with R=2; oracle; the
                       tldcheck producer under the mock with R=2 (the model cache is inside the
                       temporary directory); a failing producer (exit 3, no ledger line); SIGTERM
Also: the bench directory is unchanged apart from results/ (no file written), checked by mtime.
HARNESS_ONLY=heldout,gate runs only the scenarios whose name contains one of the words.
Exit 0 when every scenario is clean. Standard library only; run with `uv run python -I`.
"""
import atexit
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.dirname(HERE)
REPO = os.path.dirname(os.path.dirname(BENCH))
MOCK = os.path.join(REPO, "checker", "tests", "mock_model.py")
if len(sys.argv) < 2:
    sys.exit(__doc__)
TC = os.path.abspath(sys.argv[1])
ROOT = tempfile.mkdtemp(prefix="tldcheck-harness.", dir=os.environ.get("TMPDIR") or "/tmp")
MOCKP = []


def _clean():
    for p in MOCKP:
        p.terminate()
    shutil.rmtree(ROOT, ignore_errors=True)


atexit.register(_clean)
signal.signal(signal.SIGTERM, lambda s, f: sys.exit(143))
signal.signal(signal.SIGINT, lambda s, f: sys.exit(130))
results = []
counter = [0]
ONLY = [o for o in os.environ.get("HARNESS_ONLY", "").split(",") if o]  # run only the scenarios whose name has one of these


def mk(name):
    counter[0] += 1
    d = os.path.join(ROOT, "%02d_%s" % (counter[0], "".join(c if c.isalnum() else "_" for c in name)))
    os.makedirs(d)
    return d


def env_for(tmp, extra=None):
    e = {k: v for k, v in os.environ.items() if k not in ("BENCH_WORK", "TLDCHECK_BENCH", "TLDCHECK", "TLD_AI_HOST",
                                                          "TLD_AI_LLM", "TLD_AI_DECIDER", "CHECKER_OUT", "HISTORY",
                                                          "RESULTS_DIR", "CONTROLS", "BASELINE", "HELDOUT_ALLOW_NAMES")}
    e["TMPDIR"] = tmp
    e.update(extra or {})
    return e


def run(name, argv, extra=None, signum=None, group=False, delay=2.0, want=None, check=None, cwd=None):
    """Run argv with an empty TMPDIR. want: the expected exit status (None: any). check: a function that
    gets (status, output) and returns an error string or ''. The scenario is clean when TMPDIR is empty
    afterwards, the status is as wanted and check passes."""
    if ONLY and not any(o in name for o in ONLY):
        return None, ""
    tmp = mk(name + "-tmp")
    out = os.path.join(ROOT, os.path.basename(tmp) + ".out")
    with open(out, "w") as of:
        p = subprocess.Popen(argv, env=env_for(tmp, extra), stdout=of, stderr=subprocess.STDOUT, cwd=cwd,
                             start_new_session=True)
    sent = signum is None
    if signum is not None:
        time.sleep(delay)
        if p.poll() is None:
            sent = True
            os.killpg(p.pid, signum) if group else os.kill(p.pid, signum)
    try:
        st = p.wait(timeout=1500)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        st = "timeout"
    left = sorted(os.listdir(tmp))
    text = open(out, errors="replace").read()
    problems = []
    if left:
        problems.append("TMPDIR not empty: " + ", ".join(left))
    if not sent:
        problems.append("the script ended before the signal: scenario void")
    if want is not None and signum is None and st != want:
        problems.append("exit %s, wanted %s" % (st, want))
    if check:
        e = check(st, text)
        if e:
            problems.append(e)
    results.append(not problems)
    print("%-52s exit %-4s %s" % (name, st, "clean" if not problems else "FAIL: " + "; ".join(problems)))
    if problems:
        print(text[-1500:])
    return st, text


def sh(script, *args):
    return ["sh", os.path.join(HERE, script)] + list(args)


def start_mock(answers):
    import json
    import socket
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    af = os.path.join(ROOT, "answers.json")
    with open(af, "w") as f:
        json.dump(answers, f)
    log = os.path.join(ROOT, "mock.log")
    p = subprocess.Popen(["python3", "-B", MOCK, str(port), af, log], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    MOCKP.append(p)
    for _ in range(100):
        try:
            import urllib.request
            urllib.request.urlopen("http://127.0.0.1:%d/api/version" % port, timeout=1).read()
            break
        except Exception:
            time.sleep(0.1)
    return "http://127.0.0.1:%d" % port, log


ANSWERS = {
    "claims": {"textbuf_append_n|boundary": {
        "applies": True, "claim": "textbuf_append_n fails and leaves the buffer unchanged when the result would pass INT_MAX bytes.",
        "source": "declaration", "quote": "TEXTBUF_FAIL when the buffer cannot hold the result",
        "inputs": "len = INT_MAX - 4, n = 8", "expected": "TEXTBUF_FAIL"}},
    "tests": {"textbuf_append_n|boundary": (
        '#include "textbuf.h"\n#include <limits.h>\n#include <stdio.h>\n\nint main(void)\n{\n'
        '        struct textbuf *b = NULL;\n        if(textbuf_alloc(&b) != TEXTBUF_OK){\n                return 77;\n        }\n'
        '        b->len = INT_MAX - 4;\n        int r = textbuf_append_n(b, "abcdefgh", 8);\n'
        '        if(r != TEXTBUF_FAIL){\n                fprintf(stderr, "append past INT_MAX returned %d\\n", r);\n'
        '                return 1;\n        }\n        b->len = 0;\n        textbuf_free(b);\n        return 0;\n}\n')},
    "retry": {}, "testonly": {}, "recommend": {}, "yesno": {"default": {"supported": 0.5, "checks": 0.5}},
}


def mini_heldout(root):
    """A scratch copy of the dev bench (the scripts under test) and a throw-away held-out archive made of
    dev files: the seeded module seed-textbuf, its near-miss twin and case s001, with a new canary."""
    D = os.path.join(root, "devbench")
    shutil.copytree(BENCH, D, ignore=shutil.ignore_patterns("results", ".ruff_cache", "__pycache__"))
    os.makedirs(os.path.join(D, "results"))
    # lib.sh asks git for the repository (REPO) and run_controls.sh for its HEAD: the scratch copy is its own
    subprocess.run(["git", "init", "-q", D], check=True)
    subprocess.run(["git", "-C", D, "-c", "commit.gpgsign=false", "-c", "user.name=harness", "-c", "user.email=harness@example.invalid", "commit", "-q",
                    "--allow-empty", "-m", "scratch"], check=True)
    H = os.path.join(root, "hb", "bench")
    os.makedirs(os.path.join(H, "cases"))
    os.makedirs(os.path.join(H, "snapshots"))
    for f in ("kinds.tsv", "classmap.tsv", "exposure.tsv", "adjudications.tsv"):
        shutil.copy(os.path.join(BENCH, f), H)
    with open(os.path.join(H, "CANARY"), "w") as f:
        f.write("TLDCHECK-BENCH-HELDOUT-CANARY 11111111-2222-3333-4444-555555555555\n")
    shutil.copytree(os.path.join(BENCH, "cases", "s001"), os.path.join(H, "cases", "s001"))
    for s in ("seed-textbuf", "seed-nearmiss"):
        shutil.copytree(os.path.join(BENCH, "snapshots", s), os.path.join(H, "snapshots", s))
    for f, keep in (("presence.tsv", lambda c: c[0] == "case" or (c[0] == "s001" and c[1] in ("seed-textbuf", "seed-nearmiss"))),
                    ("validation.tsv", lambda c: c[0] == "case" or c[0] == "s001")):
        with open(os.path.join(BENCH, f)) as fi, open(os.path.join(H, f), "w") as fo:
            for line in fi:
                if line.startswith("#") or keep(line.split("\t")):
                    fo.write(line)
    pw = os.path.join(root, "pass")
    with open(pw, "w") as f:
        f.write("harness-test\n")
    tar = os.path.join(root, "hb.tar")
    subprocess.run(["tar", "-cf", tar, "-C", os.path.join(root, "hb"), "bench"], check=True)
    arch = os.path.join(root, "heldout.enc")
    subprocess.run(["openssl", "enc", "-aes-256-cbc", "-pbkdf2", "-pass", "file:" + pw, "-in", tar, "-out", arch], check=True)
    sha = subprocess.run(["shasum", "-a", "256", arch], capture_output=True, text=True, check=True).stdout.split()[0]
    with open(os.path.join(D, "heldout.sha256"), "w") as f:
        f.write("# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d\n%s\n" % sha)
    return D, arch, pw, sha


def ledger(D):
    with open(os.path.join(D, "ledger.tsv")) as f:
        return [l for l in f if l.strip() and not l.startswith("#") and not l.startswith("date\t")]


def main():
    stamp = os.path.join(ROOT, "stamp")
    open(stamp, "w").close()
    time.sleep(1.1)
    # ---- project_tree.sh
    # trees that stay for the scenarios
    keep = mk("tree")
    for snap in ("seed-textbuf", "tld-8a82377"):
        subprocess.run(["sh", os.path.join(HERE, "materialise.sh"), snap, os.path.join(keep, snap)], check=True,
                       env=env_for(mk("m-tmp")), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    dest = os.path.join(mk("dest"), "p")
    run("project_tree.sh success", sh("project_tree.sh", "seed-textbuf", os.path.join(keep, "seed-textbuf"), dest), want=0,
        check=lambda st, t: "" if os.path.exists(os.path.join(dest, "tldcheck.tsv")) else "no tldcheck.tsv")
    run("project_tree.sh DEST exists (error)", sh("project_tree.sh", "seed-textbuf", os.path.join(keep, "seed-textbuf"), dest), want=2,
        check=lambda st, t: "" if os.path.exists(os.path.join(dest, "tldcheck.tsv")) else "an existing DEST was removed")
    tld = mk("tld8")
    run("project_tree.sh SIGTERM", sh("project_tree.sh", "tld-8a82377", os.path.join(keep, "tld-8a82377"), os.path.join(tld, "p")),
        signum=signal.SIGTERM, delay=0.4,
        check=lambda st, t: "" if not os.path.exists(os.path.join(tld, "p")) else "a partial DEST was left")
    # ---- the model-free scripts over the bench (they need TLDCHECK)
    e = {"TLDCHECK": TC}
    run("index_windows.sh success", sh("index_windows.sh"), e, want=0,
        check=lambda st, t: "" if "index_windows: " in t and "lines-differ" not in t else "no summary or lines differ")
    run("index_windows.sh without TLDCHECK (error)", sh("index_windows.sh"), want=2)
    run("judge_truth.sh SIGTERM", sh("judge_truth.sh"), e, signum=signal.SIGTERM, delay=12)
    run("judge_clean.sh SIGINT (process group)", sh("judge_clean.sh"), e, signum=signal.SIGINT, group=True, delay=12)
    run("judge_clean.sh without TLDCHECK (error)", sh("judge_clean.sh"), want=2)
    # ---- run_checker.sh
    res, hist = mk("results"), os.path.join(ROOT, "history.tsv")
    base = {"RESULTS_DIR": res, "HISTORY": hist}
    null = os.path.join(BENCH, "producers", "null.sh")
    run("run_checker.sh null R=1", sh("run_checker.sh", null, "h-null", "1"), base, want=0,
        check=lambda st, t: "" if os.path.exists(os.path.join(res, "h-null", "meta.tsv")) and len(ledger_lines(hist)) == 1
        else "no results or history line")
    run("run_checker.sh RUN exists (error)", sh("run_checker.sh", null, "h-null", "1"), base, want=2)
    run("run_checker.sh bad R (error)", sh("run_checker.sh", null, "h-x", "0"), base, want=2)
    run("run_checker.sh SIGTERM (null)", sh("run_checker.sh", null, "h-term", "1"), base, signum=signal.SIGTERM, delay=8,
        check=lambda st, t: "" if len(ledger_lines(hist)) == 1 else "a history line was written")
    host, log = start_mock(ANSWERS)
    wrap = os.path.join(BENCH, "producers", "tldcheck.sh")
    out = os.path.join(mk("ckout"), "out")
    mock = {"TLDCHECK": TC, "TLD_AI_HOST": host, "TLD_AI_LLM": "inkling-2-mini", "TLD_AI_DECIDER": "autotrust-jev",
            "CHECKER_OUT": out}
    run("run_checker.sh tldcheck+mock SIGTERM", sh("run_checker.sh", wrap, "h-termtc", "1"), dict(base, **mock),
        signum=signal.SIGTERM, delay=45,
        check=lambda st, t: "" if not os.path.exists(os.path.join(res, "h-termtc", "meta.tsv")) and
        subprocess.run(["pgrep", "-f", out], capture_output=True).returncode != 0 else "results written or a process is left")
    shutil.rmtree(out, ignore_errors=True)
    run("run_checker.sh tldcheck+mock R=1 (CHECKER_OUT)", sh("run_checker.sh", wrap, "h-tc", "1"), dict(base, **mock), want=0,
        check=lambda st, t: only_results(out) or ("" if "agreement: checked" in t and "disagree 0" in t else "agreement line missing"))
    # ---- gate.sh
    run("gate.sh without a baseline (error)", sh("gate.sh"), dict(base, TLDCHECK=TC), want=2)
    # ---- heldout.sh on a mini archive
    root = mk("heldout")
    D, arch, pw, sha = mini_heldout(root)
    checker = mk("checker-tree")
    with open(os.path.join(checker, "notes.txt"), "w") as f:
        f.write("an unrelated file\n")
    hs = ["sh", os.path.join(D, "scripts", "heldout.sh")]
    hy = {"HELDOUT_PASSFILE": pw, "CONTROLS": "clang-W", "OOM_BUDGET": "5", "JOBS": "4"}
    leaky = mk("checker-leak")
    with open(os.path.join(leaky, "notes.txt"), "w") as f:
        f.write("textbuf_reserve is a name\n")
    run("heldout.sh name check refuses and prints", hs + [arch, null, leaky], hy, want=2,
        check=lambda st, t: "" if "textbuf_reserve" in t and not ledger(D) else "name not printed or a ledger line written")
    run("heldout.sh HELDOUT_ALLOW_NAMES, null R=2", hs + [arch, null, leaky, "2"], dict(hy, HELDOUT_ALLOW_NAMES="textbuf_reserve"),
        want=0, check=lambda st, t: "" if len(ledger(D)) == 1 and "R=2" in ledger(D)[0] else "ledger line missing or R wrong")
    run("heldout.sh oracle R=1", hs + [arch, os.path.join(BENCH, "producers", "oracle.sh"), checker], hy, want=0,
        check=lambda st, t: "" if len(ledger(D)) == 2 else "no second ledger line")
    mockh = dict(hy, TLDCHECK=TC, TLD_AI_HOST=host, TLD_AI_LLM="inkling-2-mini", TLD_AI_DECIDER="autotrust-jev")
    run("heldout.sh tldcheck+mock R=2", hs + [arch, wrap, checker, "2"], mockh, want=0,
        check=lambda st, t: "" if len(ledger(D)) == 3 and "R=2" in ledger(D)[2] else "no third ledger line")
    bad = mk("badproducer") + "/p.sh"
    with open(bad, "w") as f:
        f.write("#!/bin/sh\nexit 7\n")
    os.chmod(bad, 0o755)
    run("heldout.sh failing producer (exit 3)", hs + [arch, bad, checker], hy, want=3,
        check=lambda st, t, n=len(ledger(D)): "" if len(ledger(D)) == n else "a ledger line was written")
    run("heldout.sh SIGTERM", hs + [arch, null, checker, "2"], hy, signum=signal.SIGTERM, delay=3,
        check=lambda st, t, n=len(ledger(D)): "" if len(ledger(D)) == n else "a ledger line was written")
    # ---- nothing in the bench outside results/ was written
    changed = []
    for r, dirs, files in os.walk(BENCH):
        if os.path.relpath(r, BENCH).split(os.sep)[0] == "results":
            continue
        for f in files:
            p = os.path.join(r, f)
            if os.path.getmtime(p) > os.path.getmtime(stamp) and "__pycache__" not in p:
                changed.append(os.path.relpath(p, BENCH))
    results.append(not changed)
    print("%-52s %s" % ("bench files written by the tests", "none" if not changed else ", ".join(changed)))
    print("test_harness: %d of %d scenarios clean" % (sum(results), len(results)))
    return 0 if all(results) else 1


def ledger_lines(path):
    if not os.path.exists(path):
        return []
    with open(path) as f:
        return [l for l in f if l.strip() and not l.startswith("#") and not l.startswith("date\t")]


def only_results(outdir):
    """A user-named output directory holds results only: no binary, object or library."""
    odd = []
    for r, dirs, files in os.walk(outdir):
        for f in files:
            p = os.path.join(r, f)
            ext = os.path.splitext(f)[1]
            if ext in (".o", ".a", ".so", ".dylib", ".exe") or f in ("a.out",) or (os.access(p, os.X_OK) and f != "repro.sh"):
                odd.append(os.path.relpath(p, outdir))
    return ("not results: " + ", ".join(odd[:5])) if odd else ""


if __name__ == "__main__":
    sys.exit(main())
