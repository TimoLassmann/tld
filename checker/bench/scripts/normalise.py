# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""normalise.py RUN OUTDIR...: turn the raw output of controls.sh / wcontrols.sh into
findings rows (the interface every producer writes, 03-bench-design section 4.6):

    producer  run  snapshot  file  line  kind  witness  message

written to OUTDIR/findings.tsv (tab separated, with a header line). file is relative to
the tree; a finding with no location in the tree has file "-" and line 0. kind comes
from classmap.tsv (gcc -fanalyzer: from its CWE id via kinds.tsv first); "-" when the
check maps to no kind. Identical rows (same producer, file, line, kind, message) are
written once. Standard library only; run with `uv run python -I`.
"""
import fnmatch
import os
import re
import sys

BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

DIAG = re.compile(r"^(?P<file>[^\s:][^:]*):(?P<line>\d+):(?:(?P<col>\d+):)? (?P<sev>warning|error): "
                  r"(?P<msg>.*?)(?P<ids>(?: \[[^\]]+\])*)\s*$")
FRAME = re.compile(r"^\s*#\d+\s+(?:0x[0-9a-fA-F]+\s+in\s+)?(?P<fn>\S+)\s+(?P<file>[^\s:()]+):(?P<line>\d+)(?::\d+)?")
UBSAN = re.compile(r"^(?P<file>[^\s:][^:]*):(?P<line>\d+):(?:\d+:)? runtime error: (?P<msg>.*)$")
ASAN = re.compile(r"ERROR: AddressSanitizer: (?P<type>.+?)(?: on (?:address|unknown address|0x)\S*.*)?$")
TSAN = re.compile(r"WARNING: ThreadSanitizer: (?P<type>.+?)(?: \(pid=\d+\))?\s*$")
LEAKBLOCK = re.compile(r"^(Direct|Indirect) leak of \d+ byte")


def load_tsv(path):
    rows = []
    with open(path) as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            rows.append(line.split("\t"))
    return rows


KINDS = load_tsv(os.path.join(BENCH, "kinds.tsv"))
CWE2KIND = {}
for k, cwes, _ in KINDS:
    for c in cwes.split(","):
        if c != "-":
            CWE2KIND[c.strip()] = k
CLASSMAP = load_tsv(os.path.join(BENCH, "classmap.tsv"))


def classify(source, ident):
    for src, pat, kind in CLASSMAP:
        if src == source and fnmatch.fnmatchcase(ident, pat):
            return kind
    return "-"


class Tree:
    def __init__(self, root):
        self.root = os.path.realpath(root)
        self.files = set()
        self.by_base = {}
        for d, _, fs in os.walk(self.root):
            for f in fs:
                rel = os.path.relpath(os.path.join(d, f), self.root)
                self.files.add(rel)
                self.by_base.setdefault(f, []).append(rel)

    def rel(self, path):
        """Path relative to the tree, or None when the file is not part of it."""
        if os.path.isabs(path):
            p = os.path.realpath(path)
            if p.startswith(self.root + os.sep):
                return os.path.relpath(p, self.root)
            return None
        p = os.path.normpath(path)
        if p in self.files:
            return p
        cands = self.by_base.get(os.path.basename(p), [])
        if len(cands) == 1 and ("/" not in p or cands[0].endswith(p)):
            return cands[0]
        return None


def static_findings(producer, text, tree):
    out = []
    for line in text.splitlines():
        m = DIAG.match(line)
        if not m:
            continue
        rel = tree.rel(m.group("file"))
        if rel is None:
            continue
        ids = re.findall(r"\[([^\]]+)\]", m.group("ids") or "")
        ids = [i.split(",")[0] for i in ids]
        kind = "-"
        ident = ids[-1] if ids else ("error" if m.group("sev") == "error" else "-")
        if producer == "gcc-An":
            for i in ids:
                if i.startswith("CWE-") and i[4:] in CWE2KIND:
                    kind = CWE2KIND[i[4:]]
                    ident = i
                    break
            if kind == "-":
                kind = classify("flag", ident)
        elif producer in ("clang-W", "gcc-W"):
            kind = classify("flag", ident)
        elif producer in ("clang-An", "clang-An-max"):
            kind = classify("analyzer", ident)
        elif producer in ("tidy", "tidy-max"):
            if ident.startswith("clang-analyzer-"):
                kind = classify("analyzer", ident[len("clang-analyzer-"):])
            elif ident.startswith("clang-diagnostic-"):
                kind = classify("flag", "-W" + ident[len("clang-diagnostic-"):])
            elif ident == "error":
                kind = classify("flag", "error")
            else:
                kind = classify("tidy", ident)
        msg = "%s: %s" % (ident, m.group("msg").strip())
        out.append((rel, int(m.group("line")), kind, msg))
    return out


def first_frame(lines, start, tree):
    """(file, line, function) of the first frame in the tree after lines[start]."""
    i = start + 1
    seen_frame = False
    while i < len(lines):
        m = FRAME.match(lines[i])
        if m:
            seen_frame = True
            rel = tree.rel(m.group("file"))
            if rel is not None:
                return rel, int(m.group("line")), m.group("fn")
        elif seen_frame and not lines[i].strip():
            break
        i += 1
    return "-", 0, "-"


def runtime_findings(text, tree):
    out = []
    lines = text.splitlines()
    leak_mode = False
    for i, line in enumerate(lines):
        m = ASAN.search(line)
        if m:
            t = m.group("type").strip()
            f, ln, fn = first_frame(lines, i, tree)
            out.append((f, ln, classify("asan", t), "asan %s in %s" % (t, fn)))
            continue
        if "ERROR: LeakSanitizer: detected memory leaks" in line:
            leak_mode = True
            continue
        if leak_mode and LEAKBLOCK.match(line):
            f, ln, fn = first_frame(lines, i, tree)
            out.append((f, ln, classify("lsan", "detected memory leaks"), "lsan leak allocated in %s" % fn))
            continue
        m = TSAN.search(line)
        if m:
            t = m.group("type").strip()
            f, ln, fn = first_frame(lines, i, tree)
            out.append((f, ln, classify("tsan", t), "tsan %s in %s" % (t, fn)))
            continue
        m = UBSAN.match(line)
        if m:
            msg = m.group("msg").strip()
            rel = tree.rel(m.group("file"))
            ln = int(m.group("line"))
            if rel is None:
                rel, ln, _ = first_frame(lines, i, tree)
            # numbers and addresses vary between runs; keep the words
            short = re.sub(r"0x[0-9a-f]+|-?\d+(\.\d+)?(e[+-]?\d+)?", "N", msg)
            out.append((rel, ln, classify("ubsan", msg), "ubsan " + short))
    return out


def read(path):
    with open(path, errors="replace") as f:
        return f.read()


def normalise(run, outdir):
    label = read(os.path.join(outdir, "label")).strip()
    tree = Tree(read(os.path.join(outdir, "tree")).strip())
    raw = os.path.join(outdir, "raw")
    rows = []
    for producer in ("clang-W", "gcc-W", "gcc-An", "clang-An", "tidy", "clang-An-max", "tidy-max"):
        p = os.path.join(raw, producer + ".txt")
        if os.path.exists(p):
            for r in static_findings(producer, read(p), tree):
                rows.append((producer,) + r)
    for mode in ("asan", "ubx", "tsan", "oom", "fuzz"):
        d = os.path.join(raw, mode + "-tests")
        if not os.path.isdir(d):
            continue
        for name in sorted(os.listdir(d)):
            if name.endswith(".txt"):
                for r in runtime_findings(read(os.path.join(d, name)), tree):
                    rows.append((mode + "-tests",) + r)
    for mode in ("asan", "ubx", "tsan"):
        p = os.path.join(raw, mode + "-witness.txt")
        if os.path.exists(p):
            for r in runtime_findings(read(p), tree):
                rows.append((mode + "-witness",) + r)
    seen = set()
    with open(os.path.join(outdir, "findings.tsv"), "w") as f:
        f.write("producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n")
        for producer, file, line, kind, msg in rows:
            key = (producer, file, line, kind, msg)
            if key in seen:
                continue
            seen.add(key)
            msg = msg.replace("\t", " ")
            f.write("%s\t%s\t%s\t%s\t%d\t%s\t-\t%s\n" % (producer, run, label, file, line, kind, msg))
    return len(seen)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    run = sys.argv[1]
    for outdir in sys.argv[2:]:
        n = normalise(run, outdir)
        print("%s: %d findings" % (outdir, n))


if __name__ == "__main__":
    main()
