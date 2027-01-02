# tests

| Folder         | ctest names                         | What                                                        |
|----------------|-------------------------------------|-------------------------------------------------------------|
| `unit/`        | `unit-<module>`, `unit-doc`, `tpool-bench-smoke` | one program per library module (`unit_<module>.c`; `unit-tpool` also holds the thread pool benchmark, run tiny by `tpool-bench-smoke`); `unit-doc` checks `tld_doc.h`: its corpus against `docs/tld.md` and `tld.h`, the search on fixed questions, the answer text and its byte budget, edge cases (built from the single headers) |
| `regression/`  | `regress-<name>`                    | tests written when a bug was fixed (`regress_<name>.c`)     |
| `integration/` | `int-kde`, `int-noise`, `single-header`, `single-header-strict`, `single-header-doc`, `single-header-doc-strict` | several modules together; the single-header `./tld.h` built in two translation units and in strict C11; a program using the single headers `tld_doc.h` and `tld.h` in two translation units, run and built in strict C11; `tld-ask-run` runs `examples/tld_ask.c` once |
| `ai/`          | `ai-*`                              | the `ai_` calls of `tld.h` against `ai/mock_ollama.py`, driven by `ai/run.sh`; never contacts a real Ollama. `ai-stream` checks replies delivered while the model writes them (see below). `ai-backend-local` checks models answered by a function of the program (`ai_backend`), tokens, cost and totals, without a server, and `ai-backend` has them beside the mock. One program is not a test and only runs by hand: `ai-live-max-len [MODEL ...]` sends six short requests per model to a real server, with the limit in the prompt and hidden from it, and counts how often the server enforces `maxLength` (`ai_field.max_len`, a workaround to review now and then) |
| `cloud/`       | `cloud-*`, `single-header-cloud*`, `oom-cloud` (as `cloud-oom`) | `tld_cloud.h`, built only with libcurl. `cloud-local` runs `cloud/cloud.c` without a server: prices, server-sent events cut at every byte, requests, replies, errors, keys. The others run through `cloud/run.sh GROUP BIN_DIR` against `cloud/mock_anthropic.py`, a strict **mock** of the Messages API: text, structs, conversations, streams, HTTP failures (`cloud-mock`), replay without a key (`cloud-cache`), a search for the key in every output, file and argument list (`cloud-secret`), certificates (`cloud-tls`, needs `openssl`), `examples/cloud.c`, threads, also under ThreadSanitizer; batches (`cloud/batch.h`): collected by new processes, results of every kind in another order, `examples/batch.c` (`cloud-batch`), interrupted submissions and a program killed at each write and request (`cloud-batch-crash`), several threads and processes (`cloud-batch-threads`). `cloud/strict.py` first checks that the mock refuses what the API is documented to refuse. `cloud/claude_real_api_test.c` (`build/tests/claude-real-api-test`) asks the **real** Claude API, by hand, with a real key and at a cost of cents; ctest only runs it against the mock (`cloud-real-api-on-mock`). In ctest every key is a fake and every address is on this machine. `cloud-layers` greps the code for names of a provider outside its layer. Not run under MemorySanitizer, which cannot see into libcurl |
| `doc/`         | `doc-eval`, `doc-eval-unknown-name` | `tld_doc.h` on the evaluation set `doc/questions.tsv` (`doc/eval.c`): prints top 1, top 3, top 8, shown and MRR for the covered and partial questions and, for the off questions, how many answers name a word not in the manuals (`-v`: every question); fails on a miss the set does not mark as known, and (`doc-eval-unknown-name`, on `doc/unknown_name.tsv`) on an expected name that is not in the corpus |
| `oom/`         | `oom-tld`, `ai-oom`                 | every allocation of each scenario fails in turn; a leak, a crash or a failure reported as success fails the test (`oom-tld -h`, with a `tld_doc.h` scenario `doc`; `ai-oom` runs `oom-ai` through `ai/run.sh oom`) |
| `null/`        | `null-args`, `null-args-doc`, `null-args-covered` | every public function with NULL in each pointer argument, each call in a child process: the failure value and an ERROR line, or a normal return where NULL is allowed (`null-args -h`); `null-args-doc` is the same program for every `tld_doc.h` function (built with `TLD_NULL_DOC`); `covered.sh` fails when a function has no case |
| `names/`       | `names`                             | every symbol, macro and documented name of `tld.h` is `tld_`/`TLD_` (internals `tld__`/`TLD__`) or, in the ai module, `ai_`/`AI_` (internals `ai__`/`AI__`), no public macro returns, jumps or exits, and what `tld_doc.h` adds is `tld_doc_`/`TLD_DOC_` (internals `tld__doc_`/`TLD__DOC_`), what `tld_cloud.h` adds `ai_cloud_`/`ai_price`/`ai_batch`/`TLD_CLOUD_`; `clash.c`, a program reusing common names after the implementation, compiles (`names/check.sh CC SRC_DIR`) |
| `misuse/`      | `misuse-rejected`                   | the compiler rejects the mistakes the headers are designed to catch (`err_*.c`, `warn_*.c`); `ok_usage.c` compiles cleanly |
| `docs/`        | `doc-examples`, `doc-examples-cloud`, `doc-examples-doc`, `docs-unchanged` | every code example in the doc comments of the headers compiles and runs without failing: `tlddoc --examples` writes each as its own program, `docs/examples.sh` builds and runs them. The `ai_` examples run against `ai/mock_ollama.py`, a **mock** server with canned answers: this checks the C, not what a real model answers; those of `tld_cloud.h` have the mock provider of `cloud/` too. `docs-unchanged` (`docs/unchanged.sh`) runs `tlddoc` on a copy of the three headers in the build tree: a second run reports all five outputs unchanged and touches no file; after an edited doc comment the outputs that hold it are rewritten (`tld_doc.h` keeping its mode), and no temporary file is left, also when a manual cannot be written |
| `migrate/`     | `migrate`                           | `tools/migrate.py` turns `old.c` (code for the old tld) into `expected.c`, changes nothing on a second run, and flags what needs a hand edit |
| `fuzz/`        | `fuzz-compile-*` (`fuzz-json`, `fuzz-template`, `fuzz-ai`, `fuzz-http`, `fuzz-stream`, `fuzz-cloud` programs) | libFuzzer targets for JSON, templates and the replies the ai module reads, whole and streamed, and what `tld_cloud.h` reads from a provider (with libcurl), built with clang and `-DTLD_FUZZ=ON`, run by `fuzz/run.sh SECONDS BUILD_DIR` from the seeds in `fuzz/seeds/`; ctest's `fuzz-compile-<target>` compiles each source with the build's compiler (no libFuzzer), so a change to an internal function a target calls fails locally, not only in CI |

`test.h` is the small command-line helper every test program uses (not part of the
library). It also holds the checks the tests jump with, `TEST_RUN`, `TEST_ASSERT` and
`TEST_FAIL` (each ends in `goto ERROR`), since `tld.h` itself has no macro that jumps. `CMakeLists.txt` builds all programs into `build/tests/`; `ai.cmake` holds the
tests of the ai module. `docs-current`, `docs-unchanged` and the `doc-examples*` tests are defined in
`tools/CMakeLists.txt`.

## Running

```sh
cmake -S . -B build && cmake --build build -j
ctest --test-dir build                         # everything
ctest --test-dir build -R '^unit-'             # one group (regex on the test name)
ctest --test-dir build -R regress-json --output-on-failure
```

Every program in `unit/`, `regression/` and `integration/` runs its checks when given no
arguments (that is what ctest does) and is quiet unless something fails. By hand:

```sh
build/tests/unit-sort -h        # usage: what it checks and which arguments it takes
build/tests/unit-sort -v        # the checks, with sections, inputs, results and passes
build/tests/unit-sort -vv       # also debug detail
build/tests/unit-sort -- 5 -3 9 # the module on your own input (results on stdout;
                                # -- before negative numbers)
```

`-v` sets `TLD_VERBOSE=1`, `-vv` sets 2; without either, `TLD_VERBOSE` from the
environment is used, and if that is unset the program runs with `TLD_VERBOSE=0` (only
errors). Regression tests take the names of the sub-checks to run (`-h` lists them).
The `ai/` programs take the mode arguments `run.sh` gives them; they also accept `-h`/`-v`.

Checks that make the library fail on purpose put the calls between `test_expect_errors()`
and `test_expect_errors_end()` (`test.h`): the library's `ERROR` lines are hidden, `-v`
prints how many (`expected  16 ERROR lines hidden`), `-vv` shows them. Anything else
written meanwhile is still printed, and when the program exits or a sanitizer stops it
inside such a block, everything captured is printed.

## Before a push

```sh
sh tests/ci/local.sh            # every CI job: Linux in containers, and this machine
sh tests/ci/local.sh tsan gcc   # some of them (-h: the list)
```

`ci/job.sh` holds the commands of each CI job, and both the workflows and `ci/local.sh` run
them from there. The local run uses the same Linux releases as GitHub's runners, on this
machine's processor; `ci/Containerfile` is the image, built on the first run (needs podman or
docker). The suite on a Mac alone is not enough: ThreadSanitizer on macOS does not see
the buffers of `send` and `recv`, and reported nothing where Linux found two data races.

## Streamed replies

`ai-stream` (`ai/stream.c`) checks `ai_opts.on_text` and the `emit` of `ai_config.send`. The
rules it tests, R1 to R14, are listed at its top, and each check prints the one it is about.
It brings its own server, which plays scripts: parts of a reply and, between them, "wait
until the program has got N pieces" or "wait until the client hangs up". So "a piece comes at
once" is tested by a server that provably holds the rest back, not by sleeping. Replies are
cut at every byte by a `recv` of the test that `tld.h` calls in place of the system's; a
client that reads in another way fails a check that says so.

```sh
build/tests/ai-stream -h            # the groups
build/tests/ai-stream cancel cache  # some of them
build/tests/ai-stream limit         # a reply over the size limit, 512 MB (ctest: ai-stream-limit)
```

Each group is a process of its own with a time limit, so a crash or a hang fails that group
only. The time a large reply may take is measured on the spot, from the same text without
streaming, so it holds on a slow machine and under a sanitizer. `split` opens about two
thousand connections: after several runs in a row a system can be out of ports for half a
minute, which shows as `AI_ENOSERVER`.

The other tests of streaming: `ai-streamed` (`ai/run.sh streamed`) has the tool conversation
of `ai-toolcalls` with and without `on_text` against the mock and compares requests and
caches; `ai-tsan` runs `ai-stream` with ThreadSanitizer; `ai-oom` has the scenarios
`stream*`; `fuzz-stream` sends any bytes as the reply, whole and cut, and compares the two.

## The thread pool on a big machine

`unit-tpool` holds the thread pool's checks and its benchmark (`unit-tpool -h`,
`unit-tpool list`). ctest runs every check at CI size on fixed small pools (4 workers, the
fork-join and parallel-for checks also on 2, whatever the machine): a few seconds, most of
it the waits of the time-limit checks, which count whole seconds. `tpool-bench-smoke` runs
the benchmark tiny (`bench 1,2 0.05`) so that it keeps working. Each check is "existing"
(behaviour today's pool has, which must not change) or "new" (a clause of the groups
specification: the changed calls C2 to C5, groups G1 to G8, the parallel for F1 to F4).
When more than one check runs, each runs in a child process of its own, so a crash, a
hang or a sanitizer report fails that check and the others still run. A hang is a
failure: after 30 s x SCALE (at least 30 s) the program names the check, or the benchmark
workload, and what the check was waiting for when it says, and exits. Several checks rely
on this: a pool that breaks the rule they test leaves them waiting.

On a big machine the same program takes a worker count and a size factor SCALE (every
size times SCALE; the 1000-deep chain of `tree-chain` stays 1000 deep and is repeated
instead):

```sh
build/tests/unit-tpool check 192 20                       # every check on 192 workers, 20x sizes
build/tests/unit-tpool check 192 50 tree-wide for-nested  # some checks, bigger
build/tests/unit-tpool bench sweep 20 > tpool.tsv         # 1, 2, 4, ..., 128 and 192 workers
build/tests/unit-tpool bench 1,96,192 100 tree for-uneven # some workloads, bigger
```

The benchmark prints one TSV row per workload and thread count on stdout, after `#` lines
with the tld version, the date, the host and system, the online CPUs, the compiler and
whether the build is optimised (benchmark a Release build). Every workload checks its
checksum against the serial computation, so a benchmark run is also a correctness run: a
mismatch prints a FAIL row and the exit status is 1. threads=1 is that serial computation
(a pool has at least 2 workers); speedup is against it. `csw_per_job` is the process's
context switches per job: on `ping` and `flat-empty` it shows how many workers one add
wakes. At SCALE 1 a point takes 0.1 to 1 s on one thread and a sweep on a laptop under a
minute; SCALE 10 to 100 suits a machine with 100 or more cores.
