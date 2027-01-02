[![Build and test](https://github.com/TimoLassmann/tld/actions/workflows/build.yml/badge.svg)](https://github.com/TimoLassmann/tld/actions/workflows/build.yml)
[![Sanitizers and fuzzing](https://github.com/TimoLassmann/tld/actions/workflows/checks.yml/badge.svg)](https://github.com/TimoLassmann/tld/actions/workflows/checks.yml)

# tld

A single-header C library by Timo Lassmann, and two optional headers beside it: paid cloud
models, and a header that answers questions about the library.

- **`tld.h`**: one file with two halves that are written the same way.
  A toolbox: typed arrays and matrices, terminal messages, strings, a hash map, strict
  JSON, random numbers, statistics, sorting, a k-d tree, approximate string search
  (bit-parallel, AVX2/NEON), a thread pool, text templates and file helpers.
  And local AI models: LLMs, decision models and embeddings through the Ollama server on
  the same machine, called as ordinary C functions (`ai_text`, `ai_choose`, `ai_fill`,
  `ai_embed`, ...).
- **`tld_cloud.h`**: Claude models for the same functions, next to the local ones in one
  program: text, structs, conversations with tools, streaming, and what each call cost. Needs
  libcurl and an API key; a program that does not include it needs neither.
- **`tld_doc.h`**: live documentation. A program asks a question in plain language and
  gets back the manual entries of `tld.h` whose words match it, ranked and
  copied word for word, with the question's words that the manual does not contain. A
  deterministic lookup with no model. Its implementation builds on `tld.h`; its
  interface is plain C.

The others need only C11, POSIX, libm and pthreads. All run on macOS and Linux. Ideas come from
[easel](https://github.com/EddyRivasLab/easel) (Eddy/Rivas laboratory),
[klib](https://github.com/attractivechaos/klib) and
[rayfork](https://github.com/SasLuca/rayfork).

## Using tld.h

Copy `tld.h` into your project. In exactly one `.c` file, before any other `#include`:

```c
#define TLD_IMPLEMENTATION
#include "tld.h"
```

Every other file uses a plain `#include "tld.h"`. Build with
`cc -std=c11 prog.c -lm -lpthread`.

A function that can fail returns `TLD_OK` or `TLD_FAIL` and passes its results through
pointer arguments; it prints an ERROR line (time, message, file and line) when it fails.
Error handling is plain C: check each call and write what happens next. No macro of
`tld.h` returns, jumps or exits. Initialise every pointer to NULL; every free function
accepts NULL, so one cleanup path serves every failure.

```c
#define TLD_IMPLEMENTATION
#include "tld.h"

/* Count the lines of a file and print the count as JSON. */
static int report(const char *path)
{
        tld_strbuf *text = NULL;
        tld_strbuf *out = NULL;
        tld_json_obj *j = NULL;
        int rc = TLD_FAIL;
        int lines = 0;

        if(tld_path_read(path, &text) != TLD_OK) goto done;
        for(int i = 0; i < TLD_STRLEN(text); i++){
                lines += TLD_STR(text)[i] == '\n';
        }
        j = TLD_JSON_OBJECT(TLD_JSTR("file", path), TLD_JINT("lines", lines));
        if(j == NULL) goto done;
        if(tld_strbuf_alloc(&out, 64) != TLD_OK) goto done;
        if(tld_json_dump(j, out, 0) != TLD_OK) goto done;
        printf("%s\n", TLD_STR(out));
        rc = TLD_OK;
done:
        tld_json_obj_free(j);
        tld_strbuf_free(out);
        tld_strbuf_free(text);
        return rc;
}

int main(int argc, char *argv[])
{
        if(argc != 2){
                tld_error("usage: %s FILE", argv[0]);
                return EXIT_FAILURE;
        }
        return report(argv[1]) == TLD_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
```

`tld_galloc` allocates a zeroed array or matrix of any element type, and `tld_gfree`
frees it:

```c
double *v = NULL;
uint32_t **m = NULL;
if(tld_galloc(&v, 100) != TLD_OK) goto done;        /* 100 doubles */
if(tld_galloc(&m, 10, 20) != TLD_OK) goto done;     /* a 10 x 20 matrix: m[i][j] */
...
tld_gfree(v);
tld_gfree(m);
```

`tld_galloc` returns `TLD_OK` or `TLD_FAIL` like a function, and the compiler warns
when the result is not checked. It is meant for a pointer that is still NULL. For any
other memory use `malloc`, `calloc`, `realloc` and `free`.

### Terminal output

Messages go to stderr, so stdout holds only a program's results. Colour and symbols
appear only when stderr is a terminal and `NO_COLOR` is unset. `TLD_VERBOSE` sets how
much is shown: `0` errors only, `1` normal (the default), `2` also `tld_debug`.

```c
tld_section("Aligning %d sequences", n);   /* ── Aligning 40 sequences ────── */
tld_kv("model", "%s", name);               /*    model     inkling-2-mini     */
tld_success("done in %.1f s", t);          /*  ✓ done in 1.9 s                */
tld_debug("seed %u", seed);                /*  · seed 42   (TLD_VERBOSE=2)    */
for (long i = 0; i < n; i++) { work(i); tld_progress(i + 1, n, "aligning"); }
tld_log(...); tld_warn(...); tld_error(...);   /* timestamped lines            */
```

All of them only print. The formats are printf formats checked by the compiler; print
text from users or files with `"%s"`: `tld_log("%s", line)`, not `tld_log(line)`.

## Using the AI calls

The `ai_` functions of `tld.h` talk to an [Ollama](https://ollama.com) server: install Ollama and start it
(`ollama serve`). Out of the box it uses three models from the Ollama model library,
pulled once:

```sh
ollama pull inkling-2-mini       # text: ai_text, ai_fill
ollama pull autotrust-jev        # decisions: ai_yesno, ai_choose, ai_rate
ollama pull embeddinggemma-2     # embeddings: ai_embed, ai_embed_all
```

These are defaults, not requirements. Any text or embedding model your server has can
take their place: name it with `TLD_AI_LLM` or `TLD_AI_EMBEDDER`, with `ai_defaults()`,
or per call with `.model` (see [Settings](#settings)). Decisions go to the server's
`/v1/systemone` endpoint, so `TLD_AI_DECIDER` must name a decision model that answers it,
such as `autotrust-jev`.

```c
#define TLD_IMPLEMENTATION          /* in one .c file, before any other #include */
#include "tld.h"

#define TEAM(X) X(bug, "A software defect") X(billing, "Payments and refunds")
AI_CHOICE(team, "Which team should handle this ticket?", TEAM)

int main(void) {
    struct team_answer t = ai_choose(team, "The app crashes on start");
    const char *reply = ai_text("Write a one-line apology for: %s", "a crash");
    if (!t.ok || !reply) { fprintf(stderr, "ai: %s\n", ai_error()); return 1; }
    printf("team %s (%.2f): %s\n", team_name(t.value), t.confidence, reply);
    return 0;
}
```

Build with `cc -std=c11 -I. prog.c -lpthread -lm`. Larger examples:
`examples/triage.c` (choice, scale, yes/no, struct filling, human review) and
`examples/par.c` (parallel calls, embeddings, nearest neighbours). The build makes
them as `build/tests/ai-hello`, `ai-triage` and `ai-par`; each takes `-h`, shows every
step (answer, confidence, model, time, tokens) on stderr, and with `-vv` each request
too.

A struct member can be a list, whose length the model decides: `X(strs, facts, "One
fact per entry")` is a list of strings (`s.facts.n`, `s.facts.v[i]`), and `X(list(issue),
issues, "...")` a list of `struct issue`, another `AI_STRUCT`. Two more numbers bound a
list's length: `X(strs, facts, "...", 1, 5)` is 1 to 5 entries.

`opt(kind)` makes a member of any kind one the model may leave out, as a tool's arguments
often are: after `X(opt(int), offset, "...")`, `s.offset.set` is 1 when the model gave a
value and `s.offset.v` is the value.

A program that learns its records and labels at run time (a workflow file, say) builds
an `ai_type` or `ai_labels` itself and calls `ai_fill_dyn` (the answer comes back as
typed JSON text), `ai_choose_dyn` or `ai_rate_dyn`; they send the same requests as the
macro forms.

Failures return NULL, `TLD_FAIL` or `.ok = 0`; `ai_status()` gives the code (`AI_ENOSERVER`,
`AI_ENOMODEL`, ...) and `ai_error()` the message. With no server running, every call
fails at once with `AI_ENOSERVER`. Returned strings and vectors belong to the library
and stay valid until `ai_reset()`.

### Settings

Each setting is decided on its own, highest first: per-call options (`AI_OPTS(...)`),
environment variable, `ai_defaults()`, built-in. The environment is read once, at the
first call; a value that does not parse is ignored with a warning (`TLD_AI_FRESH` takes
1/0, true/false, yes/no, on/off; `TLD_AI_NUM_CTX` and `TLD_AI_TIMEOUT` take positive
integers). Each `ai_defaults()` call replaces the previous one; `ai_defaults(NULL)`
resets to the built-ins.

| Variable          | Built-in default          | Meaning                                        |
|-------------------|---------------------------|------------------------------------------------|
| `TLD_AI_HOST`     | `http://localhost:11434`  | Ollama server (plain http only)                |
| `TLD_AI_LLM`      | `inkling-2-mini:latest`   | text model: `ai_text`, `ai_fill`               |
| `TLD_AI_DECIDER`  | `autotrust-jev:latest`    | decision model: `ai_yesno`, `ai_choose`, `ai_rate` |
| `TLD_AI_EMBEDDER` | `embeddinggemma-2:latest` | embedding model: `ai_embed`, `ai_embed_all`    |
| `TLD_AI_NUM_CTX`  | not sent                  | context length for LLM and embedding calls     |
| `TLD_AI_TIMEOUT`  | `300`                     | seconds per request                            |
| `TLD_AI_FRESH`    | `0`                       | `1` = ignore the cache                         |
| `TLD_AI_DB`       | no cache                  | cache file (JSON lines); `off` = no cache      |
| `TLD_AI_REVIEWS`  | `ai-reviews`              | directory of review files (`ai_review`)        |

With a cache file set (`ai_defaults(AI_CONFIG(.db = "ai.cache"))` or `TLD_AI_DB`), every
answered call is appended to it, so a rerun replays finished calls in order and costs
nothing. A review is a file `TLD_AI_REVIEWS/<key>.json`: set its `"status"` to `"done"`,
fill in `"answer"` and rerun. Vectors from different embedding models are not comparable;
store the embedder's name next to any vectors you save.

A program that runs its models itself, without a server, sets
`ai_defaults(AI_CONFIG(.send = fn, .send_arg = p))`: `fn` then gets each request (method,
path, JSON body) that would go to Ollama and returns the JSON reply. `TLD_AI_HOST` is not
used. [`ai_send_fn`](docs/tld.md#ai_send_fn) lists the four requests it has to answer.

To show a reply while the model writes it, set `.on_text` for `ai_text_with` or
`ai_chat_new`: `AI_OPTS(.on_text = show, .on_text_arg = stdout)`. `show(arg, piece)` gets
the text piece by piece and returns non-zero to cancel (`AI_ECANCEL`); the call still
returns the whole text. It works with a server, with `.send` (the function calls its `emit`
argument) and with the cache, which gives a replayed reply as one piece. `ai_fill`,
decisions and embeddings ignore it.

On a machine that can hold only one model, start Ollama with
`OLLAMA_MAX_LOADED_MODELS=1`; the server then swaps models safely between requests.

Cloud models (those whose `/api/tags` entry has `remote_host`) are reached through the
local server and are opt-in only: the defaults are local, so a prompt leaves the machine
only when a cloud model is named in `TLD_AI_LLM`, `TLD_AI_DECIDER`, `TLD_AI_EMBEDDER`,
`ai_defaults()` or `.model`. A server that is not signed in answers with an HTTP error,
reported as `AI_EHTTP`.

## Using tld_cloud.h

`tld_cloud.h` answers the models named `anthropic/...` over Anthropic's Messages API. Every
other model stays local, so a program can have a local model read a document and ask Claude
only for the hard part.

```c
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"              /* includes tld.h */

int main(void) {
    if (ai_cloud_use("anthropic", NULL) != TLD_OK) return 1;
    const char *draft = ai_text("Summarise: %s", "The app crashes on start.");   /* local */
    if (!draft) return 1;
    const char *better = ai_text_with(AI_OPTS(.model = "anthropic/claude-opus-5-6"),
                                      "Improve this summary: %s", draft);        /* Claude */
    if (!better) return fprintf(stderr, "%s\n", ai_error()), 1;
    puts(better);
    if (ai_last()->cost.set) printf("$%.4f\n", ai_last()->cost.v);
    return 0;
}
```

Build with `cc -std=c11 prog.c -lcurl -lpthread -lm` (`libcurl4-openssl-dev` on Debian and
Ubuntu, `curl-dev` on Alpine, part of macOS). `examples/cloud.c` is a larger example.

**The key** comes from `ANTHROPIC_API_KEY` or, better, from a command in `TLD_AI_KEY_CMD`
that prints it, such as `security find-generic-password -s "$TLD_AI_KEY_FOR" -w` for the macOS
keychain, where `TLD_AI_KEY_FOR` is the provider's name, `anthropic`. A key that is scoped to the
organization also needs a workspace, in `ANTHROPIC_WORKSPACE_ID`. No function takes a key, so none ends up in source code. It goes only to the
provider, over HTTPS with the certificate checked, and is in no message, log or cache file.
An API key is billed by use, apart from a Claude subscription.

**Cost.** `ai_last()->cost` is the cost of the last call in dollars and `ai_total()` adds up
all of them, failed attempts included. They are estimates from a table of list prices of
2027-01-02, which `ai_price_set` can change; the bill is the provider's. A model without a
price has no cost, rather than 0, and a replay from `TLD_AI_DB` costs 0. Conversations use
the provider's prompt cache by default; for other calls ask for it with `.prompt_cache = "5m"`.

Claude has no `.temperature`, `.seed` or `.num_ctx`, no embeddings and no decision models: such a
call fails with `AI_EARG` and a message that names the option. The
[manual](docs/tld_cloud.md) has the options, the errors, what is tried again and what the
protection of the key does not cover.

**Batches.** Work that can wait costs half: many text and struct requests sent at once, and
answered within 24 hours, most within one.

```c
ai_batch *b = ai_batch_open("reviews.batch");      /* remembers what was sent, and the answers */
int id = ai_batch_text(b, AI_OPTS(.model = "anthropic/claude-opus-5-6"), "Summarise: %s", text);
ai_batch_counts c;
if (ai_batch_submit(b) == TLD_OK && ai_batch_wait(b, 3600, &c) == TLD_OK) {
    const char *s = ai_batch_get(b, id);           /* NULL: refused, expired, ... */
    puts(s ? s : ai_error());
}
ai_batch_close(b);
```

The program may end while it waits. Run again, it finds its requests in the batch file, sends
none of them twice and collects the answers, also after a crash. They go into `TLD_AI_DB` too, where
the ordinary calls find them. `examples/batch.c` is a complete program; the manual says what
happens to requests that fail or expire, and when something can still be paid for twice.

## Using tld_doc.h

`tld_doc.h` holds a copy of every entry of the `tld.h` manual (the corpus).
`tld_doc_ask` finds the entries whose words match a question and returns them as text
written for a coding agent. It does not write code or advice of its own, and it does not
need a server.

```c
#define TLD_IMPLEMENTATION          /* in one .c file, before any other #include */
#define TLD_DOC_IMPLEMENTATION
#include "tld_doc.h"

int main(void) {
    tld_doc_answer *a = NULL;
    if (tld_doc_ask("how do I read a JSON string?", NULL, &a) != 0) return 1;
    fputs(a->text, stdout);
    tld_doc_answer_free(a);
    return 0;
}
```

The search is a word lookup over the corpus. The question's words (common words dropped,
endings such as -ing taken off) are matched where words of the manuals start, and the
entries are ranked by BM25, a match in a name counting three times. An identifier
(`tld_json_get_str`, or `tld_jsn_get_str` with a typo) puts its entry first, and a long
word found nowhere is searched again allowing an edit or two. The same question always
gives the same answer. The text starts with the facts of the search: which words of
the question occur in the manuals and which do not (`Not found: weather, paris`), so
the reader can judge whether the entries are relevant. It stays within a byte budget
(`.max_bytes`, 4096 by default), and declarations are never cut.

`tld_doc_manual(NULL)` returns the whole manual as one string instead, in the same
layout, for a prompt that should hold all of it (about 100 KB). Release it with
`free()`.

The interface is plain C: functions return 0 or non-zero (or `NULL`), and a file that
only includes `tld_doc.h` gets the `tld_doc_` names and nothing of `tld.h`. Only the one
file that defines `TLD_DOC_IMPLEMENTATION` includes `tld.h`.

`examples/tld_ask.c` (built as `build/tests/tld-ask`) is a command-line front end:
`tld-ask "how do I read a JSON string?"`, and `tld-ask -b 1500 -n 3 "..."` for the first
3 entries within 1500 bytes. The corpus is generated into `tld_doc.h` by the same command
that writes the manuals, and the test `docs-current` fails while it is out of date. The
design is in [docs/design/tld_doc-prd.md](docs/design/tld_doc-prd.md); `doc-eval` prints
the retrieval figures on the questions of `tests/doc/questions.tsv`.

## Documentation

The manuals are generated from the header comments by `tools/tlddoc.c`:

- [docs/tld_card.md](docs/tld_card.md): the rules of `tld.h` on one page (about 200 lines): the
  text to put in a coding agent's context, or to read first.
- [docs/tld.md](docs/tld.md): every public function, macro and type of `tld.h`, module by
  module, with an index.
- [docs/tld_cloud.md](docs/tld_cloud.md) and [docs/tld_doc.md](docs/tld_doc.md): the same for
  `tld_cloud.h` and `tld_doc.h`.

`CHANGELOG.md` lists what changed from the old tld, including every renamed function. To move a program from the old tld, run
`uv run python tools/migrate.py --write src/` on it, then build it and fix what the
migrator and the compiler report.

## Building and testing

`tld.h` is the library and the file to edit: the declarations of every module, then the
implementation in the same order, each module under a `---- name ----` banner. After a
change, build, regenerate the manuals and run the tests:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cmake --build build --target docs          # headers -> docs/*.md, corpus in tld_doc.h
ctest --test-dir build -j 8
```

The test `docs-current` fails while a manual or the corpus in `tld_doc.h` is out of date
or a public symbol has no doc comment; the comment convention is in
[docs/README.md](docs/README.md). The tests of the `ai_` calls run against
`tests/ai/mock_ollama.py`, those of `tld_cloud.h` against `tests/cloud/mock_anthropic.py`;
neither contacts a real server. Without libcurl, `tld_cloud.h`, its tests and its example are
left out of the build.
`tests/README.md` describes every test.

A run against the real models is manual, with no other model loaded (`ollama ps` shows
nothing):

```sh
ollama ps                                   # must list no model
build/tests/ai-hello                        # one call to the default LLM
TLD_AI_DB=build/live.cache build/tests/ai-triage -vv tests/ai/ticket.txt
TLD_AI_DB=build/live.cache build/tests/ai-par 4
ollama ps                                   # models unload after keep_alive (5 min)
```

## Licence

MIT; see `COPYING`.
