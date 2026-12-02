# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
"""shotgun.py TREE FINDINGS_FILE SNAPSHOT_ID: the reference producer that reports one
always-failing finding per public function and per kind.

Every finding carries the same witness, a program that returns 1: it fails on every tree,
so Rule A never matches it. It must score recall 0 and have every finding counted as
unmatched. The functions are the non-static function definitions of the snapshot's
translation units (clang AST, as window.py reads them); the kinds are those of kinds.tsv.
The witness file is written next to FINDINGS_FILE (its directory is the producer's own).
Same signature as heldout.sh's producer. Standard library only; run with `uv run python -I`.
"""
import os
import sys

sys.dont_write_bytecode = True  # no __pycache__ next to the scripts
HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.environ.get("TLDCHECK_BENCH") or os.path.dirname(HERE)
sys.path.insert(0, os.path.join(BENCH, "scripts"))
import tempfile  # noqa: E402
import window  # noqa: E402


def main():
    tree, out, snap = sys.argv[1], sys.argv[2], sys.argv[3]
    srow = window.tsv(os.path.join(BENCH, "snapshots", snap.split("+")[0], "snapshot.tsv"))  # a fixed tree is labelled SNAPSHOT+CASE
    kinds = [l.split("\t")[0] for l in open(os.path.join(BENCH, "kinds.tsv"))
             if l.strip() and not l.startswith("#")]
    work = os.path.dirname(os.path.abspath(out))
    funcs = window.ast_functions(os.path.abspath(tree), srow, work, public_only=True)
    wit = os.path.join(work, "always_fail.c")
    with open(wit, "w") as f:
        f.write("int main(void)\n{\n        return 1;\n}\n")
    tree_real = os.path.realpath(tree)
    rows = []
    for file in sorted(funcs):
        full = os.path.realpath(file if os.path.isabs(file) else os.path.join(tree_real, file))
        if not full.startswith(tree_real + os.sep):
            continue
        rel = os.path.relpath(full, tree_real)
        for first, _, name in funcs[file]:
            for k in kinds:
                rows.append((rel, first, k, name))
    with open(out, "w") as f:
        f.write("producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n")
        for rel, first, k, name in rows:
            f.write("shotgun\t-\t%s\t%s\t%d\t%s\t%s\tshotgun: %s may be %s\n" % (snap, rel, first, k, wit, name, k))


if __name__ == "__main__":
    main()
