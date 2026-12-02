# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""window.py CASE TREE: derive a case's window.tsv from its fix.patch and the clang AST.

For every group of changed lines in fix.patch, take the lines on the pre side (for a pure
insertion, the pre line it follows). The window is the line range of the smallest
definition that encloses them in the pre file: a function definition (from
`clang -Xclang -ast-dump=json` of the snapshot's translation units) or a `#define`
(its line plus backslash continuations). A change outside any definition is its own
window. No line-count constant is involved.

TREE is the materialised pre tree (scripts/windows.sh passes it). Prints window.tsv.

window.py CASE TREE --on SNAPSHOT: the same windows in another tree (the case's post
tree, or another snapshot where the case is present): each window's definition is looked
up by name in the same file of TREE (built as SNAPSHOT says), or in any file of TREE when
that file does not exist there (tld's later single-header layout). Windows at file scope, and
definitions that do not exist there, are left out. Used by presence.sh.
Standard library only; run with `uv run python -I`.
"""
import json
import os
import re
import subprocess
import sys
import tempfile

BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CANARY = "# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d"


def tsv(path):
    rows = []
    with open(path) as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#") or "\t" not in line:
                continue
            k, v = line.split("\t", 1)
            rows.append((k, v))
    return rows


def first(rows, key, default=None):
    for k, v in rows:
        if k == key:
            return v
    return default


def every(rows, key):
    return [v for k, v in rows if k == key]


def patch_groups(patch_text):
    """Yield (file, [pre lines]) per contiguous group of changed lines."""
    file = None
    old = new = 0
    group = []
    anchor = None
    out = []

    def flush():
        nonlocal group, anchor
        if file is not None and (group or anchor is not None):
            out.append((file, group if group else [anchor]))
        group = []
        anchor = None

    for line in patch_text.splitlines():
        if line.startswith("--- "):
            flush()
            continue
        if line.startswith("+++ "):
            path = line[4:].split("\t")[0].strip()
            file = path.split("/", 1)[1] if "/" in path else path
            continue
        m = re.match(r"@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@", line)
        if m:
            flush()
            old = int(m.group(1))
            new = int(m.group(2))
            continue
        if file is None or not line:
            continue
        tag = line[0]
        if tag == " ":
            flush()
            old += 1
            new += 1
        elif tag == "-":
            group.append(old)
            old += 1
        elif tag == "+":
            if not group and anchor is None:
                anchor = max(old - 1, 1)
            new += 1
        elif tag == "\\":
            continue
    flush()
    return out


def ast_functions(tree, snap_rows, workdir, public_only=False):
    """{file: [(first, last, name)]} for every function definition in the snapshot's TUs.
    public_only leaves out functions with internal linkage (storage class static)."""
    clang = os.environ.get("CLANG", "/opt/homebrew/opt/llvm/bin/clang")
    tus = list(every(snap_rows, "tu"))
    impl = every(snap_rows, "impl")
    # The generated translation unit of a snapshot with `impl` lines lives in a private
    # temporary directory (under $TMPDIR) that is removed when this function returns.
    tmp = tempfile.TemporaryDirectory(prefix="tldcheck-window.", dir=workdir if workdir and os.path.isdir(workdir) else None)
    if impl:
        p = os.path.join(tmp.name, "window_impl.c")
        with open(p, "w") as f:
            f.write("\n".join(impl) + "\n")
        tus.append(p)
    cflags = first(snap_rows, "cflags", "").split()
    inc = ["-I" + d for d in every(snap_rows, "include")]
    funcs = {}
    for tu in tus:
        cmd = [clang] + cflags + inc + ["-fsyntax-only", "-Xclang", "-ast-dump=json", tu]
        res = subprocess.run(cmd, cwd=tree, capture_output=True, text=True)
        if res.returncode != 0:
            tmp.cleanup()
            sys.exit("window.py: clang failed on %s:\n%s" % (tu, res.stderr[-2000:]))
        ast = json.loads(res.stdout)
        state = {"file": None, "line": None}

        def loc(d):
            # A location record updates the running file/line (the JSON dumper prints
            # file and line only when they change). Returns (file, line).
            if "spellingLoc" in d or "expansionLoc" in d:
                r = None
                for key in ("spellingLoc", "expansionLoc"):
                    if key in d:
                        r = loc(d[key])
                return r  # the expansion location: where the text is
            if "file" in d:
                state["file"] = d["file"]
            if "line" in d:
                state["line"] = d["line"]
            if "offset" in d or "line" in d or "col" in d:
                return (state["file"], state["line"])
            return None

        def walk(node, top):
            if isinstance(node, dict):
                kind = node.get("kind")
                begin = end = None
                if "loc" in node and isinstance(node["loc"], dict):
                    loc(node["loc"])
                if "range" in node and isinstance(node["range"], dict):
                    r = node["range"]
                    if "begin" in r:
                        begin = loc(r["begin"])
                    if "end" in r:
                        end = loc(r["end"])
                for k, v in node.items():
                    if k in ("loc", "range"):
                        continue
                    if isinstance(v, (dict, list)):
                        walk(v, False)
                if kind == "FunctionDecl" and begin and end and begin[0] and end[1] \
                        and not (public_only and node.get("storageClass") == "static"):
                    has_body = any(isinstance(c, dict) and c.get("kind") == "CompoundStmt"
                                   for c in node.get("inner", []))
                    if has_body and begin[0] == end[0]:
                        f = os.path.normpath(begin[0])
                        funcs.setdefault(f, set()).add((begin[1], end[1], node.get("name", "?")))
            elif isinstance(node, list):
                for v in node:
                    walk(v, top)

        walk(ast, True)
    tmp.cleanup()
    return {k: sorted(v) for k, v in funcs.items()}


def macro_ranges(path):
    """[(first, last, name)] of every #define in the file (continuation lines included)."""
    out = []
    with open(path, errors="replace") as f:
        lines = f.read().split("\n")
    i = 0
    while i < len(lines):
        m = re.match(r"\s*#\s*define\s+([A-Za-z_][A-Za-z_0-9]*)", lines[i])
        if m:
            j = i
            while lines[j].rstrip().endswith("\\") and j + 1 < len(lines):
                j += 1
            out.append((i + 1, j + 1, m.group(1)))
            i = j + 1
        else:
            i += 1
    return out


def main_on(case, tree, snap):
    cdir = os.path.join(BENCH, "cases", case)
    srow = tsv(os.path.join(BENCH, "snapshots", snap, "snapshot.tsv"))
    funcs = ast_functions(tree, srow, os.environ.get("TMPDIR", "/tmp"))
    print(CANARY)
    print("# Generated by scripts/window.py --on %s: the windows of window.tsv, found by" % snap)
    print("# definition name in this tree (%s)." % os.path.basename(tree))
    seen = set()
    for k, v in tsv(os.path.join(cdir, "window.tsv")):
        if k != "window":
            continue
        file, _, _, name, how = v.split("\t")
        if name == "-":
            continue
        # The same file when this tree has it; otherwise (a layout change, such as
        # tld's single header) every file of the tree, by definition name.
        files = [file] if os.path.exists(os.path.join(tree, file)) else sorted(funcs)
        if how == "macro" and not os.path.exists(os.path.join(tree, file)):
            files = sorted(set(funcs) | {f for f in (os.path.relpath(os.path.join(d, x), tree)
                                                     for d, _, xs in os.walk(tree) for x in xs)
                                         if f.endswith((".h", ".c"))})
        for f in files:
            if how == "function":
                defs = funcs.get(f, [])
            else:
                defs = macro_ranges(os.path.join(tree, f)) if os.path.exists(os.path.join(tree, f)) else []
            for a, b, n in defs:
                if n == name and (f, a, b, n) not in seen:
                    seen.add((f, a, b, n))
                    print("window\t%s\t%d\t%d\t%s\t%s" % (f, a, b, n, how))


def main():
    if len(sys.argv) == 5 and sys.argv[3] == "--on":
        main_on(sys.argv[1], os.path.abspath(sys.argv[2]), sys.argv[4])
        return
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    case, tree = sys.argv[1], os.path.abspath(sys.argv[2])
    cdir = os.path.join(BENCH, "cases", case)
    crow = tsv(os.path.join(cdir, "case.tsv"))
    snap = first(crow, "pre")
    srow = tsv(os.path.join(BENCH, "snapshots", snap, "snapshot.tsv"))
    with open(os.path.join(cdir, first(crow, "fix", "fix.patch"))) as f:
        groups = patch_groups(f.read())
    workdir = os.environ.get("TMPDIR", "/tmp")
    funcs = ast_functions(tree, srow, workdir)
    windows = []
    for file, lines in groups:
        lo, hi = min(lines), max(lines)
        cands = [(a, b, n, "function") for (a, b, n) in funcs.get(file, []) if a <= lo and hi <= b]
        cands += [(a, b, n, "macro") for (a, b, n) in macro_ranges(os.path.join(tree, file))
                  if a <= lo and hi <= b]
        if cands:
            a, b, n, how = min(cands, key=lambda c: (c[1] - c[0], c[0]))
        else:
            # A group spanning several definitions: every definition it touches.
            touched = [(a, b, n, "function") for (a, b, n) in funcs.get(file, [])
                       if not (b < lo or hi < a)]
            if touched:
                for a, b, n, how in touched:
                    windows.append((file, a, b, n, how))
                continue
            a, b, n, how = lo, hi, "-", "file-scope"
        windows.append((file, a, b, n, how))
    seen = set()
    print(CANARY)
    print("# Generated by scripts/window.py from fix.patch and the clang AST of the pre tree.")
    print("# window: file<TAB>first line<TAB>last line<TAB>definition<TAB>kind of definition")
    for w in windows:
        if w in seen:
            continue
        seen.add(w)
        print("window\t%s\t%d\t%d\t%s\t%s" % w)


if __name__ == "__main__":
    main()
