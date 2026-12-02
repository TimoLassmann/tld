<!-- TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d -->

<!-- Copied on 2026-12-01 from the session note 03-bench-design.md, which lived in a scratch
     directory. The text is unchanged; where it differs from README.md, README.md is current. -->

# 03 - Benchmark design for tldcheck

Inputs: 01-critique.md, 02-controls.md (both read in full), the vision
(scratch/checker/tldcheck-plan.html, text only), tld_fixed_bugs.csv, and tld's git
history around 22 Nov 2026. This note designs the benchmark only. It assumes nothing
about how the checker works beyond one interface: the checker reads a source tree and
writes a findings file (section 4.6).

Two facts from the repo shape the design:

- The four large fix commits (c32e9c2 stats, 5ff5cb2 tpool/rng/kdtree, 6cd70b9
  core/alloc/string/misc/hash/sort/shuffle/logsum/bitfield, 99232b8 JSON/template) all
  have the same parent, **8a82377**. That snapshot is a multi-file project (49 files under
  src/, 5.9k non-blank lines, MIT since 3fc3333) and holds most of the 39 CSV bugs at once.
  The later fixes (e124dbc, 0c26ef5, 9918bb9, ff45da2, 9c59ee3, bebaa83, 74b8883, 07af69d,
  de9e394, 9913d8e, 911c286, 4deb71d, 4daaef9, 529e541) each have their own parent, about a
  dozen distinct pre-fix snapshots in all, several of them the single-header tld.h.
- Each fix commit carries its witness tests in the API of its own day
  (`tests/utests/unit_fix_*.c` at the fix commit; `tests/regression/regress_*.c` later),
  so back-porting is mostly cutting one test out per defect, not rewriting to an old API.

## 0. Decisions at a glance

| question | decision | why, in one line |
|---|---|---|
| unit of truth | a **case** = one defect = a pre-fix tree + a minimal fix patch + a witness test | the Defects4J model; the patch fixes only this defect, so "passes after the patch" is causal |
| what the checker runs on | a **snapshot** (a source tree); its truth is every case whose witness fails on it | one run on 8a82377 scores ~30 defects at once; no per-case re-runs |
| matching | (A) a finding with a test matches when the test fails on pre, passes on pre+fix, fails on pre again; (B) a finding without a test matches on file + enclosing-function window + observable kind | A is behavioural and exact; B uses only ranges derived from the fix diff, no ± constant |
| class | two labels: `cause` (CSV class, for reporting) and `kind` (observable symptom from a closed CWE-based list, for matching) | tools report symptoms; the same use-after-free came from aliasing (b03), error path (b08) and input edge (b14) |
| controls | every control is a findings producer, scored by the same matcher as the checker | "control catches it" is then measured, not asserted |
| checker credit | only on cases no control matches; full table always reported | the user's earn-its-keep rule |
| negatives | designated clean snapshots (FP per KLOC) + the post-fix side of every case (paired FP) | both are needed: one measures load, the other whether the tool sees the fix |
| held-out | never tld history; external real bugs + separately written seeded cases; encrypted, outside the public repo | tld's 39 bugs are public, known to the developer and in the vision's prompts |
| size | credible: 100 control-missed real positives in held-out, 50 KLOC of clean code; v0: tld history only | Wilson 95% half-width ~0.10 at n=100 vs ~0.15 at n=38 |
| scripts | POSIX sh for running tools; `uv run python -I`, stdlib only, for windows, normalising and scoring | the measuring code must not share a library with the code it measures |

## 1. What the benchmark has to answer

1. Which defects do the deterministic tools already on the machine find, on real code,
   in the place the bug is? (Replaces the 02 reproducer table with measurements on
   the real pre-fix trees.)
2. On the defects they miss, how many does a given checker find (recall), how many of its
   reports are real (precision), how much does it report on correct code (FP per KLOC),
   does it tell a fixed version from a broken one (paired FP), and how much do these vary
   between runs?
3. Are those numbers about bugs nobody showed the checker's developers (held-out) or about
   bugs they know (dev)?

The benchmark scores any producer of findings: the checker, each control tool, or a
coding-agent audit (critique, section 3), so they can all be compared on the same cases.

## 2. Core model: snapshots and cases

**Snapshot.** A source tree plus how to build it. Either a git commit of tld
(materialised with `git archive`, never with .git), a vendored tree of an external
project, or a seeded mini-project. `snapshot.tsv` gives the library sources, include
dirs, flags, link libraries, and the project's own test programs (those that existed at
that commit; for seeded projects, a test file written to exercise normal use).

**Case.** One defect:

- `pre`: the snapshot holding the defect.
- `fix.patch`: the minimal change that removes this defect and nothing else, the
  Defects4J practice of isolating the bug fix from refactoring in the same commit. tld's
  22 Nov commits bundle many fixes plus renames; each defect gets its own minimal patch
  cut from the real fix. `post` = pre + fix.patch.
- `witness.c`: one C program, built against the snapshot's library, that exits non-zero
  (or trips a sanitizer) when the defect is present and exits 0 when it is not. Valid only
  if it compiles on both pre and post, fails on pre and passes on post. This is the
  FAIL_TO_PASS rule of SWE-bench and Defects4J's triggering tests.
- `window`: derived from fix.patch (section 6.2), not typed by hand.

**Truth of a snapshot.** The set of cases whose witness fails on it, measured by running
every witness on every snapshot it compiles on (`presence.tsv`, generated). On tld this
resolves the open question of which bugs ca722c6 or 8a82377 really contain (critique,
section 0): presence is measured, not assumed. A witness that does not compile on a
snapshot leaves that case's presence "unknown" there; findings in its window are then
neither credited nor counted as false positives.

**Finding the fix commit.** For each CSV row, `git bisect run` with the witness between
8a82377 and HEAD finds the commit that removed the defect (exit 125, "skip", where the
witness does not compile across the 22 Nov renames). The parent of that commit is `pre`.
Rows that were fixed twice (bug 7: 0c26ef5 then 07af69d) become two cases if the
witnesses differ.

**Bundled CSV rows are split.** Row 17 (variance, mean, normal_pdf, shannon) becomes one
case per function and behaviour; 02 already found 38 defects in 37 rows this way. `csv_row`
keeps the link back.

## 3. Case sources and mix

### (a) Real bugs from tld's history (dev only)

All 39 CSV rows, split into defects, each with pre, minimal patch, witness and window.
Rows whose defect only shows on Linux (35 static-link `error()`, 37 realpath under
-std=c11, 9 32-bit wrap) are kept with `platform linux` (or `linux-32`); on macOS they are
reported as "not run", never as missed. The tld_ai rows (8, 9, 38, 39) are kept: they have
their own pre-fix snapshots after 7d28e45. They are **dev only** (section 8).

Licence: MIT at every pre-fix snapshot (the switch to MIT is 3fc3333, before 8a82377).

### (b) Real bugs from other permissively licensed C projects (the bulk of held-out)

Licence rule: only MIT, BSD-2/BSD-3, ISC, zlib, Unlicense/CC0/public domain. The LICENSE
file of the pinned commit is copied into the snapshot (MIT and BSD require the notice to
travel with the copy) and its SHA-256 recorded. Apache-2.0 only if the user agrees (NOTICE
and patent clauses). GPL/LGPL are excluded, which rules out ManyBugs, coreutils and most of
BugsC++.

Candidate projects (licence to be confirmed from the LICENSE at the pinned commit, not
from memory): cJSON, parson, jsmn, jansson, sds, klib, inih, utf8proc, miniz, zlib,
libyaml, cmark, stb, xxHash, tinyexpr. They were chosen because they are small C
libraries with public fix histories in the same domains as tld's silent bugs: parsers,
number round-trips, string buffers, hashing, statistics and RNG helpers.

Selection protocol, so that no model picks the bugs (critique risk d, layer 1):

1. Mechanical candidate list per project: every commit after a stated date whose message
   or linked issue says it fixes a bug and that changes a `.c`/`.h` file, in date order.
2. Inclusion: the defect can be shown by a witness that compiles on pre and post on
   macOS (or on Linux, marked), one defect per case after minimising, and the pre snapshot
   builds. No filter on "findable by an LLM" or on bug class.
3. Every candidate not taken is listed in `excluded.tsv` with its reason (no witness, does
   not build, performance only, documentation only, multiple defects that cannot be split).
4. Record the fix date: contamination is reported by date (section 8).

### (c) Hand-written seeded cases per class

Purpose: cover classes with few real cases and give controlled near-miss negatives. Not
the headline.

- Each seeded case is a small, plausible module (a few hundred lines, a header with doc
  comments stating the contract, a test file that exercises normal use and passes), not a
  20-line reproducer. The bug is written as a bad/good pair; good = post, and the pair's
  diff is the fix.patch, so windows and witnesses follow the same rules as real cases.
- Each seeded defect imitates a named real bug (a commit, a CVE, or a Juliet CWE pattern)
  and records it in `imitates`. No free invention.
- Neutral naming: no `BUG` comments, no file names that say what is wrong. The 02
  probes (`b11_edge_variance_n1.c` with `/* BUG */` markers) cannot be used as they stand.
  They can be converted: markers stripped, renamed, given a good version and a normal-use
  test.
- `author` is recorded (person, or model + session id). Results are always reported
  split by author type, because seeded bugs written by a model and found by a model are
  correlated.
- Juliet C/C++ (NIST SARD) is a known source of bad/good pairs. Most of it is memory-safety
  material that the controls catch, so its use is to check the controls and to add clean
  "good" code. Its licence terms must be checked before vendoring.

### (d) Negatives: as important as positives

Three kinds, each measuring something different:

1. **Clean snapshots** (`role negative`): code with no known defect. These are tld at HEAD
   (dev), external projects at a release tag (held-out), and the good versions of seeded
   modules. They give FP per KLOC. A finding there counts as a false positive until it is
   adjudicated; a confirmed real bug becomes a new case with its own patch and witness,
   and the finding becomes a true positive.
2. **Paired negatives**: the post side of every case. A finding that still matches case
   c on post(c) shows that the producer cannot tell the fixed code from the broken code.
   This adapts the OWASP Benchmark's true/false-positive pairs.
3. **Near-miss negatives** (seeded): correct code that looks like a bug pattern, such as
   `% n` with n a power of two, a self-append that is handled, a comparator that does
   return 0, a variance with an explicit n check, a documented choice of NaN for n = 1.
   These target the main risk named in the critique: findings that encode a model's
   preference.

**Contract choices** (critique C2). Every positive records `contract`:
`documented` (the pre-fix doc comment or a named standard states the expected behaviour),
`implied` (it follows from the definition, e.g. a sample variance needs n >= 2), or
`choice` (reasonable implementations differ, e.g. MFREE(NULL) warns, TLD_JAUTO and
"2024-11"). Recall is always reported with and without `choice` cases. Which of these
count in the headline is the user's call (section 11).

### Mix

Real cases first. Headline numbers use real cases only (a in dev, b in held-out). Seeded
cases are reported alongside, by class and author type, and are added only where a class
has no real case in that split. This avoids a mixing ratio, which would be another
constant.

## 4. Ground-truth format

Plain text, tab-separated, one `key<TAB>value` per line, keys may repeat. It can be read
with `cut`/`awk`, from Python, and from C with tld's own helpers, and it diffs well.
Hand-written and generated data live in separate files: no script ever edits a file a
person wrote, so truth cannot change because of a run.

### 4.1 `cases/<id>/case.tsv` (hand-written, frozen before any control or checker runs on it)

```
id          t0017a
source      tld-history            # tld-history | external | seeded
origin      https://github.com/TimoLassmann/tld fix c32e9c2 (bisected), parent 8a82377
licence     MIT
licence_sha256  <sha of the LICENSE copy in the snapshot>
author      extraction: <person or model+session>, 2026-12-..
fixed_date  2026-11-22
csv_row     17
split       dev                    # dev | heldout
pre         tld-8a82377            # snapshot id
fix         fix.patch
witness     witness.c
cause       input domain edge      # CSV class, for reporting
kind        wrong-status           # one or more, closed list (4.4), for matching
kind        input-validation
contract    implied                # documented | implied | choice
platform    any                    # any | linux | linux-32
threads     no                     # yes -> TSan control applies
expected    The sample variance function reports success with NaN for n < 2; it must fail.
imitates    -                      # seeded only: the real bug it imitates
```

`id`s are neutral (`t` tld, `x` external, `s` seeded, then a number) and say nothing about
the bug.

### 4.2 `cases/<id>/window.tsv` (generated once by `window.py` from fix.patch, then committed and reviewed)

```
file    src/stats/basic.c
window  118 141 tld_sample_variance    # first line, last line, enclosing definition
```

### 4.3 `cases/<id>/controls.tsv` (generated by `controls.sh` + `score.py`, committed)

```
tools   clang 21.0.0 (clang-2100.4.1.1); llvm 23.1.6; gcc 16.2.0; macOS 27.2 arm64
control clang-W       miss
control gcc-W         miss
control gcc-An        miss
control clang-An      miss
control tidy          miss
control asan-tests    miss       # sanitizers on the project's own tests
control ubx-tests     miss
control oom-tests     miss       # allocation-failure injection over the project's tests
control tsan-tests    n/a        # threads no
control asan-witness  miss       # upper bound: sanitizer given the triggering input
control ubx-witness   hit 9      # line of the report's first in-project frame
verdict control-missed           # caught | control-missed ; plus silent if *-witness also miss
```

Together, `case.tsv`, `window.tsv` and `controls.tsv` form the manifest the task asks for.
The `controls.tsv` values are measured. The scorer refuses to use a `controls.tsv` whose
`tools` line differs from the tool versions on the machine, or that is older than the
case's files.

### 4.4 `kinds.tsv`: the closed list of observable kinds

Each kind is defined by CWE ids, a known taxonomy, so the list is not made up for this
benchmark. gcc -fanalyzer prints CWE ids itself. For the other tools, `classmap.tsv` maps
each check name or warning flag to one kind; it is written once and reviewed.

| kind | CWE | example from tld |
|---|---|---|
| mem-lifetime | 416, 415, 590, 761, 401 | self-append use after free (2), double free (8) |
| mem-bounds | 787, 125, 131 | 5th match into a 4-slot array (6), sizeof(T*) (3) |
| unchecked-result | 252, 476, 690 | unchecked allocations (30) |
| int-overflow | 190, 191, 681 | int length past 1 GB (1), 32-bit wrap (9) |
| div-zero | 369 | KDE bandwidth 0 (16) |
| race | 362 | search writes into the tree (20) |
| wrong-status | 393, 390, 754 | builders report success on failure (7, 26), OOM reported as "not JSON" (38) |
| input-validation | 20, 1284 | n <= 0 or NaN weights accepted (12), RFC 8259 grammar (22) |
| wrong-value | 682, 697, 1339, 330, 116 | modulo bias (11), comparator (19), escaping (24), dirname (31) |
| side-effect | (none; defined here) | errno changed by logging (34) |
| build | (none; defined here) | realpath under -std=c11 (37), `error()` clash (35) |

A case may list more than one kind when the defect shows in more than one way (AUC with
NaN and OK is both wrong-status and input-validation). Kinds are frozen in `case.tsv`
before any tool runs on the case; the git history of `case.tsv` shows that they were.

### 4.5 Bench-level files

- `snapshots/<snap>/snapshot.tsv`: source (`git <commit>` or `vendored`), `role`
  (positive | negative), library files, include dirs, flags, libs, project tests,
  licence and its SHA-256.
- `presence.tsv` (generated): snapshot x case -> present | absent | unknown.
- `adjudications.tsv` (hand-written): finding hash, verdict (fp | real-bug ->
  new case id | duplicate-of), reason, who, date.
- `exposure.tsv` (hand-written): cases the checker has used as a worked example, pattern
  card or prompt text (the vision's example is bug 17). These cases are reported
  separately and left out of the dev recall.
- `excluded.tsv`: candidates from source (b) that were not taken, with the reason.
- `ledger.tsv`: one line per held-out evaluation (section 8).

### 4.6 The findings interface (what every producer writes)

```
producer  run  snapshot  file  line  kind  witness  message
```

- `witness` is a path to a C program or `-`. Its contract is the same as the truth
  witnesses: it builds against the snapshot's library, exits 0 when the behaviour is
  correct, and exits non-zero or trips a sanitizer when it is not. Only the exit status is
  read, never the printed text, so the benchmark does not depend on the checker's
  TLDCHECK strings.
- The producer is given a materialised copy of the snapshot in a temporary directory
  outside `checker/bench/`. It never sees `cases/`, witnesses, windows or other snapshots.

## 5. Controls: the baseline pipeline

`controls.sh <snapshot>` runs every tool on the materialised tree. `normalise.py` turns
each tool's raw output into findings rows (`producer = control id`). Controls are then
scored exactly like the checker. The tool set and flags are the ones measured in 02, with
three changes that 02 showed are needed:

| id | what | change from 02 |
|---|---|---|
| clang-W, gcc-W | curated warning sets of 02 (gcc at -O2) | - |
| gcc-An | gcc -fanalyzer | - |
| clang-An | clang --analyze | add `-Xanalyzer -analyzer-opt-analyze-headers` (otherwise 0 findings in a single header) and `-analyzer-checker=security.ArrayBound` |
| tidy | clang-tidy bugprone-*, cert-*, clang-analyzer-* | add `-header-filter` for the snapshot's own headers |
| asan-tests, ubx-tests, tsan-tests | sanitizer builds of the project's **own tests at that snapshot** | new: this is the realistic runtime baseline |
| oom-tests | the project's own tests under ASan with allocation `k` failing, for k = 1, 2, ... until a run makes no more allocations than k | new: `oomshim.h` force-included with `-include`, redefines malloc/calloc/realloc/strdup; no interposer, so it is portable and works together with ASan. Without it the checker would be credited for the 7 CSV rows that tld's OOM test found |
| asan-witness, ubx-witness, tsan-witness | sanitizers on the case's truth witness | upper bound: "the tool would catch it if someone wrote the input" |

scan-build is dropped: 02 found it identical to clang-An on all 27 files. -Weverything
is dropped: nobody runs it as a gate (403 warnings on clean tld.h); it was only a noise
reference in 02.

Runtime findings take their location from the first stack frame that lies in a file of
the snapshot. Their kind comes from the report type (heap-use-after-free -> mem-lifetime,
"division by zero" -> div-zero, and so on, in `classmap.tsv`). Timeouts are recorded as
`timeout`, not as `miss`. The time limit is a resource limit, recorded with the results.

**Subsets the checker is scored on.**

- **caught**: some control in the static or `*-tests` columns matches the case.
- **control-missed**: no static control and no `*-tests` control matches. **The checker's
  headline recall is computed on this subset.** It is deliberately conservative: a noisy
  warning that happens to land in the right function with a fitting kind takes the case
  away from the checker. The noise of that control then shows in its own precision row.
- **silent**: control-missed, and the `*-witness` controls miss too. This is the set where
  only a test that knows the expected behaviour helps. It is reported as a subset.

The full case x control table is always published, alongside each control's own recall,
precision and FP per KLOC. That table also tells the user which tools are worth running
in CI, whether or not the checker is built.

Gaps recorded, not filled: cppcheck, infer, cbmc, frama-c, MSan and glibc/32-bit
builds (a Linux container), and libFuzzer as a control column. Each would be one more
column with no other change to the design.

## 6. Matching a finding to ground truth

### 6.1 The rule

A finding f on snapshot S matches case c when c is present in S and:

- **Rule A, for a finding with a witness.** The witness fails on S, passes on
  S + fix.patch(c), and fails again on S (A-B-A). The second run on S shows that the
  outcome depends on the code version and not on chance. The witness must compile against
  both.
- **Rule B, for a finding without a witness.** `file` equals a window file of c,
  `line` lies inside one of c's windows, and `kind` is one of c's kinds.

One case can be matched by several findings: the first counts for recall, and the rest
are counted as duplicates. If c's presence in S is unknown, findings in c's window are set
aside: they count neither as true nor as false positives, and their number is reported.

### 6.2 Windows, and why no ± N

For every hunk of fix.patch, take the changed lines on the pre side (for a pure insertion,
the line it is inserted after). The window is the line range of the smallest definition
that encloses them in the pre file: a function definition or a macro `#define`. Function
ranges come from `clang -Xclang -ast-dump=json`, which is exact and already installed;
critique section 0 explains why universal-ctags is not used. A hunk at file scope (a
declaration, a build-related line) is its own window. The union over hunks is the case's
window.

Justification:

- A fix that adds a missing check, the most common shape among silent bugs (n < 2,
  NaN weights, empty tree), has no buggy line on the pre side. A line-exact rule could not
  be met by any honest report, and a `± N lines` rule would need a tuned N.
- The function is the unit in which the checker reasons ("what f should do"), in which
  static tools report, and in which the fix was made. The window follows from the fix diff
  and the parse tree, so there is nothing to tune.
- The cost is leniency in long functions. The kind condition limits it, and the scorer
  reports window lengths so a reader can judge it. Rule A, the stronger rule, does not use
  windows at all.

### 6.3 Why the kind, and not the CSV class, is matched

Tools report what they observe, not root causes. In 02 the same use-after-free report
came from an aliasing bug (b03), an error-path bug (b08) and an input-edge bug (b14).
Matching on the CSV class would refuse correct tool hits, or would need a hand mapping
from symptom to cause for every finding. The kind is matched; the cause is kept for
reporting by class. Rule A needs neither: a witness that the minimal patch turns from
failing to passing is about this defect, whatever label the producer gave it.

## 7. Metrics

All metrics are computed by `score.py` from findings, truth and adjudications alone. The
scorer is a pure function: the same inputs always give the same table.

| metric | definition | interval |
|---|---|---|
| recall (headline) | matched cases / cases in **control-missed**, real cases, per split | Wilson 95% |
| recall, other subsets | the same on silent, caught, all; with and without `contract choice`; tld vs external vs seeded; by `cause` (counts only, since n per class is small) | Wilson 95% |
| precision | findings matching a case / all findings, on positive and negative snapshots. Unmatched findings count as false positives until adjudicated; adjudicated real bugs become cases and are counted as matches | Wilson 95% |
| FP per KLOC | unmatched, unadjudicated findings on `role negative` snapshots / KLOC of those snapshots. KLOC = non-blank lines of the library files, each distinct file content counted once | exact Poisson 95% |
| paired FP rate | cases with a finding that matches by rule B on post(c) / cases scored | Wilson 95% |
| duplicates | matched findings / matched cases | - |
| set aside | findings in windows of cases with unknown presence | count |
| cost | wall time, model calls, tokens per run and per matched case | - |

**Repeat-run variance** (any producer that is not deterministic). Run R times with the
cache off. R is set by the budget and reported with every result; it is not tuned. Report:

- mean recall with its minimum and maximum over runs;
- pass@R, the cases matched in at least one run (from the Codex paper);
- pass^R, the cases matched in every run (from tau-bench);
- the number of cases whose outcome differs between runs;
- FP per KLOC as mean, minimum and maximum.

A result from a model-based checker names the model digest, the server version and the
cache file, or it cannot be reproduced (critique C9).

**Comparing two producers** on the same cases, for example checker v2 against v1, or the
checker against an agent audit: McNemar's exact test on the discordant cases. Paired
cases give more power than comparing two recall intervals.

Nothing here has a pass bar. The bars belong in the checker's plan and should be set
against these intervals.

## 8. Contamination and the held-out split

### Why tld's own history cannot be held out

The 39 bugs are public (since 22 Nov). Their fixes are in the git history of the repo
where the checker will be developed. The user and the coding agents know them. The vision
already uses bug 17 as the worked example, and its claim kinds were derived from the
fixes. So **tld-history cases are dev only**. They are the right material to develop
against and the wrong material to report a final number on.

### The held-out set

- Contents: external real bugs (b), a fresh batch of seeded cases (c) and near-miss
  negatives, and clean external snapshots (d).
- Written separately: by a person or session that is given only this format, the list of
  kinds and the licence rules. They never see the checker's source, prompts, pattern cards
  or dev results. The checker's developers (people and agents) never see held-out content.
- Stored where agents cannot read it: an archive encrypted with
  `openssl enc -aes-256-cbc -pbkdf2` (already on macOS, nothing to install), kept outside
  the tld tree and never pushed to the public tld repo. Only the user holds the key. The
  repo keeps only `heldout.sha256` and `ledger.tsv`. Leaving the files in another folder
  would not be enough, because an agent with file-system access can read anything in
  plaintext on the machine.
- Evaluated only through `heldout.sh`, run by the user. It decrypts into a temporary
  directory, runs the producer on each snapshot, scores, prints **aggregate metrics only**
  (no per-case rows, which would leak content), appends one line to `ledger.tsv` (date,
  checker commit, model digests, the metrics) and deletes the temporary directory.
- Leak check before scoring: `heldout.sh` greps the checker's tree (source, cards, prompt
  templates, cache) for the held-out canary GUID and for held-out identifiers (function
  names, file hashes). If anything is found, it refuses to report.
- Canary strings (BIG-bench practice): every bench file carries a GUID line. Dev and
  held-out have different GUIDs, so text that leaked into prompts, or into a future
  model's training data, can be detected.
- Spending: the number of held-out evaluations is reported with every held-out number.
  If a held-out result leads to a change in the checker, the next reported number needs a
  fresh held-out batch, and the spent batch moves to dev. This is the simple, logged form
  of the reusable-holdout concern (Dwork et al. 2015). If anyone opens a held-out case to
  debug it, that case moves to dev.
- Time: every case records `fixed_date`; every model-based run records the model's
  training cutoff. Recall is reported separately for cases fixed after the cutoff (the
  LiveCodeBench practice). External cases should be taken from recent fixes where possible.

Dev rules: anything in dev may be read, used for prompts and turned into pattern cards.
Cases used that way go into `exposure.tsv` and leave the dev recall.

## 9. Size

**Credible target, for reporting numbers outside the project:**

- held-out: **100 control-missed real positives**, plus their paired post sides;
- **50 KLOC of clean code** across `role negative` snapshots;
- dev of a similar size, which tld history plus external and seeded cases can reach.

The basis is the interval width the user accepts, not a magic count. Wilson 95%
half-widths (computed):

| positives n | p = 0.3 | p = 0.5 |
|---|---|---|
| 20 | 0.19 | 0.20 |
| 38 (all of tld) | 0.14 | 0.15 |
| 50 | 0.12 | 0.13 |
| 100 | 0.09 | 0.10 |
| 200 | 0.06 | 0.07 |

At n = 100 a recall of 30% and one of 50% have intervals that do not overlap
([0.22, 0.40] against [0.40, 0.60]). At tld's 25 or so control-missed defects they overlap
widely. For false positives: 10 FPs in 10 KLOC gives [0.48, 1.84] per KLOC; 50 in 50 KLOC
gives [0.74, 1.32].

Effort: control-missed was about 25 of 38 in tld. Reaching 100 control-missed held-out
positives therefore means roughly 150 real external defects, each needing a minimised
patch, a witness and a reviewed kind, from 10 to 15 projects. That is the main cost of the
benchmark. If fewer are found, the interval is reported as it is, with no extrapolation.

**Minimal first version (v0), dev only, numbers not for external claims:**

1. tld history: map every CSV row to its fix commit with `git bisect run` and a witness,
   cut minimal patches, generate windows. Expect about 38 cases on about a dozen
   snapshots, most of them on 8a82377 (5.9 KLOC).
2. `controls.sh`, `normalise.py` and `score.py` re-run 02's tool set on the real
   snapshots (not the reproducers), plus the project's tests at each snapshot and the OOM
   shim. Output: the measured case x control table and the control-missed list.
3. Negatives: tld at HEAD (11.6k lines tld.h, 10.5k non-blank, plus tld_doc.h) as the
   only clean snapshot, and the paired post sides.
4. Seeded: the 27 probes from 02, converted (markers stripped, renamed, given good
   versions and a normal-use test), tagged `author model`. They are reported separately.
5. No held-out. The first held-out batch is written after v0, by a separate session.

v0 is done when every tld case has a witness that passes the FAIL_TO_PASS check, every
control column is filled with a measured value, and `score.py` reproduces the table from
the committed files.

## 10. Directory layout and scripts

```
checker/bench/
  README.md               how to run; the rules of sections 6 and 8, short
  CANARY                  dev canary GUID
  kinds.tsv               closed list of kinds with CWE ids
  classmap.tsv            tool check id or sanitizer report type -> kind
  presence.tsv            generated: snapshot x case -> present/absent/unknown
  adjudications.tsv       hand: decisions on unmatched findings
  exposure.tsv            hand: dev cases used inside the checker
  excluded.tsv            hand: candidates of source (b) not taken, with reasons
  ledger.tsv              held-out evaluations, appended by heldout.sh
  heldout.sha256          hash of the encrypted held-out archive
  snapshots/<snap>/       snapshot.tsv; vendored src/, tests/ and LICENSE (external, seeded);
                          tld snapshots hold only snapshot.tsv (git commit)
  cases/<id>/             case.tsv, window.tsv, controls.tsv, fix.patch, witness.c
  scripts/
    materialise.sh        snapshot [+ fix.patch] -> temp tree (git archive or copy)
    witness.sh            build + run one witness on one tree; exit status only
    presence.sh           every witness x every snapshot -> presence.tsv
    bisect.sh             git bisect run wrapper for tld cases
    controls.sh           all control tools on one snapshot -> raw output
    oomshim.h             allocation-failure injection, force-included
    window.py             fix.patch + clang AST -> window.tsv
    normalise.py          raw tool output -> findings rows
    score.py              findings + truth + adjudications -> tables, controls.tsv
    heldout.sh            decrypt, run, score aggregate, ledger, delete
  results/                one directory per run: findings/*.tsv, tables (dev runs only)
```

Nothing goes in the repo root or in tld's `tests/`.

**Language: POSIX sh and `uv run python -I` (stdlib only).**

- Shell for the runners: they only call compilers, sanitizers and git, and a list of
  commands is what a shell script is. 02's `run.sh` already does this.
- Python for windows, normalising and scoring: these parse clang's JSON AST and compiler
  diagnostics with regular expressions, join tables and compute Wilson and Poisson
  intervals. That is about 300 lines of stdlib Python with no build step and no
  dependencies. In awk it would be fragile; in C it would be several times longer.
- Not C on tld.h: the benchmark measures a checker built on tld, and is scored on tld's
  own code. A scorer that shares that library could share its bugs. The measuring
  instrument should be independent of what it measures.
- Neither script calls a model, so the benchmark is deterministic given the tool versions.

## 11. Questions for the user that change the benchmark

1. Do `contract choice` cases count in the headline recall? (The design reports both.)
2. Is the bar "beat the control tools" only, or also "beat a coding-agent audit"? If the
   second, an agent-audit producer is run on the same snapshots. The interface already
   allows it.
3. May the tld_ai rows (8, 9, 38, 39) stay in dev? They need snapshots after 7d28e45 and
   the mock Ollama server for their witnesses.
4. Is a Linux container allowed for the linux and linux-32 cases (rows 9, 35, 37) and for
   MSan, or do those stay "not run"?
5. Which external projects, and is Apache-2.0 acceptable? This affects how quickly the
   held-out target can be reached.
6. Who writes the held-out set: you, or a separate agent session that you run without
   access to the checker tree?
7. Is Juliet's licence acceptable for vendoring good/bad pairs as negatives?

## 12. What the benchmark does not do

It sets no pass bars. It does not choose the checker's architecture, prompts or models.
It does not run fuzzers (that is a possible later control column). It does not judge
whether recommending tld is right; that is a separate measure on an outside project,
judged by acceptance, as in the vision, and outside this benchmark.

## Sources for the known systems adapted

From memory, not re-checked online in this step:

- Defects4J (Just, Jalali, Ernst, ISSTA 2014): buggy and fixed pairs, minimised patches,
  triggering tests.
- SWE-bench (Jimenez et al., ICLR 2024): FAIL_TO_PASS witness rule.
- OWASP Benchmark project: paired true- and false-positive test cases.
- NIST SARD Juliet C/C++: bad/good pairs labelled by CWE.
- BIG-bench (Srivastava et al., 2022): canary strings.
- LiveCodeBench (Jain et al., 2024): time-segmented contamination control.
- Dwork, Feldman, Hardt, Pitassi, Reingold and Roth, "The reusable holdout", Science
  349(6248), 2015: adaptive reuse of a held-out set.
- Chen et al. 2021 (Codex, pass@k) and Yao et al. 2024 (tau-bench, pass^k).
