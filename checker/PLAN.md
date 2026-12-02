# tldcheck (light): plan

## What it is

A small C program, built on tld.h. It adds to the tools a project already runs (compiler
warnings, analysers, sanitizers, its own tests) and repeats none of them. It reads the
project's C code and reports **silent bugs**: functions that return a wrong value or
status without crashing, which those tools cannot see.

- **Scope:** every function in the C files the project compiles, taken from
  `compile_commands.json`. No file or function lists from the user.
- **Two model tiers:**
  1. **Screen.** The decision model asks a few yes/no questions of every function and
     returns a calibrated probability per question.
  2. **Explain.** The LLM looks only at the (function, question) pairs the screen flags.
     It states the suspected bug, the input that shows it, the expected and actual result,
     and a small C test the user can add to their own suite. If the LLM finds nothing,
     the pair is dropped.
- **tld recommendation:** for a flagged function, the BM25 search of the tld manual
  (`tld_doc_ask`, no model) supplies matching entries to the explain prompt. The LLM may
  name the tld call that already does the job correctly.
- **It runs nothing:** no compiler, no sanitizer, no test run. Suggested tests are text.
  The user's own build and test run them.
- **Disk:** writes only to `--out DIR`: the report, the AI cache, one `.c` file per
  suggested test. No temp files.

## Modules (plain C, about 1,500 lines in total)

| module | job | model |
|---|---|---|
| `project` | read `compile_commands.json`, list the C files | no |
| `split` | cut each file into functions (top-level brace matching after a parameter list; doc comment above) | no |
| `screen` | for each function × question, one `ai_yesno` call | decider |
| `explain` | for each flagged pair, one `ai_fill` call into a struct (problem, input, expected, actual, test.c, tld call or none) | LLM |
| `report` | `report.md` + `findings.tsv`, in screen-probability order | no |
| `main` | `tldcheck --out DIR [--project compile_commands.json]` | |

**Screen questions.** One per silent bug class in the benchmark: domain edge, statistical
property, standard conformance, argument overlap, error status, side effect. The number of
questions is whatever the benchmark shows is needed, more if they add recall and fewer if
some add nothing.

**Flag rule.** The decider's own decision (yes more likely than no). It is a calibrated
model, so this is not a tuned threshold. The decider is also measured as an ordering
(AUC), so the report can be read top-down.

## Measurement (on `checker/bench`, which stays)

The bench scores tldcheck. tldcheck itself never runs code.

1. **Screen recall:** the share of gap-real buggy functions flagged, and the share of all
   functions flagged (that is, the LLM workload). Also the AUC of the screen probability
   for buggy against clean functions.
2. **End to end:** the bench builds each suggested test and runs it with the existing
   Rule A (fails on the bug, passes on the fix). This gives recall on gap-real (bar: 8 of
   23) and findings per real bug (bar: at most 2).
3. **Cost:** seconds per decider call, per LLM call, and per run on whole tld.

## Order of work

1. `project`, `split` and `screen`, with unit tests (a mock decider). Run the screen on
   the bench and report numbers 1 and 3. **Stop point:** if the screen does not separate
   buggy functions from clean ones, I report that before building more.
2. `explain` and `report`, with mock tests. Then one bench run end to end (number 2).
3. Tune nothing on the bench numbers. Report them with the bench caveats (small set, LLM
   selection, possible leakage).

## Measured facts this plan rests on

- `inkling-2-mini`, the local LLM, runs at about 60–80 tokens/s, but it always thinks.
  With `think: false` or `none` it produces hidden tokens until the cap and returns an
  empty answer. With `minimal` it takes about 36 s (2,200 tokens) per question. That is
  why it may only see flagged pairs.
- Decider speed is not yet measured; this is the first number of step 1.

## Not in v1

Compiling or running tests inside tldcheck, sanitizers, libclang, model-call lint, pattern
cards, decision store, triage of findings.
