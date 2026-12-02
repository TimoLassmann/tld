# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""test_hygiene.py: the bench scripts leave no temporary file behind (rule C).

Each scenario runs a script with TMPDIR set to a fresh empty directory and BENCH_WORK unset,
so the script makes its own private work directory under TMPDIR; afterwards TMPDIR must be
empty again. Scenarios: success, an error exit (unknown case), a failed build, SIGINT to the
process group mid-run (what Ctrl-C does), SIGTERM to the script mid-run, and the Python
scripts (window.py on a snapshot with generated sources, rulea.py with a witness finding).
It also checks that no file in the bench outside results/ was written. All test files are
under one directory made below the caller's $TMPDIR (else /tmp), removed on every exit.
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
BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(HERE)
ROOT = tempfile.mkdtemp(prefix="tldcheck-hygiene.", dir=os.environ.get("TMPDIR") or "/tmp")


def _clean():
    shutil.rmtree(ROOT, ignore_errors=True)


atexit.register(_clean)
signal.signal(signal.SIGTERM, lambda s, f: sys.exit(143))
signal.signal(signal.SIGINT, lambda s, f: sys.exit(130))
results = []


def fresh_tmp(name):
    d = os.path.join(ROOT, "".join(ch if ch.isalnum() else "_" for ch in name))  # the scripts split words: no spaces in paths
    os.makedirs(d)
    return d


def env_for(tmp):
    e = {k: v for k, v in os.environ.items() if k not in ("BENCH_WORK", "TLDCHECK_BENCH")}
    e["TMPDIR"] = tmp
    return e


def scenario(name, argv, signum=None, group=False, delay=1.5, cwd=None, setup=None):
    tmp = fresh_tmp(name)
    if setup:
        setup()
    errf = os.path.join(ROOT, name.replace(" ", "_") + ".err")
    with open(errf, "w") as ef:
        p = subprocess.Popen(argv, env=env_for(tmp), cwd=cwd, stdout=ef, stderr=subprocess.STDOUT,
                             start_new_session=True)
    sent = signum is None
    if signum is not None:
        time.sleep(delay)
        if p.poll() is None:
            sent = True
            if group:
                os.killpg(p.pid, signum)
            else:
                os.kill(p.pid, signum)
    try:
        st = p.wait(timeout=300)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        st = "timeout"
    left = sorted(os.listdir(tmp))
    if not sent:
        print(open(errf).read()[-600:])
        rt = os.path.join(ROOT, 'run', 'rulea.tsv')
        print(open(rt).read() if os.path.exists(rt) else 'no rulea.tsv')
    ok = not left and sent
    results.append(ok)
    print("%-34s exit %-8s TMPDIR %s%s%s" % (name, st, "empty" if not left else "NOT EMPTY: ", ", ".join(left),
                                             "" if sent else "  (the script ended before the signal: scenario void)"))


def main():
    stamp = os.path.join(ROOT, "stamp")
    open(stamp, "w").close()
    time.sleep(1.1)
    w = os.path.join(HERE, "witness.sh")
    scenario("witness success", ["sh", w, "t036", "pre"])
    scenario("witness unknown case (error)", ["sh", w, "nosuchcase", "pre"])
    scenario("witness failed build", ["sh", w, "s001", "tld-8a82377"])
    scenario("witness SIGINT (process group)", ["sh", w, "t039", "pre"], signal.SIGINT, group=True, delay=1.2)
    scenario("witness SIGTERM (script)", ["sh", w, "t039", "pre"], signal.SIGTERM, group=False, delay=1.0)
    out = os.path.join(ROOT, "controls-out")
    scenario("controls.sh clang-W (--out given)", ["sh", os.path.join(HERE, "controls.sh"), "seed-chunk", out],
             setup=lambda: None)
    shutil.rmtree(out, ignore_errors=True)
    scenario("controls.sh SIGTERM", ["sh", os.path.join(HERE, "controls.sh"), "tld-8a82377", out], signal.SIGTERM, delay=4)
    shutil.rmtree(out, ignore_errors=True)
    # window.py on a snapshot with generated sources (impl lines): its temp unit is removed
    tree = os.path.join(ROOT, "tree-0a093a7")
    subprocess.run(["sh", os.path.join(HERE, "materialise.sh"), "tld-0a093a7", tree], env=env_for(fresh_tmp("mat")),
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    scenario("window.py --on (impl snapshot)", [sys.executable, "-I", os.path.join(HERE, "window.py"), "t031", tree,
                                                "--on", "tld-0a093a7"])
    # rulea.py: a finding that carries a witness (seed-chunk's own truth witness)
    run = os.path.join(ROOT, "run")
    os.makedirs(os.path.join(run, "findings"))
    wit = os.path.join(BENCH, "cases", "s002", "witness.c")
    with open(os.path.join(run, "findings", "seed-chunk.tsv"), "w") as f:
        f.write("producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n")
        f.write("hyg\t-\tseed-chunk\tchunked.c\t1\tmem-bounds\t%s\thygiene test\n" % wit)
    scenario("rulea.py", [sys.executable, "-I", os.path.join(HERE, "rulea.py"), run])
    scenario("rulea.py SIGTERM", [sys.executable, "-I", os.path.join(HERE, "rulea.py"), run], signal.SIGTERM, delay=0.9)
    # nothing in the bench outside results/ was written
    changed = []
    for root, dirs, files in os.walk(BENCH):
        if os.path.relpath(root, BENCH).split(os.sep)[0] == "results":
            continue
        for f in files:
            p = os.path.join(root, f)
            if os.path.getmtime(p) > os.path.getmtime(stamp) and "__pycache__" not in p:
                changed.append(os.path.relpath(p, BENCH))
    ok = not changed
    results.append(ok)
    print("%-34s %s" % ("bench files written by the tests", "none" if ok else ", ".join(changed)))
    print("test_hygiene: %d of %d scenarios clean" % (sum(results), len(results)))
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
