# Changelog

## tld_cloud.h: Claude models (unreleased)

A new optional header. A program names a Claude model where it names a local one,
`AI_OPTS(.model = "anthropic/claude-opus-5-6")`, and uses both side by side. It needs libcurl;
`tld.h` and programs that do not include `tld_cloud.h` are as before.
[Manual](docs/tld_cloud.md), [design](docs/design/cloud.md).

### Added

- `ai_cloud_use("anthropic", NULL)`: text, images, `ai_fill` (the schema is enforced by the
  provider and the reply checked by `tld.h`), conversations with tools, `.on_text`, thinking,
  `TLD_AI_DB` and `ai_parallel` work with Claude models. Embeddings, decisions and options that
  Claude does not have (`.temperature`, `.seed`, `.num_ctx`, ...) are `AI_EARG`.
- The key comes from `ANTHROPIC_API_KEY` or from the command in `TLD_AI_KEY_CMD`; a key scoped to the
  organization also needs `ANTHROPIC_WORKSPACE_ID`.
  `ai_cloud_forget_keys()` overwrites the copies in memory.
- The cost of each call in `ai_last()->cost`, from a built-in table of list prices that
  `ai_price_set` changes. Prompts are kept in the provider's cache: in conversations by
  default, elsewhere with `.prompt_cache`.
- Batches at half the price: `ai_batch_open`, `ai_batch_text`, `ai_batch_fill`, `ai_batch_submit`,
  `ai_batch_collect`, `ai_batch_wait`, `ai_batch_get`, `ai_batch_get_fill`, `ai_batch_again`,
  `ai_batch_cancel`, `ai_batch_close`. A batch file keeps requests and answers, so a program can
  end and be run again, and an interrupted submission is looked up at the provider before
  anything is sent again. Answers go into `TLD_AI_DB` under the key of the ordinary call.
- `examples/cloud.c`, `examples/batch.c`, and the CMake library `tld-cloud`. Without libcurl 7.68 or later CMake
  leaves out the header's library, tests and examples, and says so.

### Tests

- `cloud-*`: `tests/cloud/cloud.c` against a strict mock of the Messages API
  (`tests/cloud/mock_anthropic.py`), which refuses what the documentation says the API refuses.
  No test contacts the provider. `cloud-layers` checks that only the provider's own layer
  names its fields and models. `fuzz-cloud`, `oom-cloud`, `cloud-tsan`, `single-header-cloud`,
  `doc-examples-cloud`.
- `cloud-batch`, `cloud-batch-crash`, `cloud-batch-threads` (`tests/cloud/batch.h`): a program run again
  in new processes, killed at each write and request, results in another order and of every kind.
  The mock counts the batches it makes: never two for one.
- `build/tests/claude-real-api-test [MODEL ...]` and `claude-real-api-test -b FILE` (by hand, with a real key, a few cents)
  ask the real Claude API: streaming, structs, tools with thinking, several calls at once, the prompt
  cache, costs, a batch.
  ctest runs it against the mock only.

## Models of a backend, beside the local ones (unreleased)

A program can have some of its models answered by a function of its own, chosen by the first
part of the model's name, while all others still go to the Ollama server. This is the part of
`tld.h` that paid cloud models need ([design](docs/design/cloud.md)); `tld.h` itself knows no
provider and needs no new library.

### Added

- `ai_backend(name, send, arg)`: the models `name/...` are answered by `send`, an `ai_send_fn`.
  It is asked before `ai_config.send`, and needs no Ollama server. Text, structs, conversations,
  streaming, the cache and threads work as with a local model. Process-wide `num_ctx` and
  `keep_alive` are not sent to it, and a request that failed is not made again.
- `ai_opts.prompt_cache`, at the end of the struct: how long a backend's provider should keep
  the prompt, `"5m"` (the default in a conversation), `"1h"` or `"off"` (the default elsewhere).
- `ai_info.cache_read_tokens`, `.cache_write_tokens` and `.cost` (dollars, unset when not
  known), at the end of the struct; 0 dollars for a replay from `TLD_AI_DB`.
- `ai_total()` and `ai_total_reset()`: requests, tokens and cost of the whole process, with the
  attempts that failed or did not fit.
- `AI_EAUTH`, `AI_ELIMIT`, `AI_EREFUSED` and `AI_ELENGTH`, at the end of the status codes. Only a
  backend causes them.

Request bodies, cache keys and entries, statuses and messages of calls to a server or to
`ai_config.send` are as before.

### Tests

- `ai-backend-local` and `ai-backend` (`tests/ai/backend.c`), and the scenarios `backend`,
  `backend_chat` and `ask` of `oom-ai`. The cache keys of ten requests to local models are fixed
  there to what they were before this change.

## Streaming replies (unreleased)

A program can show the text of a reply while the model writes it.

### Added

- `ai_opts.on_text` and `.on_text_arg`, at the end of the struct, and their type
  `ai_text_fn`. `ai_text_with` and `ai_chat_run` call it in the calling thread with each
  piece of the reply's text, and still return the whole text. `ai_fill`, decisions and
  embeddings ignore it, and so does `ai_defaults(.opts)`. Thinking and tool calls are not
  delivered.
- `AI_ECANCEL`, at the end of the status codes: `on_text` returned non-zero. The
  connection is closed, a conversation is as it was, and nothing is cached.

### Changed

- **`ai_send_fn` has two more arguments**, `ai_text_fn emit` and `void *emit_arg`, before
  `status`. A function for `ai_config.send` has to add them. `emit` is NULL unless the call
  streams; a function that ignores it has its reply delivered as one piece.
- With `.on_text`, the request to a server has `"stream": true` and the reply's lines are
  joined into the reply it would otherwise have been. A reply that ends without
  `"done": true`, or has an `"error"` line, is `AI_EHTTP`.
- `ai_chat_run` does not retry an attempt that delivered a piece.

Without `.on_text`, request bodies, statuses and messages are as before. Cache keys and
entries do not change, and streaming and other calls replay each other's entries.

### Tests

- `tests/ci/local.sh` runs the CI jobs before a push, the Linux ones in containers. The
  commands of a job are in `tests/ci/job.sh`, which the workflows run too.
- `ai-stream`: a test changed or freed a reply that its server could still be sending, a
  data race under ThreadSanitizer on Linux. The server now says when it is done.

## Connections are used again (unreleased)

The `ai_` calls keep their HTTP connections open instead of opening one per request, so
many quick requests no longer leave thousands of closed connections that use up the ports.

### Changed

- A request goes out with `Connection: keep-alive`, and after a complete reply its
  connection waits for the next request to the same host. A connection carries one request
  at a time, so threads that call at once have one each. One idle for more than 5 s is not
  used again, all are closed at exit, and a child process opens its own.
- A server may close an idle connection at any moment. When a reused connection fails
  before any byte of the reply has arrived, the request is sent once more on a new one,
  within the same timeout. If the server is gone, the status is then `AI_ENOSERVER`.
  Nothing else is retried.
- The end of a chunked reply is found by reading its chunks, also when trailers follow, and
  a malformed chunk fails at once rather than when the server closes the connection.

Request bodies, cache keys, timeouts and error texts are as before.

## Requests answered by the program (unreleased)

A program can answer the requests of the `ai_` calls itself, for example with a model it
runs in process, instead of sending them to an Ollama server.

### Added

- `ai_config.send`, an `ai_send_fn`, and `ai_config.send_arg`, at the end of the struct.
  When `.send` is set, the function gets the method, path and JSON body that would be sent
  by HTTP and returns a status and the JSON reply. No socket is opened, `GET /api/version`
  is not asked, and `TLD_AI_HOST` does not matter, even one that is `https://`. There is no
  environment variable for it; `ai_defaults(NULL)` goes back to the server.
- The comment of `ai_send_fn` gives the four requests the function has to answer
  (`GET /api/tags`, `POST /api/chat`, `POST /api/embed`, `POST /v1/systemone`), each with a
  minimal request and reply, and its rules (thread-safe, no `ai_` calls, keeps to the
  timeout itself).
- `GET /api/tags` is asked before every request and its digests are not stored, so those of
  a server and of different functions never mix. The cache works as with a server.
- `ai_last()->host` is `"in-process"` for such a call.

Without `.send` nothing changes: requests, cache keys, error texts and statuses are as
before.

## Optional members (unreleased)

A member of an `AI_STRUCT` can be one the model may leave out, mostly for the arguments
of a tool.

### Added

- `opt(kind)` in `AI_STRUCT`, for every kind, lists and `list(T)` included, with the same
  bounds: `X(opt(int), offset, "Line to start from")`. The member is a struct of `.set`
  (1 when the model gave a value) and `.v` (the value, else 0), so a value left out
  differs from 0, `""` and an empty list. `opt(int)` is an `ai_i`, `opt(num)` an `ai_f`.
- `ai_s` and `ai_b`, the types of `opt(str)` and `opt(bool)`.
- `ai_field.opt` for descriptions built at run time. JSON results (`ai_fill_dyn`,
  `ai_call.args`, `ai_msg.calls`) do not hold a member that was left out.
- The schema's `"required"` lists only the other members and is not sent when there are
  none. A `null` for an optional member counts as left out.

- `examples/agent.c` has a tool with an optional argument, `forecast(city, days)`.
- `docs/tld_card.md` covers the member kinds and bounds of `AI_STRUCT`, `opt(kind)`, tools
  in a conversation and the calls for descriptions built at run time.

Requests for structs without optional members are byte for byte as before, so cached
replies still match.

## Reading and building a conversation (unreleased)

A program can read the messages of a conversation back and add replies of the model
itself, so it can save a conversation, restore it, or build one from chosen parts.

### Added

- `ai_chat_len(c)` and `ai_chat_msg(c, i)`: message `i` as an `ai_msg`, its role
  ("user", "assistant" or "tool"), its text, for a reply that calls tools the calls as
  JSON text, `[{"name": tool, "args": {...}}]` with exactly the tool's members, and for
  a result the tool whose call it answers.
- `ai_chat_assistant(c, calls, fmt, ...)` adds a reply the program writes, with tool
  calls in the form `ai_chat_msg` gives (or `NULL` for none). The calls are checked as
  the model's are (a tool of `c`, arguments that fit its struct; `AI_EARG` otherwise)
  and become the last reply's calls, so `ai_chat_call`, `ai_chat_args` and
  `ai_chat_result` work on them as on the model's. The arguments are kept and sent as
  checked, so what is sent is what `ai_chat_msg` shows.
- A restored reply is sent as `role`, `content` and `tool_calls` (`function.name`,
  `function.arguments`); the model's own thinking text and the calls' `type` and
  `index` are not kept.

## Tool calling in a conversation (unreleased)

A conversation with the LLM in which the model calls tools the program defines, through
Ollama's native tool calling (`"tools"` in `/api/chat`), and reads their results.

### Added

- `ai_chat`, a conversation the caller owns: `ai_chat_new(o)` and `ai_chat_free(c)`. It
  keeps its own copies, survives `ai_reset()`, and `o` (model, system prompt, text
  options, retries) applies to every run.
- `ai_chat_tool(c, name, desc, T)` offers a tool whose arguments are a struct `T` made by
  `AI_STRUCT`, sent as its JSON schema (descriptions and bounds included);
  `ai_chat_tool_dyn` takes an `ai_type` built at run time.
- `ai_chat_user(c, fmt, ...)` adds a user message; `ai_chat_run(c)` sends the
  conversation and returns the reply's text; `ai_chat_calls(c)` is the number of tool
  calls in the reply; `ai_chat_call(c, i)` gives a call's tool and arguments as JSON
  (`ai_call`); `ai_chat_args(c, i, &s, T)` fills the tool's struct;
  `ai_chat_result(c, i, fmt, ...)` gives a call its result.
- A reply that calls a tool that was not offered, or whose arguments do not fit the
  tool's struct (Ollama does not promise that they do), is `AI_ESCHEMA` and is retried
  as `ai_fill` retries. After a successful run every call names a tool and has fitting
  arguments; a failed run leaves the conversation as it was.
- Each call needs a result before the conversation goes on, given in call order:
  Ollama pairs results with calls by position (`AI_EARG` otherwise).
- The reply is sent back as the server returned it (tool calls and thinking included),
  each result as `{"role": "tool", "tool_name": ..., "content": ...}`. Requests without
  tools are byte for byte as before, so cached replies still match. A rerun replays a
  conversation from the cache when the tools give the same results.

### Not supported

- Tools together with `format` (Ollama does not document the combination), and images
  in a conversation (`ai_chat_new` refuses `.images`).

### Changed

- The `AI_EARG` messages for a bad `ai_type` no longer start with "ai_fill_dyn:" (tools
  share the check).

### Tests and tools

- `ai-chat` (new, no server): every `AI_EARG` case, the tools sent, and replies that fit
  or do not (unknown tool, missing member, arguments as a string, a string over
  `max_len`). `ai-toolcalls` (new `run.sh` group): a whole conversation against the mock
  (three calls in one reply, results, a final answer, a second turn, `ai_reset()` in
  between), the requests it sends, its replay from the cache, retries, and a failed run
  that changes nothing.
- `tests/ai/mock_ollama.py` answers a request with tools: a user message last makes it
  call every tool once with canned arguments (and thinking text); results last make it
  answer with them. `--tool-misfit N` and `--tool-unknown N` make the first N such
  replies not fit.
- `ai-noserver`/`ai-http` (`apis.c`), `ai-oom`, `ai-compile`, `misuse-rejected` and
  `fuzz-compile-ai` cover the new calls.
- `examples/agent.c`: a chatbot whose LLM calls four dummy tools through `ai_chat_*`
  (target `agent` in `examples/CMakeLists.txt`: built, never run by the tests or
  installed).

## A maximum length for strings filled by an LLM (unreleased)

A workaround, not a design choice: small local models now and then write one character
over and over until the reply runs out. A maximum length stops such a string. When the
models in use no longer need it, consider removing it again;
`build/tests/ai-live-max-len [MODEL ...]` (by hand, six short requests per model)
shows which models enforce it.

### Added

- `ai_field` has a new last member, `.max_len`: the most characters (Unicode code
  points) a string, or each string of a list of strings, may have, 0 meaning no bound.
  In `AI_STRUCT` it is the third number of a `str` or `strs` entry:
  `X(str, title, "A title", 0, 0, 120)`, `X(strs, tags, "Short tags", 0, 8, 40)`.
- It reaches the model as `maxLength`, written only when set (on the string, or in the
  `items` of a list of strings), so a schema without it is as before, and so are the
  cached replies to it.
- A reply with a longer string is `AI_ESCHEMA` and is retried, e.g.
  `card.title: 523 characters, at most 120 allowed`.
- `max_len` on a member that is not a string, and a negative `max_len`, are compile
  errors in `AI_STRUCT`; `ai_fill_dyn` refuses them with `AI_EARG`.

### What enforces it (checked 2026-12-13)

- Local Ollama (0.40.22) enforces `maxLength` while the model writes: with the limit
  only in the request's `format`, never in the prompt, `inkling-2-mini`, `gemma4:26b`,
  `qwen4` and `gpt-oss:20b` stopped at exactly 40 characters, mostly mid-word, in 50 of
  50 replies (10 seeds each, temperature 1). A long string that is not a runaway is cut
  too, and still fits: set the limit well above any length a good answer needs.
- With the schema also in the prompt, as tld sends it, `gpt-oss:20b` now and then
  writes past the limit (one request sent five times: 40, 40, 71, 75 and 196
  characters). Those replies follow long reasoning about the limit. Ollama constrains
  only what follows a thinking model's reasoning (ollama/ollama#18479), which suggests
  that the end of the reasoning is sometimes not recognised; not confirmed.
- Cloud models served through Ollama do not (`inkling-2-small:cloud` wrote 1370
  characters against a limit of 40); there tld's check and a retry are what hold.
- The Anthropic API refuses a schema with `maxLength` (400); OpenAI's structured
  outputs support it except on fine-tuned models. tld talks to neither today.
- llama.cpp has been reported to reject its own grammar for large limits (about 2000
  and up, ggml-org/llama.cpp#25923); not seen with Ollama's MLX runner up to 20000.

### Tests and tools

- `ai-list`: the schemas with `maxLength`, strings at, over and under the limit
  (counted in characters, not bytes; an escape is one character), and 5 refused
  descriptions. `ai-json` runs it against the mock: a string over the limit fails
  without retries and succeeds with them, sending the same request each time.
- `misuse-rejected` has two more programs that must not compile.
- `ai-oom`, `ai-compile` and `fuzz-ai` use `max_len`.
- `tests/ai/mock_ollama.py` cuts strings to their `maxLength`; with `--misfit-first N`
  its first N replies also have each such string one character too long.
- `ai-live-max-len` (new, by hand only, not run by ctest and not part of the library):
  per model, three requests through `ai_fill_dyn` (the limit in the prompt, as every tld
  call sends it) and three with the limit only in the request's `format` (the test of
  the server), counting how often the string stopped at the limit.

## Lists in structs filled by an LLM (unreleased)

`ai_fill` and `ai_fill_dyn` can ask for lists: the model decides how many entries a
list has, none included.

### Added

- `AI_STRUCT` kinds `strs`, `nums`, `ints` and `bools`: a member that is a list of
  strings, numbers, integers or booleans, of type `ai_strs`, `ai_nums`, `ai_ints` or
  `ai_bools` (`{ int n; const T *v; }`).
- `AI_STRUCT` kind `list(T)`: a member that is a list of `struct T`, an `AI_STRUCT`
  defined earlier. Its type is `struct T_list { int n; const struct T *v; }`, which
  every `AI_STRUCT(T, ...)` now defines. Records in a list may hold lists themselves.
- `ai_field` has five new members, after the existing ones: `.list` (the member is a
  list of its kind), `.of` (the record of a list of records, kind `AI_T_rec`), `.of_fn`
  (used by `AI_STRUCT`), and `.min` and `.max` (below). `ai_fill_dyn` returns list
  members as JSON arrays.
- Bounds on the length of a list: `X(kind, member, "description", min, max)`, 0 or left
  out meaning no bound, and `.min` and `.max` in `ai_field`. They reach the model as
  `minItems` and `maxItems`, written only when set, so a schema without bounds is as
  before. In `AI_STRUCT`, bounds on a member that is not a list, a negative bound and
  min above max are compile errors; `ai_fill_dyn` refuses them with `AI_EARG`. A
  minimum makes the model write that many entries whatever the text holds.
- A reply whose list does not fit is `AI_ESCHEMA` and is retried like any other; the
  message names the place, e.g. `notes.issues[1].risk missing or wrong type` or
  `notes.facts: 1 entries, at least 2 needed`.
- `ai_fill_dyn` refuses (`AI_EARG`) a record member that is not a list or has no `.of`,
  and a record that contains itself.

### Changed

- A name `T_list` is taken for every `AI_STRUCT(T, ...)`: a program with its own
  `struct T_list` no longer compiles.
- An `ai_field` written without member names (`{"title", AI_T_str, 0, "..."}`) still
  compiles, with a missing-initializer warning under `-Wextra`.
- Lists, like strings, are library memory until `ai_reset()`, and each list and each
  string in it counts as one kept result for the warning at 100000.

### Tests and tools

- `ai-list` (new): the schemas sent for lists, replies unpacked into a struct and into
  JSON, 13 kinds of reply that do not fit, and 6 refused descriptions, with no server;
  for bounds, the schema, lists at, below and above their bounds, and 5 refused
  descriptions.
  `ai-json` runs it against the mock: `ai_fill` and `ai_fill_dyn` send the same
  request, the JSON is accepted as the state of a decision, and a rerun is answered
  from the cache. It also checks a retry for the first time: with replies whose lists
  are below their minimum, `ai_fill` fails without retries and succeeds with them,
  sending the same request each time.
- `misuse-rejected` has three programs with wrong list bounds that must not compile.
- `ai-oom` sweeps `ai_fill` and `ai_fill_dyn` with list members and bounds;
  `ai-compile` and `fuzz-ai` use every list kind and bounds.
- `tests/ai/mock_ollama.py` answers array schemas with two entries, or as many as
  `minItems` and `maxItems` allow; `--misfit-first N` makes its first N replies to a
  schema have empty lists.

## Thread pool groups and a parallel for (unreleased)

A job can now add jobs and wait for them (fork-join) without blocking a worker, and an
index range can be split over the workers with one call.

Measured with `unit-tpool bench sweep 1` (macOS, arm64, 16 CPUs, Apple clang 21,
Release), two runs against one of the old pool, on 16 workers: 20,000 rounds of adding
one job and waiting (ping) take 0.093 to 0.099 s against 0.830 s, with 2.0 context
switches per job against 17.5 and 0.10 s of CPU against 7.1 s. 200,000 empty jobs take
0.88 to 0.92 s against 0.92 s, with 5.3 s of CPU against 9.3 s; run alternately with
the old pool, they took about 10% longer (15 of 16 pairs), with 2.0 context switches
per job against 1.7. 1,000 uneven CPU jobs take 0.019 s against 0.018 s (the old pool
also took 0.019 s when run again), and 200 jobs that sleep 2 ms finish 15.1 to 15.8
times as fast as one after the other, against 15.7. Against the serial computation on
16 workers, a balanced fork-join tree runs 12.4 to 12.5 times as fast, chains 200 deep
10.7 to 10.8 times, groups waited for by threads that are not workers 12.2 to 12.5
times, and `tld_thread_pool_for` over uneven work 11.3 to 11.9 times.

### Added

- Groups, `tld_thread_group_alloc`, `_add`, `_wait` and `_free`: a set of jobs of one
  pool that is waited for on its own. Group jobs go on the pool's one FIFO queue and
  `tld_thread_pool_wait` waits for them too. A group may be made, added to and waited for
  on any thread, also inside a job and from its own jobs. Waiting inside a job runs
  queued jobs of the pool meanwhile, the group's own first, with the worker's own
  `thread_id`, so recursive fork-join never deadlocks, at any depth and on 2 workers;
  jobs of other groups nest at most 8 deep in the waits of one thread. Waiting on any
  other thread sleeps and runs no jobs. After a stop, queued jobs of a group are
  dropped, new ones refused, and its wait returns `TLD_FAIL` without a message once its
  running jobs have finished. A group can be reused after a wait; free every group
  before its pool. `tld_thread_group_wait` or `_free` called inside a job of the
  group, also from a job run in the wait of one, would wait for itself: it prints an
  ERROR line and returns `TLD_FAIL` (wait) or frees nothing (free).
- `tld_thread_pool_for(p, start, end, func, data)`: calls func on consecutive chunks
  that cover [start, end) exactly, four per worker (fewer for a shorter range), and
  returns when all have run. It may be called inside jobs and inside another
  `tld_thread_pool_for`, and works on any int64 range, also beyond `INT32_MAX`, with a
  negative start or at the extremes.
- `tld_thread_job`, the type of a job function. `tld_thread_pool_add` now declares its
  job parameter with it; the type is the same, so existing code is unchanged.

### Changed

- `tld_thread_pool_add` wakes at most one worker (it woke all of them).
- Workers have 8 MB stacks, or the system's default when that is larger: a job has the
  same stack on macOS (512 KB before) and Alpine/musl (128 KB) as on Linux with glibc.
- `tld_thread_pool_wait` called from a job of the same pool prints an ERROR line and
  returns `TLD_FAIL` at once (it deadlocked, waiting for itself).
- `tld_thread_pool_free` called from a job of the same pool prints an ERROR line and
  does nothing (it deadlocked).
- `tld_thread_pool_free` with groups of the pool still allocated prints an ERROR line
  and frees the pool anyway; those groups can then no longer be used or freed.
- A pool allocates a queue item only when its queue is longer than ever before, and
  reuses it after the job is taken. It used to allocate 1024 items when it was made, and
  1024 more whenever they ran out.
- The THREADS section of the top comment names the group calls as thread-safe and the
  rule that a group is freed before its pool.

### Tests and tools

- `unit-tpool` is rewritten as the thread pool's checks and benchmark (`unit-tpool -h`,
  `unit-tpool list`). With no arguments (what ctest runs) it runs 38 checks at CI size:
  15 for behaviour the pool had and must keep, 23 for the clauses of the groups
  specification, each in a process of its own, with a hang reported as a failure.
  `nest-cap` nests one thread 8 deep at any size and covers the cap and the wake-up a
  waiter at the cap passes on; `group-self-wait` covers wait and free inside a job of
  the group.
  `unit-tpool check THREADS SCALE [NAME...]` runs them on more workers and larger
  sizes; `unit-tpool bench THREADS SCALE [WORKLOAD...]` is the benchmark, eight
  workloads checked against the serial computation, as TSV. `tpool-bench-smoke` runs
  the benchmark tiny so that it keeps working.
- `null-args` covers the new calls with NULL arguments, and the `tpool` scenario of
  `oom-tld` adds a group with a parallel for inside one of its jobs and a parallel for.
  It makes its group before any job, so its fixed allocations come before the queue
  items, whose number depends on timing.
- The allocation-failure sweep (`tests/oom/oom.h`) judges a run for a swallowed failure
  only when its failing allocation was reached. A run that ended before it (the pool's
  allocations depend on timing) is checked for leaks only and counted in the summary.
- `tools/tlddoc.c` reads a function-type typedef (`typedef RET NAME(PARAMS);`).

## CI passes on gcc and under MemorySanitizer again (unreleased)

### Changed

- `tld_doc_manual` and `tld_doc_ask` allocate the work buffers of an entry once per
  call instead of once per entry: the manual of `tld.h` takes 26 allocations (was
  1439). The text is unchanged.

### Tests

- `misuse-rejected` compiles each case (`-c`) instead of only parsing it
  (`-fsyntax-only`): gcc reports an unused `warn_unused_result` value only when it
  generates code, so `warn_galloc_unchecked.c` passed on every gcc job.
- `oom-tld` under MemorySanitizer: the `doc_manual` scenario takes 0.7 s (was 54 s, and
  the test timed out at 300 s in CI).

## ai_nearest is the search for embeddings (unreleased)

Measured on 20,000 random unit vectors (clang -O2, one core): the k-d tree answers a
query in 0.5 µs at 2 dimensions and 21 µs at 8, against 44 µs and 56 µs for comparing
every point; at 16 dimensions it is slower than comparing every point (269 µs against
111 µs), and at 768 it visits them all. A tree does not help with embeddings.

### Changed

- `ai_nearest` and `ai_cosine` add vectors of 32 or more floats in 32 partial sums of
  floats, and `ai_nearest` computes the length of the query once instead of once per
  row. One query against 20,000 vectors of 768 floats takes 1.7 ms (was 16 ms); 128
  floats 0.5 ms (was 2.0 ms); below 32 floats the time is about the same. The values are
  within 1e-6 of the sums in double they replace, never outside [-1, 1], and a score of
  `ai_nearest` equals `ai_cosine` of that row.
- The comment of the kdtree module says what the tree is for: points of up to about 10
  dimensions; for embeddings it names `ai_nearest`, whose comment says the same.

### Tests

- `ai-nearest` (74 tests): `ai_cosine` and `ai_nearest` against sums in double on 16
  vector lengths from 1 to 4096, with the order of the rows, a vector with itself and
  reversed, zero vectors and bad input.

## tld_ai.h is the ai module of tld.h (unreleased)

One header and one implementation macro. The functions that call local models are a
module of `tld.h`, next to the hash map and the JSON code they are written with, and a
program is written the same way from its first line to its last.

### Changed (breaking)

- `tld_ai.h` and `docs/tld_ai.md` are removed. Include `tld.h`; `AI_IMPLEMENTATION` is
  gone, `TLD_IMPLEMENTATION` compiles everything:

      #define TLD_IMPLEMENTATION
      #include "tld.h"

- The names keep their prefix: `ai_` and `AI_` (internals `ai__`, `AI__`).
- `ai_defaults` and `ai_fill` return `TLD_OK` or `TLD_FAIL` (was 0 or -1). Code that
  tests `== -1` or `< 0` must change; `!= 0` still works. The other failure values are
  as before: NULL, `.x == NULL`, `.ok == 0`, -1 for the probability of `ai_yesno`.
- `AI_VERSION` is replaced by `TLD_VERSION`, "0.5.0", the version of `tld.h`. The corpus
  identifier of `tld_doc.h` ends in it.
- The implementation of `tld.h` must come before every system header of its file (as
  `tld.h` always asked). The declarations `tld_ai.h` supplied for a file that included
  system headers first are removed, with their test.
- The ai messages on stderr start with `ai:` (was `tld_ai:`), and the User-Agent of its
  requests is `tld.h/0.5.0`.
- `AI_CHOICE` and `AI_SCALE` name the label count `name_count` (was `name__count`, an
  internal name the examples had to use).

### Added

- `AI_CHOICE` and `AI_SCALE` define `name_name(i)`, label i as a string, so a program no
  longer builds that table itself: `team_name(t.value)`.
- `docs/tld_card.md`: the rules of `tld.h` on one page (150 lines), generated from the
  sections Modules, Usage, Errors, Memory, Threads and Local models of the top comment
  and checked by `docs-current`. It is the text to put in a coding agent's context.
- A module of `tld.h` may continue in parts, each under a banner
  `/* ---- ai: embeddings ---- */`; the manual and the corpus show a part as a module of
  its own. The 13 parts of the ai module are the sections `tld_ai.h` had.
- The top comment of `tld.h` holds what the top comment of `tld_ai.h` held: its Errors,
  Memory, Threads and Environment text in the sections of those names, and the sections
  Local models, Defaults set in code, Server memory, Cloud models, Cache and replay and
  Human review.
- `names` checks the ai module too: symbols, macros and documented names are `ai_`/`AI_`
  (internals `ai__`/`AI__`), and its implementation-only macros are `#undef`'d.
- The functions `AI_CHOICE`, `AI_SCALE` and `AI_STRUCT` define no longer warn (clang
  `-Wunused-function`) in a file that does not call them.

### tld_doc.h

- The corpus covers one header: 177 records, each with `header` "tld.h". The entries of
  the ai module have the module `ai` or `ai: <part>`.
- `tld_doc_manual("tld.h")` and `tld_doc_manual(NULL)` return the same text, about
  100 KB; `tld_doc_manual("tld_ai.h")` returns NULL.
- On the 64 questions of `tests/doc/questions.tsv` nothing is missed that was found
  before; the first hit is the expected one for 33 of the 53 covered questions (35
  before), because the new section Local models, which shows the calls in an example,
  now ranks first on two questions about them.

### Tests and tools

- 73 tests. `doc-examples` runs every example of `tld.h` with the mock server as its
  Ollama; `doc-examples-ai-mock` is folded into it. `ai-compile` builds one program in two
  translation units.
- `tools/tlddoc.c` reads two headers and writes four outputs: `docs/tld.md`,
  `docs/tld_card.md`, `docs/tld_doc.md` and the corpus in `tld_doc.h`.
- `tools/migrate.py` rewrites `#include "tld_ai.h"` to `#include "tld.h"` (a leftover
  `#define AI_IMPLEMENTATION` does no harm and can be deleted).

## One file: tld.h is the source (unreleased)

`tld.h` is now the file that is edited. Before, it was generated from the module files in
`src/` by `tools/amalgamate.py`, and a test checked that the two agreed. The code is the same:
the preprocessed text of the new `tld.h` equals that of the generated one, apart from line
numbers.

### Changed

- `src/` and `tools/amalgamate.py` are removed, and with them the test
  `single-header-current`.
- `tld.h` reads top to bottom: the top comment, the declarations of every module, then the
  implementation in the same order. Each module starts at a `/* ---- name ---- */` banner
  in both halves. The standard headers are included once at the top of each half, and the
  include guards of the old module headers are gone.
- 17 modules instead of 21: `json types`, `json memory` and `json` are one module, `json`;
  `stats`, `quantile` and `auc` are one module, `stats`. No symbol changed.
- New `MODULES` section in the top comment (and in `docs/tld.md`): one line per module, in
  the order of the file. `docs-current` fails when the list and the banners differ, or
  when a banner and the module comment below it give different names.
- The module headers (`rng/tld-rng.h`, `core/tld-core.h`, ...) no longer exist: include
  `tld.h`. `tools/migrate.py` rewrites such an include, or removes it when the file
  already includes `tld.h`.
- The CMake target `tld-dev` remains for projects that take tld in with
  `add_subdirectory`: it compiles `tld.h` once, and its include directory is now the
  directory of `tld.h` (was `src/`).
- `unit-hash` and `regress-sort-cmp`, which look inside the implementation, define
  `TLD_IMPLEMENTATION` themselves instead of including files from `src/`.

## Plain C error handling, and a prefix on every name (unreleased)

A program written in tld is now ordinary C. No public macro returns, jumps or exits, and
every name `tld.h` gives a program starts with `tld_` or `TLD_`. The reason: `ERROR_MSG`
looked like its six `*_MSG` siblings, which only print, but also did `goto ERROR`, and
`RUN`, `ASSERT`, `MMALLOC`, `MREALLOC`, `MMALLOC_ALIGNED` and `galloc` hid the same jump;
people and coding agents alike wrote them without the label they need.

### Changed (breaking)

| Before | Now |
| --- | --- |
| `OK`, `FAIL` | `TLD_OK`, `TLD_FAIL` (0 and 1, as before) |
| `LOG_MSG`, `WARNING_MSG`, `DEBUG_MSG` | `tld_log`, `tld_warn`, `tld_debug` |
| `SECTION_MSG`, `KV_MSG`, `OK_MSG` | `tld_section`, `tld_kv`, `tld_success` |
| `ERROR_MSG(fmt, ...)` | `tld_error(fmt, ...)`, which prints the ERROR line with file and line and does nothing else; write the `goto` or `return` yourself |
| `RUN(call)` | `if(call != TLD_OK) goto fail;` (or `return`) |
| `ASSERT(test, fmt, ...)` | `if(!(test)){ tld_error(fmt, ...); goto fail; }` |
| `galloc(&a, n)`, `galloc(&m, n, k)` | `tld_galloc(...)`, an expression that returns `TLD_OK` or `TLD_FAIL` (with an ERROR line) and leaves the pointer unchanged on failure; the compiler warns when the result is not used |
| `gfree(p)` | `tld_gfree(p)` |
| `MMALLOC`, `MMALLOC_ALIGNED`, `MREALLOC`, `MFREE` | `calloc`, `aligned_alloc`, `realloc`, `free` |

- The matches of `tld_bpm_find` are freed with `free()` (they always were plain `malloc`
  memory; the manual said `MFREE`).
- The goto macros still exist for the implementation, as `TLD__RUN`, `TLD__ASSERT`,
  `TLD__ERROR_MSG`, `TLD__MMALLOC`, `TLD__MMALLOC_ALIGNED`, `TLD__MREALLOC` and
  `TLD__MFREE`. Like every `TLD__` name they are internal and not in the manual.
- The internal functions `tld__galloc` and `tld__galloc_data` are replaced by
  `tld__galloc_set`, which also fills the row pointers of a matrix, and `tld__ok` is
  `tld__success`.

### Migrating

`uv run python tools/migrate.py --write PATH...` renames the names above (new section in
`tools/migrate.map`) and rewrites each use of a jumping macro to plain C that does the
same, keeping the program's `ERROR:` labels: `RUN(f(x));` becomes
`if(f(x) != TLD_OK) goto ERROR;`, and so on for `ASSERT`, `ERROR_MSG`, `galloc`,
`MMALLOC`, `MREALLOC` and `MFREE`. A use that is the body of an unbraced `if`, `else` or
loop gets braces. It flags what needs a person: a jumping macro inside a `#define` or used
as an expression, and `MMALLOC_ALIGNED`. The only output lost is `RUN`'s extra
`Function "..." failed.` line per call level; the failing function still prints why.

### Added

- `tld_error(fmt, ...)`.
- `names` checks that no public macro returns, jumps or exits, directly or through a
  macro it uses (only `TLD__` macros may), and that a program may define the old names
  (`OK`, `RUN`, `ASSERT`, `galloc`, ...) itself.
- `misuse-rejected`: an unchecked `tld_galloc` is rejected with `-Wall -Werror`.
- `unit-doc` fails when a documented macro does `goto ERROR`.

### tld_doc.h

- Every name of the manuals now contains `_`, so a word of a question is an identifier
  exactly when it contains `_`. The rule that also took a word written as a name with its
  case (`OK`, `RUN`, `MMALLOC`) as an identifier, and let that spelling win over a plain
  one of the same word, had nothing left to apply to and is removed.
- The corpus is regenerated: 180 records (187 before), without the entries of the removed
  macros.

### Tests and tools

- The test programs keep their jumping checks, now their own: `TEST_RUN`, `TEST_ASSERT`,
  `TEST_FAIL` and `TEST_FREE` in `tests/test.h`.
- The doc-comment examples are plain C; `tlddoc --examples` puts each in a function
  returning int (0 at its end), with no `ERROR:` label.

## tld_doc.h 0.1.0 (unreleased)

### Added

- `tld_doc.h`, a new single header that builds on `tld.h`: live documentation for
  `tld.h` and `tld_ai.h`. `tld_doc_ask(question, opts, &answer)` returns the manual
  entries whose words match a plain-language question, ranked (BM25, names weighted
  three times; identifiers and close names first) and copied word for word, as text for
  a coding agent within a byte budget. The text says which of the question's words occur
  in the manuals and which do not, with the nearest form of a long word that was searched
  again allowing edits. No model is involved: the same question always gives the same
  answer. Free the answer with `tld_doc_answer_free`. `tld_doc_n_entries`,
  `tld_doc_entry_at` and `tld_doc_corpus_id` give the corpus itself. `TLD_DOC_VERSION` is
  "0.1.0". Manual: `docs/tld_doc.md`; design: `docs/design/tld_doc-prd.md`.
- The corpus: one record per entry of `docs/tld.md` and `docs/tld_ai.md`, generated
  into `tld_doc.h` by `tools/tlddoc.c`, which now also writes `docs/tld_doc.md`.
  `docs-current` checks both, and `tlddoc --examples` also covers `tld_doc.h`. tlddoc
  writes only the outputs that changed, each through a temporary file renamed over the
  old one, so a docs run with no change rebuilds nothing and a failed run never leaves a
  half-written `tld_doc.h`.
- The general sections of the two manuals (Usage, Errors, Memory, Threads, ...) are
  corpus records too, after the entries: `tld_doc_entry` has a `kind` field
  (`TLD_DOC_ENTRY` or `TLD_DOC_SECTION`), and an answer shows a section as
  `SECTION n: tld.h: Errors`. Before, an answer never held the rules that apply to every
  function, such as the `ERROR:` label. The entries of `RUN`, `ERROR_MSG`, `MMALLOC`,
  `MREALLOC`, `MMALLOC_ALIGNED` and `galloc` now say that the enclosing function needs
  that label, as `ASSERT` did.
- `tld_doc_manual(header)` returns the whole manual of `tld.h`, `tld_ai.h` or both as a
  string the caller releases with `free()`, for a prompt that should hold all of it:
  every corpus record once, per header the general sections and then the entries, each
  block as an answer shows it without the rank number and the Matched line.
- The interface of `tld_doc.h` is plain C. No declaration uses a type of `tld.h`, the
  functions are documented as returning 0 or non-zero (or `NULL`), and the examples in
  its comments use no name of `tld.h`. A plain `#include "tld_doc.h"` includes no other
  header; `tld.h` is included only in the file that defines `TLD_DOC_IMPLEMENTATION`,
  so a file that relied on `tld_doc.h` for `tld.h` now includes `tld.h` itself. `names`
  checks that a plain include does not bring in `tld.h`, and `tlddoc --examples` writes
  each example with `tld_doc.h` and three system headers only, so `doc-examples-doc`
  fails on an example that needs `tld.h`.
- `examples/tld_ask.c` (target `tld-ask`): `tld-ask [-b BYTES] [-n N] "question"`.
- Tests: `unit-doc` (corpus against the manuals and headers, the search, the text format
  and budget, edge cases), `doc-eval` (the retrieval figures on the 69 questions of
  `tests/doc/questions.tsv`) and `doc-eval-unknown-name` (doc-eval fails on an expected
  name that is not in the corpus), `docs-unchanged`, `null-args-doc`, the `doc` scenario
  of `oom-tld`,
  `tld_doc.h` in `names`, `doc-examples-doc`, `tld-ask-run`, `single-header-doc` and
  `single-header-doc-strict`.

## tld_ai.h 0.4.0 (unreleased)

### Added

- tld_ai.h: descriptions built at run time, for programs that learn their records and
  labels while running (a workflow file, say). `ai_fill_dyn(t, fmt, ...)` takes an
  `ai_type` and returns the answer as compact JSON text holding exactly the described
  members, in order and typed (NULL on failure). `ai_choose_dyn(c, state)` and
  `ai_rate_dyn(c, state)` take the new `ai_labels` (name, question, labels, count) and
  return `ai_pick` (value, confidence, one probability per label) and `ai_rating`
  (level, score, confidence). Each has a `_with(o, ...)` form. They send the same
  requests as `ai_fill`, `ai_choose` and `ai_rate`, so one cache file replays both.
- The `_dyn` calls check a description before any request and fail with `AI_EARG` on
  a NULL or empty description, a name with a character other than a letter, digit, `_`
  or `-`, a name used twice, an unknown member kind, a NULL question or label
  description, or fewer than 2 labels.
- Tests: `tests/ai/dyn.c` (`ai-dyn`, compares each `_dyn` call with its macro twin and
  checks the requests are identical); the `_dyn` calls are added to the no-server,
  https and out-of-memory tests.

### Changed

- `AI_CHOICE` and `AI_SCALE` now build an `ai_labels` and go through the same code as
  the `_dyn` calls; their behaviour and requests are unchanged. `AI_VERSION` is "0.4.0".
- A plain `#include "tld_ai.h"` no longer includes `tld.h`: it includes `<stddef.h>`
  only, and `tld.h` is included in the file that defines `AI_IMPLEMENTATION`. The
  interface used no type of `tld.h` before; its literal-format check is now its own
  macro (`AI__LITERAL`). A file that relied on `tld_ai.h` for `tld.h` now includes
  `tld.h` itself. `names` checks that a plain include does not bring in `tld.h`.

## modernisation branch (unreleased)

This branch rebuilds tld as two single-header libraries: `tld.h`, generated from `src/`,
and `tld_ai.h`, which builds on it. Both now follow one naming scheme and one set of
rules for errors, NULL arguments and memory. Programs written for the old tld need
changes. Nearly every public name was renamed ("Renamed" below; `tools/migrate.map`
lists every pair), some signatures changed ("Changed"), and the seq/ and hdf5/ modules
are gone. Bugs fixed without an interface change are listed under "Fixed".

`tools/migrate.py` does most of the work: it renames, rewrites the calls whose
arguments changed, and lists every place that needs a person (see "Tests and tooling").

### Added

- Single-header build: `./tld.h`, generated from `src/` by `tools/amalgamate.py`. Put
  `#define TLD_IMPLEMENTATION` before the include in one .c file. The top comment of
  tld.h is the top comment of `src/tld.h`, and the licence at its end is `COPYING`.
- tld_ai.h: a single header (needs tld.h) that calls the LLMs, decision models and
  embedding models of the local Ollama server as C functions: `ai_text`, `ai_yesno`,
  `ai_choose`/`AI_CHOICE`, `ai_rate`/`AI_SCALE`, `ai_fill`/`AI_STRUCT`, `ai_embed*`,
  `ai_nearest`, `ai_parallel`, `ai_review`. Its public API is that of the tld_ai.h it
  grew out of (in the aic project), plus `ai_status()` with `AI_E*` codes, the
  `max_retries` option, `ai_last()` with `model` and `host`, and
  `ai_defaults()`/`AI_CONFIG` for defaults set in code (per-call options > environment
  > `ai_defaults` > built-in; each call replaces the previous one, NULL resets).
- tld_ai.h needs no libcurl, SQLite or cJSON. It has its own HTTP/1.1 client over
  sockets (Content-Length, chunked, read-to-close, `TLD_AI_TIMEOUT`, SIGPIPE-safe; https
  gives `AI_EHTTP`). JSON goes through tld.h. The cache is an append-only JSON-lines
  file (`TLD_AI_DB`, shared between processes with flock), and each review is one JSON
  file (`TLD_AI_REVIEWS`).
- tld_ai.h: the cache is off unless a file is named with
  `ai_defaults(AI_CONFIG(.db = "..."))` or `TLD_AI_DB` (which wins), so a plain run
  writes no files. Environment variables are `TLD_AI_HOST`, `TLD_AI_LLM`,
  `TLD_AI_DECIDER`, `TLD_AI_EMBEDDER`, `TLD_AI_DB`, `TLD_AI_REVIEWS`, `TLD_AI_NUM_CTX`,
  `TLD_AI_TIMEOUT` and `TLD_AI_FRESH`. The defaults are `inkling-2-mini:latest`,
  `autotrust-jev:latest` and `embeddinggemma-2:latest`. Every call that needs the
  server probes it first (`AI_ENOSERVER`, re-probed at most every 5 s). There is no
  model guard: on a machine that holds one model, start Ollama with
  `OLLAMA_MAX_LOADED_MODELS=1`.
- tld_ai.h: `TLD_AI_FRESH` takes 1/0, true/false, yes/no, on/off in any case;
  `TLD_AI_NUM_CTX` and `TLD_AI_TIMEOUT` must be whole positive integers; other values are
  ignored with a warning. `extra_options` keys replace built-in option keys of the same
  name. At `TLD_VERBOSE=2` every request and its outcome is logged.
- examples: `hello`, `triage` and `par` take `-h` and `-v`/`-vv` (getopt_long) and show
  each step on stderr: the answer with its confidence or score, model, host, time and
  tokens (or "from the cache"); only the results go to stdout. `triage` prints team and
  urgency by name and says which review file to answer when it asks a person; `hello`
  takes an optional prompt; `par` rejects a bad thread count and lists each job.
- core: rich terminal output on stderr: `SECTION_MSG`, `KV_MSG`, `OK_MSG`, `DEBUG_MSG`
  and `tld_progress()`, plus `tld_verbosity()` and `tld_term_has_color()`. Colour appears
  only when stderr is a terminal and `NO_COLOR` is unset; `TLD_VERBOSE` is 0 (errors
  only), 1 (default) or 2 (debug). WARNING and ERROR tags are coloured on a terminal.
- json: typed entries `TLD_JSTR`, `TLD_JNUM`, `TLD_JINT`, `TLD_JBOOL` and `TLD_JNULL`; path
  getters `tld_json_get_{str,num,int,bool,obj,arr}` (`"message.content"`,
  `"embeddings[0][5]"`); `tld_json_parse_n(text, len, &obj)` parses a byte range;
  `tld_json_obj_add(&obj, entry)` and `tld_json_arr_add(&arr, entry)` add one entry,
  creating the container when it is NULL (a NULL `TLD_JSTR`/`TLD_JAUTO` string is
  skipped); `tld_json_dump(n, b, TLD_JSON_COMPACT)` writes no whitespace outside strings.
- string: `tld_strbuf_append_n(b, s, n)` appends n bytes (NUL bytes included; s may point
  into b).
- path: `tld_path_read(path, &buf)` reads a whole file into a `tld_strbuf`, with an error
  naming the file and the reason when it fails.
- tpool: `tld_thread_pool_stop_all()` stops every pool for the rest of the program; it
  only sets an atomic flag, so a program may call it from its own signal handler.
- docs: `docs/tld.md` and `docs/tld_ai.md`, generated from the header comments by
  `tools/tlddoc.c` (`cmake --build build --target docs`). Every public symbol has a doc
  comment.
- CI: GitHub Actions builds with `-Wall -Wextra -Werror` and runs every test on Ubuntu
  x86-64 (gcc, clang), Ubuntu arm64 (gcc), macOS (clang) and Alpine (musl), plus
  ASan+UBSan (with leak checking), MemorySanitizer, ThreadSanitizer and 60 s per fuzz
  target on every push, every pull request to main and every Monday. Two workflows, each
  with a README badge: "Build and test" (`build.yml`) and "Sanitizers and fuzzing"
  (`checks.yml`); both can also be started by hand from the Actions page.

### Renamed: one naming scheme

Public functions, types and variables start with `tld_` and the module word, macros and
constants with `TLD_`. The error-handling idiom keeps its short names (`OK`, `FAIL`,
`RUN`, `ASSERT`, `*_MSG`, `MMALLOC`, `MMALLOC_ALIGNED`, `MREALLOC`, `MFREE`, `galloc`,
`gfree`). The `names` test holds every name of tld.h to these rules. Old → new:

- core: `MACRO_MIN` → `TLD_MIN`, `MACRO_MAX` → `TLD_MAX`, `tld_term_color` →
  `tld_term_has_color`, `tld_external` → `TLD_API`.
- alloc: `get_dim1` → `tld_galloc_dim1`, `get_dim2` → `tld_galloc_dim2`.
- string: `tld_append` → `tld_strbuf_append`, `tld_append_char` →
  `tld_strbuf_append_char`, `tld_prepend` → `tld_strbuf_prepend`, `tld_string_buffer` →
  `tld_strbuf`.
- path: `tld_file_exists` → `tld_path_exists`, `tld_dir_exists` → `tld_path_is_dir`,
  `tld_dir_create` → `tld_path_mkdir`, `tld_get_full_path` → `tld_path_full`,
  `tld_get_filename` → `tld_path_filename`, `tld_get_dirname` → `tld_path_dirname`,
  `tld_capture_cmd_line` → `tld_cmdline_capture`.
- bitfield: `tl_bitfield` → `tld_bitfield`, and every `tl_bitfield_*` function →
  `tld_bitfield_*` (`alloc`, `free`, `reset`, `set`, `get`, `clear`, `copy`, `or`,
  `hamming`).
- rng: `rng_state` → `tld_rng`, `rng_dist` → `tld_rng_dist`, `init_rng` → `tld_rng_alloc`,
  `init_rng_from_rng` → `tld_rng_split`, `free_rng` → `tld_rng_free`, `tl_random_double` →
  `tld_rng_double`, `tl_random_int` → `tld_rng_int`, `tl_random_gaussian` →
  `tld_rng_gaussian`, `tl_random_gamma` → `tld_rng_gamma`, `tl_random_sdist_init` →
  `tld_rng_dist_alloc`, `tl_random_sdist_smpl` → `tld_rng_dist_sample`,
  `tl_random_sdist_free` → `tld_rng_dist_free` (the alias table also changed its
  arguments; see "Changed").
- logsum: `init_logsum` → `tld_logsum_init`, `logsum` → `tld_logsum`, `nearly_equal_float`
  → `tld_nearly_equal_float`, `nearly_equal_double` → `tld_nearly_equal_double`,
  `TLSAFE_EQ` → `TLD_NEARLY_EQUAL`.
- stats: `norm_quantile` → `tld_quantile_normalise`, `tld_sigmoid_safe` → `tld_sigmoid`.
- kdtree: `kdtree` → `tld_kdtree`, and `kdtree_alloc`, `_free`, `_reset`, `_build`,
  `_insert`, `_rebalance`, `_nn_search`, `_bf_search` → `tld_kdtree_*` (insert and build
  also changed their arguments; see "Changed").
- tpool: `tld_thread_pool_create` → `tld_thread_pool_alloc`.
- json: `JSON_OBJ` → `TLD_JSON_OBJECT`, `JSON_ARR` → `TLD_JSON_ARRAY`, `JS` → `TLD_JAUTO`,
  `JO` → `TLD_JOBJ`, `JA` → `TLD_JARR`, `JSTR` → `TLD_JSTR`, `JNUM` → `TLD_JNUM`, `JINT`
  → `TLD_JINT`, `JBOOL` → `TLD_JBOOL`, `JNULL` → `TLD_JNULL`, `TLD_JSON_UNDEF` →
  `TLD_JSON_NULL`. The entry kinds of `tld_json_decoration` are `TLD__JVAL_*` (were
  `VAL_STRING`, `VAL_OBJ`, ...), so a program may define its own `VAL_*` names.
- hash: `tld_hash_iterator_next` → `tld_hash_iter_next`.
- template: `tld_template_extract_var` → `tld_template_vars`.
- sort: `sort_asc_<type>` / `sort_desc_<type>` → `tld_sort_asc_<type>` /
  `tld_sort_desc_<type>`.
- Source layout: every module is `src/<module>/tld-<module>.{c,h}` (`misc` is `path`,
  `data/bitfield` is `bitfield`, `stats/basic` is `stats/tld-stats`, `norm_quantile` is
  `stats/tld-quantile`).

### Changed

Interface changes, by module. Each one either removes a way to corrupt memory silently
or makes a call read the way it is written.

- core: every message macro (`LOG_MSG`, `WARNING_MSG`, `ERROR_MSG`, `ASSERT`,
  `SECTION_MSG`, `KV_MSG`, `OK_MSG`, `DEBUG_MSG`) requires a string-literal format, and
  the format is checked against the arguments. `LOG_MSG(text)` is a compile error; write
  `LOG_MSG("%s", text)`. A `%` in text used as a format reads or writes random memory.
- core: `LOG_MSG`, `WARNING_MSG` and `ERROR_MSG` write to stderr (was stdout), so stdout
  stays free for program output. `ERROR_MSG`, `RUN` and `ASSERT` report the caller's file
  and line (they reported a fixed line inside tld-core.c).
- core: `RUN`, `ASSERT`, `MMALLOC`, `MMALLOC_ALIGNED`, `MREALLOC` and `MFREE` are single
  statements (`do { } while (0)`): a trailing `;` is required, and they can be the body
  of an unbraced if/else.
- core: `TLD_MIN` and `TLD_MAX` evaluate each argument once (statement expressions, gcc and
  clang); `MACRO_MAX(i++, n)` used to increment twice. They no longer work in constant
  expressions (array sizes, case labels, static initialisers).
- alloc: `gfree(p)` sets p to NULL, so a second gfree is harmless instead of a double free.
  p must be the pointer variable itself: `gfree(&p)` is a compile error (it freed the
  address of a local).
- alloc: `galloc` takes any element type malloc can align (structs, pointers,
  `long double`); the `tld_valid_1D`/`tld_valid_2D` checks are gone, and an over-aligned
  type is a compile error.
- string: `tld_strbuf_append` and `tld_strbuf_prepend` take `const char *`.
- hash: `tld_hash_get` and `tld_hash_iter_next` hand out `const char *` (they point into
  the table); `tld_hash_add`, `_del` and `_rename` take `const char *`. Declare
  `const char *v` at call sites.
- path: `tld_path_exists` and `tld_path_is_dir` return 1 (yes) or 0 (no) instead of OK
  (0) / FAIL (1), so `if(tld_path_exists(f))` means what it says. Neither prints anything
  (`tld_dir_exists` printed an error for "no"). `tld_path_is_dir` uses stat() (it checked
  that opendir() succeeds). Migrate `X(..) == OK` to `X(..)` and `X(..) == FAIL` or
  `!= OK` to `!X(..)`.
- path: `tld_path_mkdir` is silent when the directory already exists (it warned).
- path: `tld_path_filename` and `tld_path_dirname` return a `tld_strbuf` (was a `char *`
  to MFREE). Every `tld_strbuf **` result of the module (`tld_path_full`,
  `tld_path_filename`, `tld_path_dirname`, `tld_path_read`, `tld_cmdline_capture`)
  follows one rule: a non-NULL `*out` is cleared and reused, NULL gets a new buffer, and
  on failure a buffer the call made is freed. So `tld_cmdline_capture` now replaces the
  text of a reused buffer (it appended). Path arguments are `const char *`.
- timing: `TLD_END_TIMER` writes a LOG line on stderr ("exec time: 1.23s"); it printed to
  stdout.
- json: `tld_json_parse` takes the NUL-terminated text (`const char *`) instead of a
  `tld_strbuf *`; for a buffer b pass `TLD_STR(b)`.
- json: `tld_json_set_val(obj, path, v)` takes a `const char *` path in the getters'
  syntax (`"a.b[2].c"`, `"[0]"`) and sets exactly that value; a missing last key is added
  and index n appends. It used to replace same-named keys anywhere in the tree, skipping
  the rest of a level after the first match, and did nothing for a missing key.
- json: a parsed top-level array dumps back as the array (was `{"Top Level Arr":[...]}`).
  The new `top_level_arr` field of `tld_json_obj` marks the wrapper; copies keep it, and
  once the wrapper holds anything else it is written as an object.
- stats: `tld_auc(Y, Y_hat, n, &t, &auc)` takes NULL for an output that is not wanted and
  replaces `tld_auc_calculate` (`tld_auc(Y, Y_hat, n, NULL, &auc)`) and
  `tld_auc_best_threshold` (`tld_auc(Y, Y_hat, n, &t, NULL)`).
- stats: one sigmoid. `tld_sigmoid` is the former `tld_sigmoid_safe` (NaN gives NaN, +inf
  1, -inf 0); the old `tld_sigmoid`, which failed on those, is gone.
- rng: one Gaussian generator. `tld_rng_gaussian` uses the polar method that
  `tld_rng_gamma` already used, with one shared cache (the separate Box-Muller code and
  its state are gone). The draws for a given seed differ from before, so results that
  depend on `tld_rng_gaussian` are not bit-identical to earlier runs.
- rng: the alias table holds no generator: `tld_rng_dist_alloc(&d, w, n)` (no seed) and
  `tld_rng_dist_sample(d, rng)` draw from the caller's generator, so one table serves
  several threads.
- kdtree: `tld_kdtree` is opaque. A tree holds points of the dimension given to
  `tld_kdtree_alloc`, so `tld_kdtree_insert(t, x, id)` and `tld_kdtree_build(t, x, ids, n)`
  lose their size argument (shorter points used to be zero-padded). Distance is
  Euclidean; see "Removed" for the hooks that are gone.
- tpool: `tld_thread_pool` is opaque. `tld_thread_pool_stop_all()` replaces setting
  `tld_global_stop_run`, and the library installs no signal handlers (it installed
  SIGINT/SIGABRT handlers, and creating a pool reset the flag).
- tpool: `tld_thread_pool_wait` returns int: OK when every job ran, FAIL when a time limit
  or a stop refused or abandoned jobs (it returned void, and jobs vanished silently).
  `tld_thread_pool_add` returns FAIL after a stop; the data is still the caller's.
- NULL arguments: every public function checks its pointer arguments. A NULL that the
  function's comment does not allow prints an ERROR line and returns the failure value:
  FAIL, NULL, 0 for a 1/0 answer, NaN for `tld_rng_double`, `tld_rng_gaussian` and
  `tld_rng_gamma`, and -1 for `tld_rng_int` and `tld_rng_dist_sample`. 72 of these calls
  used to crash, among them every bitfield function, the stats outputs,
  `tld_strbuf_append`/`prepend`/`copy` and the rng draws. The free functions still
  ignore NULL silently. `tld_template_apply(txt, NULL)` and `tld_json_search(NULL, ...)`
  returned OK, `tld_thread_pool_add(pool, NULL, ...)` queued a NULL job that a worker then
  called, and `tld_galloc_dim1`/`dim2` and the `tld_json_get_*` getters failed silently on
  a NULL pointer (a missing path is still a silent FAIL).
- Internal names stay out of the program's namespace. Every static function, type, enum
  constant and macro of the implementation is `tld__`/`TLD__`, and implementation-only
  macros are `#undef`'d after use, so a file with `TLD_IMPLEMENTATION` may define `next`,
  `search`, `jump`, `Parser`, `NODE_ROOT`, `AT`, `SCALE`, `EXTERN`, `NARG3` and the like
  (each clashed before). The helpers the public macros call are `tld__` too and are not
  for direct use: `tld__message`, `tld__message_at`, `tld__section`, `tld__kv`, `tld__ok`,
  `tld__debug`, `tld__gfree` (was `tld_free`), `tld__galloc` (was `galloc_hlp`),
  `tld__timer` (was `set_exec_time`), `tld__json_obj_build`/`tld__json_arr_build` (were
  `json_obj_add_multiple`/`json_arr_add_multiple`), the JSON container growth functions,
  `TLD__MSG_*` (were `MESSAGE_TYPE_*`), `TLD__FAILED` (was `ADDFAILED`),
  `TLD__STRINGIFY`/`TLD__TOSTRING` and the galloc argument counters.
- One linkage macro, `TLD_API` (`extern`, `extern "C"` in C++), replaces `tld_external`,
  `tld_internal` and the per-module `EXTERN`/`*_IMPORT` pairs. Include guards are
  `TLD_<MODULE>_H`.
- Licence: MIT (was BSD-style).

#### tld_ai.h

- `ai_text`, `ai_text_with` and `ai_fmt` return `const char *`, and string fields of
  `AI_STRUCT` types are `const char *`, so passing them to free() warns. Prompts and
  `ai_fmt` require a literal, checked printf format, like the message macros
  (`(ai_text)(fmt, ...)` calls the function directly).
- Messages: the warnings (an ignored environment value, a damaged or unwritable cache
  line, 100000 results kept without `ai_reset()`) are tld.h `WARNING_MSG` lines and the
  review notices `LOG_MSG` lines, all prefixed `tld_ai:`, so `TLD_VERBOSE=0` silences
  them. The undocumented `AI_LOG` override hook and the `ai:` prefix are gone.
- `AI_CHOICE` and `AI_SCALE` no longer put a `name__count` constant into the caller's
  enum, so a `switch` over the labels needs no `case name__count:` to satisfy -Wswitch.
- No silent truncation: a host whose name, path or port is longer than its buffer is a
  bad host (`AI_EHTTP`, "expected http://host:port") instead of a shortened one; a model
  name or decision name over 291 bytes, and a review directory too long for a path, fail
  with `AI_EARG` instead of using a cut-off name.
- `extra_options` names that are empty or contain `.` or `[` are rejected with `AI_EARG`.
- Header sections: MEMORY means who owns returned values, as in tld.h (it was RETURNED
  MEMORY); the note on model RAM on the server is SERVER MEMORY.
- tld_ai.h uses tld.h's helpers instead of its own copies: the compact JSON dump, text
  parsing, the file reader and the entry adders, plus `TLD__LITERAL`, `TLD_MIN` and plain
  format attributes (were `AI__LITERAL`, `AI__MIN`, `AI__PRINTF`). `strdup` and
  `gmtime_r` + `strftime` replace hand-written copies, and chunked replies are copied
  with `tld_strbuf_append_n` instead of writing a NUL into the received buffer.

### Removed

- seq/ (FASTA/FASTQ/SAM IO, alphabets, reverse complement) and hdf5/. tld now depends only
  on libc, libm and pthreads.
- core: `H1_MSG`, `H2_MSG`, `H3_MSG` and `tld_heading` (unused; they wrote colour codes to
  stdout even when it was not a terminal).
- Names with no users in tld, agp, kalign or samstat: the `tld_str` type with `tld_strmk`,
  `tld_str_alloc`, `tld_str_free`, `tld_strbuf_to_str`, `tld_char_to_str`,
  `tld_prefix_match` and `tld_suffix_match`; the debug printers `tld_hash_print`,
  `tld_json_obj_print`, `tld_json_arr_print`, `kdtree_debug_chk` and `kdtree_debug_print`;
  the JSON token tests `is_open_obj`, `is_close_obj`, `is_open_arr`, `is_close_arr`,
  `is_colon` and `is_comma` (left from the old tokenising parser); `prob2scaledprob` and
  `scaledprob2prob` (use `logf` and `expf`); the rng's `long_jump`; the thread pool's
  `work_queue_expand`.
- stats: `tld_auc_calculate` and `tld_auc_best_threshold` (use `tld_auc`), and the old
  `tld_sigmoid` (see "Changed").
- kdtree: the node type (`kd_node`), the `fptr_cmp`/`fptr_plane` distance hooks,
  `kddist_euclidian`, `kdplane_check_euclidian` and the settable `rebalance_at`.
- tpool: `tld_global_stop_run` (use `tld_thread_pool_stop_all()`), and
  `tld_global_cond_mutex` and `tld_global_cond`, which tld never used.
- tld_ai.h: `AI_LOG`.
- Commented-out code in src/ and the tests.

### Fixed

#### Memory errors

- string: a buffer growing past about 1 GB overflowed its int size, returned OK and wrote
  past the end of the block. Sizes are computed in size_t; a buffer holds at most
  INT32_MAX - 1 bytes, and an append past that fails and leaves the buffer unchanged.
- string: `tld_strbuf_append(b, TLD_STR(b))` and `tld_strbuf_prepend(b, TLD_STR(b))` (text
  from the buffer itself, or a suffix of it) work; when the buffer had to grow they read
  freed memory. `tld_strbuf_copy(b, b)` is a no-op. Buffers grow geometrically (the
  allocated length was not updated).
- alloc: 2D `galloc` sizes the data block by the element type (it used the pointer size:
  8x too much memory for char matrices, 2x for int/float, too little for 8-byte types on
  32-bit). It computes sizes in `size_t` and fails cleanly on overflow or out of memory,
  and a caller variable named `i` no longer breaks the row setup.
- kdtree: out of memory no longer corrupts a tree. A rebalance moved every point buffer
  out of its node and back; when it failed halfway, the buffers leaked and later inserts
  adopted the caller's point array, which `tld_kdtree_free` then freed. Rebuilding now
  only re-links the nodes (median by quickselect, no allocation), and a failed
  `tld_kdtree_insert` or `tld_kdtree_build` leaves the tree unchanged. A failed yard
  realloc returns FAIL instead of using freed memory.
- template: running out of memory while parsing or rendering fails cleanly; a failed
  allocation for a node's text was ignored and the template rendered with pieces missing.
- json: `tld_json_search` finds all matches; it overflowed its result with 5 or more matches
  and skipped later siblings. `tld_json_val_copy` and `tld_json_set_val` release the
  target's old contents, so changing a value's type is safe. `tld_json_obj_alloc` and
  `tld_json_arr_alloc` check every allocation and clean up on failure.
- json: building with `TLD_JSON_OBJECT`/`TLD_JSON_ARRAY` makes room before writing an entry
  and stops at the first failure; a container created by the call is then freed and NULL
  returned. Given a container, the back ends return NULL on failure (they returned the
  container, so failure looked like success) and free the `TLD_JOBJ`/`TLD_JARR` children
  not yet attached (they leaked); the container keeps the entries added so far. The
  containers grow (they were stuck at size 1), counting only slots really allocated.
- tld_ai.h: running out of memory while writing a cache entry no longer frees the caller's
  request or the reply (double free or use after free in `ai_text`, `ai_text_with`,
  `ai_choose`, `ai_rate`, `ai_yesno`, `ai_fill` and `ai_embed_all`). The entry is written
  as text, and the request and reply are never attached to it. The warning says "cannot
  write a cache entry: out of memory" (it said "cannot append to cache : Inappropriate
  ioctl for device": no path, unrelated errno); a failed append names the file and its
  own error.
- tld_ai.h: the chunked-reply decoder could wrap a size check on 32-bit systems and read
  past the reply.

#### Wrong results

- rng: seed 0 (`tld_rng_alloc(&r, 0)`) takes 64 bits from /dev/urandom, mixed with the
  time in nanoseconds, the process id and a counter. It was made from the time in seconds
  and `clock()` only, in 32 bits (the process id was never mixed in), so generators made
  in one loop, or jobs started in the same second, often got the same stream.
- rng: `tld_rng_double` returns 53-bit values in the open interval (0,1). `tld_rng_int` is
  unbiased (rejection sampling) and returns 0 for a <= 1. Seeded sequences change.
- rng: `tld_rng_dist_alloc` no longer prints its table, rejects n <= 0 and NaN or negative
  weights, and frees on error. `tld_rng_split` no longer copies the parent's cached gaussian.
- shuffle: shuffles are uniform (`j = i + tld_rng_int(rng, n - i)`); seeded output changes.
- logsum: `tld_nearly_equal_float`/`tld_nearly_equal_double` compare relative to |a|+|b|;
  they behaved like ==. The lookup table is set up thread-safely, and on first use if
  `tld_logsum_init()` was never called. NaN input returns NaN.
- stats: `tld_auc` returns FAIL for single-class labels or NaN scores; it returned NaN with
  OK. The best threshold is no longer clamped to [0,1], so logit scores work.
- stats: KDE uses a two-pass variance and a non-zero fallback bandwidth for constant data
  (which gave an all-zero density). It returns FAIL for `n_steps <= 0`, non-finite data,
  negative counts or a zero total count.
- stats: `tld_sample_variance`, `tld_sample_covariance` and `tld_standardise` return FAIL
  for n < 2, and `tld_mean` for n < 1. `tld_normal_pdf` returns FAIL for sigma <= 0.
  `tld_shannon` returns FAIL for negative or NaN values and 0 for an all-zero vector.
- stats: quantile normalisation gives tied values the mean of the reference quantiles over
  their positions; NaN input returns FAIL.
- sort, kdtree, stats: qsort comparators return 0 for equal elements.
- kdtree: searches only read the tree, so several threads may search one tree at once
  (they kept their recursion depth in the tree). Searching an empty tree fails with an
  error in both `tld_kdtree_nn_search` and `tld_kdtree_bf_search`; one left `*id`
  unchanged and the other returned 0. `tld_kdtree_build` adds to the points already in
  the tree and no longer reorders `x` and `ids`; it replaced the root, so earlier points
  were found by `tld_kdtree_bf_search` but not by `tld_kdtree_nn_search`. Inserts no
  longer print to stdout.
- json: `tld_json_parse` is strict (RFC 8259). It returns FAIL on malformed, truncated or
  too-deep (>512) input, on trailing characters, on non-JSON literals (`hello`, `True`,
  `NaN`, `01`), on raw control characters (below 0x20) in strings, on malformed UTF-8
  (stray bytes, truncated, overlong and surrogate sequences, code points above U+10FFFF)
  and on numbers too large for a double. It returned OK with a NULL or partial tree, and
  read `1e999` as infinity. Underflow still gives 0, and a lone surrogate escape
  (`\ud800`) becomes U+FFFD.
- json: quoted values are always strings ("123", "true" and "{" no longer change type).
  String escapes, including `\uXXXX` and surrogate pairs, are decoded to UTF-8, and
  `\u0000` is rejected. Unquoted `null` parses to `TLD_JSON_NULL` and is written as
  `null`. Integers outside the int32 range are stored as `TLD_JSON_DBL` (for example
  Ollama durations in nanoseconds); integers beyond 2^53 lose precision.
- json: the writer escapes strings and keys, writes a byte that is not well-formed UTF-8
  as `�` (so text built from, say, Latin-1 still dumps as valid JSON), writes
  doubles so they read back exactly, and writes inf and nan as `null`. `tld_json_dump`
  indents every level; indentation stopped at 31 spaces (level 8).
- json: the type guessing in `TLD_JAUTO` only matches whole numbers and the exact words
  true/false (in lower, Capital or UPPER case); "", "truex" and "2024-11" stay strings.
- json: a `TLD_JOBJ`/`TLD_JARR` entry holding NULL makes `TLD_JSON_OBJECT`/`TLD_JSON_ARRAY`
  fail (NULL, error printed). A nested build returns NULL only when it failed, and the
  outer build used to skip it and report success without the nested part.
- json: `tld_json_search` compares whole keys; it compared at most 256 bytes, so a longer
  key matched a stored key that is its prefix.
- template: a false IF no longer renders an enclosing IF's ELSE. IF nesting deeper than
  512 fails, and parse errors no longer leak. `{{}}`, `{{IF}}` and `{{IF }}` are errors
  (they became a variable with no name, a variable called `IF`, and an IF on the empty
  name). Every syntax error prints its reason and byte offset; errors inside a tag
  printed only "Function ... failed".
- hash: `tld_hash_add` with a value just read by `tld_hash_get` for the same key keeps it;
  the value was cleared before it was copied and became "".
- hash: add, rename and alloc check every allocation and return code and no longer leak.
  `tld_hash_rename` keeps the old entry if adding the new key fails. `tld_hash_alloc`
  fails for sizes above the largest prime in its table, and growing past that prime
  doubles the table while the size fits in an int, then fails (it overflowed int).
- path: `tld_path_full` hands back the buffer it allocates through `*full`, and on error
  never frees a buffer the caller supplied. `tld_path_mkdir` returns FAIL when mkdir
  fails. `tld_path_dirname("/file")` returns "/".
- bitfield: `tld_bitfield_hamming` returns FAIL when the mask length differs from the
  bitfields.
- tpool: `tld_thread_pool_wait` waits until the queue is empty and no job is running; it
  could return with jobs still queued. `tld_thread_pool_free` runs every queued job before
  stopping (it dropped them). Reaching maxtime or a stop stops every worker, and wait and
  free no longer hang. Nothing is logged to stdout.
- core: no message (`LOG_MSG`, `WARNING_MSG`, `ERROR_MSG`, `SECTION_MSG`, `KV_MSG`,
  `OK_MSG`, `DEBUG_MSG`, `tld_progress`) changes errno. They did whenever stderr was not
  a terminal (isatty set ENOTTY), so code that logged and then reported
  `strerror(errno)` printed "Inappropriate ioctl for device".
- core: the internal `error()`/`verror()`, which clashed with glibc's `error()` when
  linking statically, are gone.
- alloc: `MFREE(NULL)` no longer warns and still sets the pointer to NULL; `gfree(NULL)`
  is a no-op. Size messages use `%zu`.
- single header: the file with `TLD_IMPLEMENTATION` asks for POSIX.1-2008 itself
  (`_POSIX_C_SOURCE`, `_DEFAULT_SOURCE`, `_DARWIN_C_SOURCE`, at the top of tld.h). A
  strict `-std=c11` build on glibc used `realpath`, `localtime_r` and `strnlen` undeclared
  (an implicit `realpath` truncates its pointer result on 64-bit).
- tld_ai.h: running out of memory while parsing JSON is reported as `AI_ENOMEM`. It was
  taken for "not JSON", so a JSON state for `ai_yesno`/`ai_choose`/`ai_rate` was quietly
  sent as a string, a cache line was skipped as damaged, and a reply was called "not a
  JSON object". Running out of memory while recording `ai_last()` fails the call; the
  call went on, and `ai_last()` had no model or host.
- tld_ai.h, relative to the version it grew out of: a failed call no longer shifts replay
  occurrence numbers, a failed /api/tags is not cached as digest "unknown", every
  allocation is checked, `ai_fill` leaves the struct zeroed when every attempt fails,
  decision calls fill `ai_last()` tokens, `ai_yesno` rejects values outside [0,1], review
  and cache keys separate their parts, and calls made after the exit cleanup fail with
  `AI_EARG` instead of crashing. Each resolved address gets its share of the connect
  timeout. A review file containing a NUL byte is an error (it was cut short). Existing
  SQLite caches (`ai.db`) are not read.

### Tests and tooling

- `tools/migrate.py PATH...` rewrites a program written for the old tld: the renames of
  `tools/migrate.map` (in code only, never in comments, strings or member names, and
  not for names the program defines itself), moved module includes, the path
  predicates' `== OK`/`== FAIL` tests, `tld_auc_calculate`/`tld_auc_best_threshold`,
  the dropped seed and size arguments, `tld_json_parse(TLD_STR(b), ...)`,
  `tld_global_stop_run = 1`, the `;` the statement macros now need, and
  `LOG_MSG(text)` → `LOG_MSG("%s", text)`. It reports what needs a hand edit, and a
  second run changes nothing. It reports by default; `--write` rewrites the files and
  `--diff` shows the changes. The `migrate` test checks it on `tests/migrate/old.c`.
- `names`: the symbols, macros and documented names of tld.h follow the naming rules, and
  a program may reuse common names (it replaces `unit-names`).
- `null-args` (193 calls, each in its own process) and `null-args-covered` (every public
  function with a pointer argument has a case).
- `misuse-rejected`: the compiler rejects text as a format, `gfree(&p)`, free() on tld_ai.h
  results, writable pointers into a hash, mismatched format arguments and over-aligned
  galloc types.
- tests/oom: `oom-tld` and `ai-oom` fail every allocation of each scenario in turn (tld.h
  scenarios, and tld_ai.h scenarios against the mock) and fail on a leak, a crash, or a
  failure reported as success. `oom-tld NAME:INDEX` reruns one index; `OOM_TRACE=1` prints
  the failing allocation's stack in an ASan build. The mock takes `--gen SECONDS`.
- tests/fuzz: libFuzzer targets for JSON, templates and tld_ai.h replies (decoding and the
  whole HTTP exchange), with seeds; `-DTLD_FUZZ=ON`, run with `tests/fuzz/run.sh`.
- Regression checks for each fix (`regress-*`), including `regress-json strict` and
  `top-level-roundtrip`, `regress-str limit` and `append-n`, `regress-alloc minmax` and
  `galloc-any`, `regress-misc predicates` and `read`, and `single-header-strict`; tpool
  checks for refused and abandoned jobs; `ai-arena`; tld_ai.h checks for over-long host
  parts, model names and review directories.
- `docs-current` fails when a manual is stale or a public symbol has no doc comment. The
  manual shows declarations without `TLD_API`, and a module comment that starts with an
  identifier (`tld_strbuf, ...`) keeps its spelling.
- `doc-examples` and `doc-examples-ai-mock` compile and run every code example in the
  doc comments of `tld.h` and `tld_ai.h` (`tlddoc --examples` writes each as a program;
  `tests/docs/examples.sh` builds and runs them), so an example cannot go stale; the
  examples now declare what they use. The `tld_ai.h` examples run against the mock
  server, which checks the C, not real model answers.
- unit-alloc allocates 64 MB instead of 4.7 GB, so it runs under the sanitizers;
  tests/ai/compile.sh uses python3 instead of perl.
- Internal: duplicated code collapsed with no change in results (checked bit for bit
  against the previous build): one splitmix64 seeding loop, one deviation-sum helper
  behind the variance and covariance functions, one kde evaluator, one array of structs
  (not one allocation per element) in quantile normalisation and AUC, one add helper per
  JSON container, one prime-size table in hash, one parse step shared by the two template
  functions, and a timer without the hand-written timeval arithmetic.
