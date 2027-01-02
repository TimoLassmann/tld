# Design: paid cloud models for the ai module (tld_cloud.h)

Status: 2027-01-02, branch `feature/anthropic`. Built: all steps of section 14. API facts
are from the Claude API documentation read on that day (version `2026-10-21`); section 15
lists what could not be checked.

## 1. What is built

A program names a Claude model where it names an Ollama model today, and both work side by side:

```c
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"                       /* includes tld.h; link with -lcurl */

if (ai_cloud_use("anthropic", NULL) != TLD_OK) return 1;
const char *a = ai_text("Summarise: %s", doc);                                   /* local */
const char *b = ai_text_with(AI_OPTS(.model = "anthropic/claude-opus-5-6"), "Summarise: %s", doc);
if (ai_last()->cost.set) printf("$%.4f\n", ai_last()->cost.v);
```

| Where | What |
|---|---|
| `tld.h` | Routing by model prefix, neutral reply fields for usage, totals, four status codes, `ai_opts.prompt_cache`, internal hooks for batching. No provider's protocol. |
| `tld_cloud.h` | New optional single header. Layers: HTTP, keys, prices, provider description, Anthropic, batches. Needs libcurl. |

The **neutral format** is the Ollama `/api/chat` request and reply that `ai_send_fn` already
documents. A backend translates it; nothing else in tld.h learns a second format.

Not built: OpenAI, OpenRouter, Claude server tools, citations, fallbacks, fast mode, embeddings
or decisions by Claude. The Claude price list has no off-peak price; the batch discount is the
only one for work that can wait.

## 2. Routing (tld.h)

```c
/* name NULL, empty, longer than 31 or not [a-z0-9_-]: TLD_FAIL, AI_EARG. */
TLD_API int ai_backend(const char *name, ai_send_fn send, void *arg);
```

- A model `NAME/REST` whose `NAME` (up to the first `/`) is registered goes to that backend;
  `REST` may hold more slashes. Every other model takes today's path, unchanged, also one whose
  prefix is not registered.
- Registering a name again replaces it; `send == NULL` removes it. At most 16; one more is
  `AI_EARG`. The name is copied, `arg` is not. Registrations are separate from `ai_defaults`,
  which neither sets nor clears them.
- The table is guarded by `ai__cfg_mu`. A call copies its entry (name, send, arg) once, passes
  it down, and holds no lock while `send` runs. So a request under way keeps the old `send` and
  `arg`, which must stay valid until it returns: the rule `.send` has now.
- Internal: `static int ai__route(const char *model, ai__backend *out)`, 1 when routed.

| Setting | For a routed model |
|---|---|
| `ai_config.send`, `.host`, `TLD_AI_HOST` | Not used: the prefix wins. |
| `TLD_AI_LLM`, `ai_config.llm`, `.model` | May hold a routed name; precedence as today. |
| `GET /api/version`, `GET /api/tags` | Never asked. No Ollama server is needed. A wrong name is `AI_ENOMODEL` from the real request. |
| `TLD_AI_TIMEOUT` | Passed to `send`; bounds the call with its HTTP retries. |
| `TLD_AI_DB`, `TLD_AI_FRESH` | As today. A replay needs no key and no network. |
| process-wide `num_ctx` (environment, `ai_config`, its `.opts`) and `keep_alive` from `ai_defaults` | Not put in the request: they size the local server's memory. The same fields set on the call itself are sent, and the backend rejects them. |
| other `ai_defaults(.opts)` | Merged as today. `.temperature` there makes a Claude call fail with `AI_EARG`; the message says to set it on the calls to local models instead. |

Routed requests are `POST /api/chat`, `/api/embed` and `/v1/systemone`, with the full prefixed
name in `"model"`. In `ai__call`, a routed model skips `ai__host_ok`, `ai__server_up` and
`ai__model_info`. `ai_last()->host` is the backend's name.

**Cache key.** Still FNV-1a of endpoint, digest, body, then `#n`. For a routed model the digest
is the text `backend:NAME`. The key and bytes of every existing request stay as they are.

## 3. What the request carries

The neutral format already has most of it, so only one option is new.

| Need | Neutral field |
|---|---|
| maximum output tokens | `options.num_predict` (`ai_opts.num_predict`) |
| effort | `think`: `"low"`, `"medium"`, `"high"`, `"xhigh"`, `"max"`. `"true"` asks for thinking at the model's default effort, `"false"` for none. |
| prompt caching | new, below |

```c
    /* ai_opts, appended after on_text_arg */
    const char *prompt_cache;     /* models of a backend only: keep the prompt at the provider
                                     for "5m" or "1h"; "off" not. NULL: "5m" in a conversation,
                                     "off" in text and struct calls */
```

It is copied by `ai__opts_dup` and merged by `ai__merge`. It is not sent to a local server or
`.send`, which reuse prompts by themselves and charge nothing; the doc comment says so.

Core adds one **wire-only** member to the body given to a backend, after the key is computed (as
`"stream"` is handled today): `"prompt_cache":{"ttl":"5m","upto":"end"}`. It is in neither the key
nor the cache entry, since it changes the price and not the answer. `upto` is `"end"` for
conversations. For text and struct calls it is `"system"` when there is a system prompt (the part
calls share), else `"end"`. `"off"` adds nothing.

Like `.send`, a backend always sees `"stream":false`; a non-NULL `emit` says the call streams.

## 4. What the reply carries

Success (status 200). New members are optional, and core reads them from any reply:

```json
{"message":{"role":"assistant","content":"...","thinking":"...",
   "tool_calls":[{"function":{"name":"read","arguments":{}}}],
   "carry":{"by":"anthropic","data":[]}},
 "prompt_eval_count":2120, "eval_count":503,
 "usage":{"cache_read_tokens":1800,"cache_write_tokens":248,"cost_usd":0.0123}}
```

`prompt_eval_count` is the whole prompt, cached parts included. No `cost_usd`: cost unknown.

Failure (any other status). `usage` and the counts may be there, because a failed request can
still cost money:

```json
{"error":"HTTP 429 rate_limit_error: ... (request req_011)", "reason":"limit"}
```

| `reason` | Status | Meaning |
|---|---|---|
| `argument` | `AI_EARG` | the provider cannot take this request |
| `no_model` | `AI_ENOMODEL` | |
| `unreachable` | `AI_ENOSERVER` | no connection was made |
| `auth` | `AI_EAUTH` new | no key, key refused, no permission, billing problem |
| `limit` | `AI_ELIMIT` new | rate limit, spend limit, overload |
| `refused` | `AI_EREFUSED` new | the model declined |
| `length` | `AI_ELENGTH` new | cut off at the output or context limit |
| none, or another | `AI_EHTTP` | |

The new codes go after `AI_ECANCEL`, in this order. `reason` is read for backends only, so
`.send` behaves as before. The message is `NAME: ` and the error text, without a path.

**Carry.** `ai_chat` stores the assistant message whole, so `carry` comes back in later requests
untouched. When `ai_chat_run` copies the messages it leaves out a `carry` whose `by` is not the
backend of this request, so one provider's data never reaches another provider or a local server.
`ai_chat_msg` does not show it: a conversation rebuilt from parts has no thinking, which is valid.

### Usage in the program

```c
/* ai_info, appended */
    long   cache_read_tokens;     /* of prompt_tokens: read from the provider's prompt cache */
    long   cache_write_tokens;    /* of prompt_tokens: written to it */
    ai_f   cost;                  /* US dollars, estimated from list prices. Not set: unknown,
                                     or a local server. 0 when from_cache */

typedef struct {
    long requests, failed;        /* requests sent; of these, the ones without a usable answer */
    long replays;                 /* answered from TLD_AI_DB */
    int64_t prompt_tokens, output_tokens, cache_read_tokens, cache_write_tokens;
    double cost;                  /* dollars, of the requests whose cost is known */
    long unpriced;                /* requests to a backend whose cost is not known */
} ai_totals;
TLD_API ai_totals ai_total(void);      /* of the process, all threads */
TLD_API void ai_total_reset(void);
```

- Core adds to the totals once per request (`static void ai__count(...)`, own mutex), in
  `ai__call`, for success, failure and cancellation. A call that ends before its request (no
  server, a model that is not installed) does not count. An `ai_fill` of three attempts counts three.
  A reply that does not fit is a request that was answered; `failed` counts `ai__call` failures.
- A failure without `usage` adds to `failed` only. With tokens and no `cost_usd` it also adds to
  `unpriced`.
- `ai_last()` describes the last attempt, also a failed one. A replay keeps the stored token
  counts and sets `cost` to 0, whatever `cost_usd` the stored reply has; it adds to `replays` only.

## 5. Retries: each one can cost money

| Retry | Who | When |
|---|---|---|
| HTTP | tld_cloud.h | A complete error reply of status 429, 500, 502, 503 or 529, or no connection. At most 2 more attempts. Waits `retry-after`, else 0.5 s doubling, with jitter. Gives up at once when the wait does not fit in the timeout, or on a spend limit. The provider's retry header, when there is one, overrides the status list, but not the next row. Such a reply reports no tokens; it is taken as not billed. |
| never | tld_cloud.h | A request that may have been processed: timeout or broken connection after it was sent, 408, 504, a stream that breaks or has an error event. |
| does not fit | `ai_fill`, `ai_chat_run` | As today, `max_retries` (default 2): not JSON, wrong type, bounds, unknown tool, failed schema enforcement. **Each is a full paid request**, counted in the totals. |

So for a routed model the loops in `ai__fill_run` and `ai_chat_run` end when the request itself
failed (no reply from `ai__call`): another attempt at a refusal, a bad key or a cut-off reply
only costs more. Local models keep today's loops.

## 6. tld_cloud.h: public part

Conventions of `tld_doc.h`, but the plain include needs `ai_opts` and includes `tld.h`. One .c file
defines `TLD_CLOUD_IMPLEMENTATION`; `tld.h` may be implemented in another file, so the cloud code
uses only public names of tld.h and the exported `ai__` hooks of section 11. Only the
implementation includes `<curl/curl.h>`. Names are `ai_` / `ai__` and `TLD_CLOUD_`.

```c
#define TLD_CLOUD_VERSION "0.1.0"

typedef struct {
    const char *base_url;   /* tests only: "http://127.0.0.1:PORT". Loopback addresses only */
} ai_cloud_config;

/* Make the models "NAME/..." of a built-in provider usable ("anthropic"). Reads no key and
 * sends nothing. Calling again replaces the configuration. Unknown name, bad base_url: AI_EARG. */
TLD_API int ai_cloud_use(const char *name, const ai_cloud_config *c);

/* Wipe the keys held in memory; the next request reads them again. */
TLD_API void ai_cloud_forget_keys(void);

/* Dollars per million tokens. Rows of one model differ in .above: a row holds for prompts of
 * more than .above tokens, and the largest that applies counts. */
typedef struct {
    const char *model;      /* "anthropic/claude-opus-5-6"; also matches a dated name, -YYYYMMDD or -YYYY-MM-DD */
    long   above;
    double input, output, cache_read, cache_write, cache_write_long;
    double batch;           /* factor for batches, 0.5; 0: no batch price, cost unknown */
} ai_price;

/* Use these n rows for the models they name, in place of all rows those had. Copied. */
TLD_API int ai_price_set(const ai_price *rows, int n);
```

`ai_cloud_use` keeps one static `ai__cloud` per provider (so `arg` is always valid) and calls
`ai_backend`. A replaced `base_url` is kept until exit, since a request may be reading it.

## 7. HTTP layer

```c
typedef struct { char *s; size_t n; } ai__secret;             /* wiped by ai__secret_wipe */
typedef struct {
    const char *method, *url, *body; size_t nbody;            /* body NULL: GET */
    const char *const *headers, *const *more;                 /* "name: value", NULL at the end */
    const char *auth_header, *auth_prefix; const ai__secret *key;
    const char *content_type;
    const char *retry_header;                                 /* of a reply: true or false, or NULL */
    double deadline;                                          /* ai__cloud_now() clock */
    int once;                                                 /* it makes something that must not exist twice */
    int (*line)(void *arg, const char *s, size_t n);          /* each line of a 200 body, or NULL */
    void *arg;
} ai__http_req;
typedef struct {
    int status;              /* 0: no reply */
    int sent;                /* 0: certainly nothing was sent; 1: it may have been processed */
    int hopeless;            /* another attempt would end the same way (a bad certificate) */
    int timeout, nomem;
    double retry_after;      /* seconds, -1 none */
    int should_retry;        /* of the header the provider names: 1, 0, -1 absent */
    int64_t ahead;           /* what the clock here is ahead of the Date of the reply */
    tld_strbuf *body;        /* whole body; empty when line took it */
    char why[256];
} ai__http_res;
static void ai__http_once(const ai__http_req *q, ai__http_res *r);

/* Lines -> events, per the SSE rules: "event:", "data:" (several joined by \n), ":" comments,
 * CRLF, a blank line ends the event. fn: 0 go on, 1 the stream is complete, -1 failed. */
typedef struct ai__sse ai__sse;
static int ai__sse_line(void *sse, const char *s, size_t n);
```

`ai__http_once` makes one attempt and knows no provider; `ai__cloud_http` in the provider layer adds the
headers, the key and the HTTP retries of section 5.

- Easy handles come from a pool (mutex, per pid, at most 16 idle) to reuse connections;
  `curl_global_init` under `pthread_once`. `CURLOPT_NOSIGNAL` 1, `curl_easy_reset` before pooling.
- Peer and host verification on. `CURLOPT_FOLLOWLOCATION` 0: a 3xx is an error. Protocols limited to
  https, or to http for a loopback base. Never `CURLOPT_VERBOSE`. Netrc off. A proxy from the
  environment is used for https (the tunnel sees no key); for a loopback base the proxy is `""`.
- A base override must be `http://` or `https://` with a literal host in 127.0.0.0/8 or `[::1]`.
  The name `localhost` is refused: it can be made to resolve elsewhere. The key
  found as in section 8 is sent there, so tests must set a fake one.
- `sent` is 0 for failures to resolve, connect or complete TLS, and when
  `CURLINFO_REQUEST_SIZE` is 0. Otherwise 1.
- libcurl resends by itself when a reused connection was dead. A request with `once` gets a
  fresh connection, and is tried again only after 429 and 529: for batch creation.
- `http://` to any other than a loopback address is refused here too, whatever the caller did. A server
  that stays silent on an open connection after the last event is waited for about 1 s.
- Connecting: at most 10 s. A reply over 512 MB is refused, except when `line` takes it.

## 8. Keys

`static int ai__key_get(const char *name, const char *env, double end, ai__secret *out, ai__err *e)` copies the key for one request. Order:

1. The provider's variable (`ANTHROPIC_API_KEY`), when set and not empty.
2. `TLD_AI_KEY_CMD`, run by `/bin/sh -c` with `TLD_AI_KEY_FOR=anthropic` in its environment, so that
   one command can serve several providers. Output is read with `read()` from a pipe (no stdio buffer),
   up to 4096 bytes; one final newline is dropped. stdin is `/dev/null`, stderr is the program's.
   It gets 60 s (a keychain may ask the user). Example for macOS:
   `security find-generic-password -s "$TLD_AI_KEY_FOR" -w`.

No key, a failed command, or a key with a byte outside `!`..`~`, or `"` or `\` (JSON would write them in another
way, out of reach of the redaction below), is `AI_EAUTH`. Threads that wait while one runs the command share its failure; no mutex is held meanwhile, so the program can end. The message names the
variable and the command's exit status, never its output. The key is read at the first live
request and kept in memory; a 401 drops it, so that the next call reads it again. There is no
function that takes a key.

The key is in the auth header only, and nothing logs headers. Before an error text leaves
the HTTP layer, any occurrence of the key in it becomes `[key]`, and so does one in a line of a 200 reply
(an error event, a result of a batch), unless the key is shorter than 16 bytes, when it could be a word. Library copies (command output, stored
key, header line) are wiped through a volatile pointer after use, at exit, and by
`ai_cloud_forget_keys`.

Limits the manual states: an environment variable is visible to the user's other processes and is
inherited by children; libcurl and the TLS library keep copies that are not wiped; a core
dump or swap may hold a key; the command itself is visible in `ps`, so a key must not be written in it.

A provider can name variables that become headers of every request (`env_headers`): for Anthropic
`ANTHROPIC_WORKSPACE_ID`, which a key scoped to the organization needs. A value with a byte outside
`!`..`~` is `AI_EARG`.

`TLD_AI_KEY_CMD` is one command for all providers, so every example uses `$TLD_AI_KEY_FOR`. One that does not
would give the Anthropic key to the next provider: before a second one ships, decide whether each gets a
command variable of its own.

## 9. Prices

```c
typedef struct {
    long input, output, cache_read, cache_write, cache_write_long;   /* input: the uncached part */
    int batch;
    double factor;          /* surcharge by the provider, normally 1 */
    ai_f cost;              /* dollars the provider reported: used as it is */
} ai__used;
/* t: the nt built-in rows of the provider. Not set: unknown */
static ai_f ai__price(const ai_price *t, int nt, const char *model, const ai__used *u);
```

Prompt length = `input + cache_read + cache_write + cache_write_long`; it picks the row. Cost =
sum of tokens times price / 1e6, times `factor`, times `batch` for a batch. `model` is the
requested name. Exact name first, then without a final `-` and 8 digits. No row: unknown, never 0.

Built-in rows, list prices of 2027-01-02, `batch` 0.5. 5-minute writes are 1.25 and 1-hour writes
2 times input:

| Model (`anthropic/claude-...`) | input | output | cache read |
|---|---|---|---|
| `fable-5-2`, `mythos-5-2` | 8 | 40 | 0.20 |
| `fable-5-1`, `mythos-5-1` | 10 | 50 | 0.25 |
| `fable-5`, `mythos-5` | 10 | 50 | 1 |
| `opus-5-6`, `opus-5-5` | 4 | 20 | 0.20 |
| `opus-5`, `opus-4-8`, `opus-4-7`, `opus-4-6`, `opus-4-5` | 5 | 25 | 0.50 |
| `sonnet-5-6`, `sonnet-5-5` | 2 | 10 | 0.10 |
| `sonnet-5` | 2 | 10 | 0.20 |
| `sonnet-4-6` | 3 | 15 | 0.30 |
| `haiku-5-5`, up to 100,000 prompt tokens | 0.10 | 0.50 | 0.01 |
| `haiku-5-5`, `above` = 100000 | 0.50 | 2.50 | 0.05 |
| `haiku-4-5` | 1 | 5 | 0.10 |

The doc comment says: an estimate at list prices on that date, without tax, contracts or credits;
the provider's bill is what counts.

## 10. Providers

```c
typedef struct { int status; int retry; char msg[400]; } ai__err;    /* status: an AI_ code */

typedef struct {                     /* one request, as the translators see it */
    const char *model;               /* without the prefix */
    int has_format;                  /* a schema was sent */
} ai__ask_info;

typedef struct {                     /* what a translator makes of a native reply */
    tld_json_obj *message;           /* neutral "message", with "carry" */
    ai__used usage; int has_usage;  /* also set when the translator fails */
} ai__answer;

typedef struct ai__provider {
    const char *name;                /* "anthropic": the model prefix, and carry.by */
    const char *base_url;            /* "https://api.anthropic.com" */
    const char *key_env;
    const char *auth_header, *auth_prefix;    /* "x-api-key", "" */
    const char *const *headers;      /* fixed headers */
    const char *retry_header;        /* says true or false, or NULL */
    const char *chat_path;
    const ai_price *prices; int nprices;

    /* Neutral request -> native body; stream: ask for a stream. TLD_OK or TLD_FAIL with *e. */
    int (*request)(const tld_json_obj *neutral, const ai__ask_info *q, int stream,
                   tld_json_obj **native, ai__err *e);
    /* Complete native reply -> neutral. Used for streams (after the last event) and batches. */
    int (*reply)(const tld_json_obj *native, const ai__ask_info *q, ai__answer *a, ai__err *e);
    /* One stream event: builds *native, the reply that came without streaming, and gives
     * text to emit. 0 go on, 1 complete, -1 failed or cancelled. */
    int (*event)(tld_json_obj **native, const char *event, const char *data,
                 ai_text_fn emit, void *emit_arg, ai__err *e);
    /* An error body (HTTP status, or 0 for one inside a stream or batch). */
    void (*error)(int status, const char *body, ai__err *e);
    const ai__batch_ops *batch;      /* NULL: no batches */
} ai__provider;

typedef struct { const ai__provider *p; const char *base; } ai__cloud;
static int ai__cloud_send(void *arg, const char *method, const char *path, const char *body,
                          double timeout, ai_text_fn emit, void *emit_arg,
                          int *status, char **reply);      /* the generic ai_send_fn */
```

`ai__cloud_send` is the only `ai_send_fn`. It parses the body, answers `/api/embed` and
`/v1/systemone` with reason `argument` ("anthropic has no embedding models; name a local one in
.model or TLD_AI_EMBEDDER"), translates, sends, prices, and writes the neutral reply. It always
returns 0 with a status and JSON. **Every live chat request streams on the wire**, with or without
`emit`: long replies then do not sit on a silent connection, and there is one code path. The
`native` under construction is a `tld_json_obj`; `event` may keep helper members in it under names
starting with `.` and removes them at the end. If a stream fails or `emit` cancels it
(the connection is closed, status 499), `ai__cloud_send` still reports the token counts found in
`*native`, without a cost. Core reads them before it reports `AI_ECANCEL`.

Shared helpers for translators: `ai__call_ids` (walks the messages and pairs each tool result with the
call it answers, by position, which `ai_chat_result` guarantees) and `ai__schema_edit`.

### Anthropic, request

`POST /v1/messages`, headers `anthropic-version: 2026-10-21`, `x-api-key`.

| Neutral | Messages API |
|---|---|
| `system` message | `system`, one text block |
| `num_predict` | `max_tokens`; 16000 when unset; below 1 is `AI_EARG` |
| `stop` | `stop_sequences` |
| `think` a level | `thinking:{"type":"adaptive","display":"summarized"}`, `output_config.effort` |
| `think` `"true"` / `"false"` / unset | the same without effort / `{"type":"disabled"}` / nothing sent |
| `format` | `output_config.format:{"type":"json_schema","schema":...}` |
| `tools` | `{"name","description","input_schema"}`, schema unchanged, not `strict` |
| `images` | base64 `image` blocks before the text; type from the first bytes (PNG, JPEG, GIF, WebP), else `AI_EARG` |
| assistant with `carry` | `content` = `carry.data`, as it is |
| assistant without | `text` block unless empty, then `tool_use` with ids `call_M_I` (message and call index) |
| run of `tool` messages | one `user` message of `tool_result` blocks with the matching ids |
| `prompt_cache` `"system"` | `cache_control` on the system block |
| `prompt_cache` `"end"` | top-level `cache_control`, and on the system block, same `ttl` (`"1h"` only when asked) |
| any other member of `options`, `keep_alive`, unknown `ttl` | `AI_EARG` naming it |

- `temperature`, `top_p` and `top_k` are refused for every model by this API version, so the check
  is local. What depends on the model (`"false"` for thinking, an effort it lacks) is
  not kept in a table: the API's 400 becomes `AI_EARG` with its message.
- Schema of `format`: every object gets `"additionalProperties":false`; `maxLength` and `maxItems`
  are removed; `minItems` above 1 becomes 1. The prompt of `ai_fill` still holds the full schema, and
  tld checks the reply.
- Tools are not `strict`: newer models may then drop a call that does not match without an error,
  and tld checks arguments anyway.
- History is append-only because the translation of a message depends only on it and earlier ones. A
  program that adds a tool, or changes the system prompt through `ai_defaults`, after a reply with
  thinking gets a 400 from recent models; the manual says so, and that a new conversation built with
  `ai_chat_msg` gets out of it.

### Anthropic, reply

`content` text blocks joined give `content`; `thinking` texts joined give `thinking`; `tool_use`
blocks give `tool_calls`. `carry.data` is the `content` array with every block as received, unknown
types and empty thinking texts included. Usage: `input_tokens`, `output_tokens`,
`cache_read_input_tokens`, and `cache_creation.ephemeral_5m_input_tokens` / `ephemeral_1h_input_tokens`
(`cache_creation_input_tokens` counts as 5-minute when the split is missing). `inference_geo` `"us"`
is factor 1.1.

| `stop_reason` | Result |
|---|---|
| `end_turn`, `stop_sequence`, `tool_use` | reply |
| `max_tokens`, `model_context_window_exceeded` | `length`. The message names `.num_predict`. Never run a tool of it. |
| `refusal` | `refused`, with `stop_details.category`. Cost 0 when no output was made and the category is null, `cyber`, `cryptanalysis` or `general_harms`. |
| `schema_enforcement_failed` | with a format: a 200 with empty content, which does not fit and is retried; else `AI_EHTTP` |
| anything else | `AI_EHTTP`, naming it |

Stream events: `message_start`, `content_block_start`, `_delta` (`text_delta`, `thinking_delta`,
`signature_delta`, `input_json_delta`), `_stop`, `message_delta` (stop reason; usage is cumulative
and replaces), `message_stop` (complete), `error`. Others are ignored; an unknown *delta* type fails,
as the block could not be sent back. A stream that ends without `message_stop` is `AI_EHTTP`.

| HTTP | Status |
|---|---|
| 400, 413 | `AI_EARG`; `AI_ELIMIT`, not retried, for a spend limit the user set; `AI_EAUTH` for a workspace that is missing or wrong |
| 401, 402, 403 | `AI_EAUTH` |
| 404 | `AI_ENOMODEL`; `AI_EAUTH` for an unknown workspace |
| 429, 529 | `AI_ELIMIT`, with the seconds of `retry-after`. Code `enforced_spend_limit_reached` is not retried. |
| other | `AI_EHTTP` |

Branch on status, `error.type` and `error.details.error_code`, and on the start of the message only for the spend limit and
the workspace, which the documentation tells apart in no other way. Put
`request_id` in the text.

## 11. Batches

```c
typedef struct ai_batch ai_batch;
typedef struct {
    int total, queued, sent, unknown, done, failed;   /* unknown: see Crash safety */
    ai_f cost;                                        /* of collected answers; unset if any is unknown */
} ai_batch_counts;

TLD_API ai_batch *ai_batch_open(const char *path);    /* the batch file; created, or continued */
TLD_API void ai_batch_close(ai_batch *b);             /* the work goes on at the provider */

/* Queue what ai_text_with / ai_fill_with would send. Returns the entry's number, from 0, or -1.
 * A request the file had when it was opened gives that entry's number and queues nothing. */
TLD_API int ai_batch_text(ai_batch *b, const ai_opts *o, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));            /* and a macro that wants a literal fmt */
TLD_API int ai__batch_fill(ai_batch *b, const ai_opts *o, const ai_type *t, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
#define ai_batch_fill(b, o, T, ...) \
    (AI__LITERAL(__VA_ARGS__), ai__batch_fill((b), (o), T##__type(), __VA_ARGS__))
TLD_API int ai_batch_submit(ai_batch *b);             /* send all queued entries */
TLD_API int ai_batch_collect(ai_batch *b, ai_batch_counts *n);   /* ask once, fetch what is ready */
TLD_API int ai_batch_wait(ai_batch *b, double seconds, ai_batch_counts *n);
TLD_API const char *ai_batch_get(ai_batch *b, int i); /* text of entry i */
/* ai_batch_get_fill(b, i, &s, T): fill s, a struct T, from entry i. TLD_OK or TLD_FAIL. */
TLD_API int ai__batch_get_fill(ai_batch *b, int i, void *out, const ai_type *t);
#define ai_batch_get_fill(b, i, out, T) \
    ai__batch_get_fill((b), (i), AI__CHECK(out, T), T##__type())
TLD_API int ai_batch_again(ai_batch *b, int i);       /* queue a failed or misfitting entry again */
TLD_API int ai_batch_cancel(ai_batch *b);
```

A program run again from the start does the right thing: `open`, the same `text`/`fill` calls,
`submit`, `wait`, `get`. Nothing is paid twice, and the numbers are the same.

- The model must be routed to a cloud provider with `batch` operations, and `ai_cloud_use` must have been
  called for it, else `AI_EARG`. `.on_text` is `AI_EARG` too; there is no function for conversations. Entries
  of several providers may share a file.
- A request is translated when it is queued, so an option the provider does not take fails at once.
- The n-th identical request *since this open* is the n-th entry of the file with that key. After the last one a new
  entry gets the next free `#n`. If `TLD_AI_DB` has that (and not `.fresh`) it is done at cost 0, else queued.
- `submit` first settles chunks that are unknown (see Crash safety), then sends. It splits by the provider's limits (Anthropic: 100,000 requests, 256 MB) into *chunks*.
- `wait` polls after 1 s, doubling to 60 s. TLD_OK when nothing is queued, sent or unknown;
  at the time limit TLD_FAIL with `AI_EHTTP`, and the work goes on. No connection, a rate limit and
  `AI_EHTTP` are waited out; a refused key, a full disk, or entries that are only queued end it at once.
- `get` before the answer is there is `AI_EARG`. It sets `ai_last()` with tokens and the batch cost.
- Use a handle from one thread at a time.

| Outcome | What happens |
|---|---|
| answer | Stored in `TLD_AI_DB` (when on) under the key an ordinary call uses, and in the loaded cache, so a later call in this process replays it too. |
| answer that does not fit the struct | Stored too, as ordinary misfits are. `get_fill` is `AI_ESCHEMA` or `AI_EPARSE`. A later `ai_fill` replays it, then asks live as attempt 2. `again` uses the next `#n` that neither the file nor the cache has. |
| refused, cut off | Paid, no answer: entry failed, not in the cache. `again` keeps the key. |
| errored, expired, cancelled | Not billed. Entry failed (expired `AI_EHTTP`, cancelled `AI_ECANCEL`, errored by its type), not in the cache. `again` keeps the key. |
| no result, or one that cannot be read | Entry failed with `AI_EHTTP`; the cost of the file is then not set. |
| results gone (29 days) | Entry failed, and the message says it was paid. |

Nothing is ever resubmitted without `ai_batch_again`. Collected answers are added to `ai_total()` once.

### Batch file

JSON lines, only appended, mode 0600 (it holds prompts and answers, never a key). Locked with
`flock(LOCK_EX | LOCK_NB)` while open, and not usable in a forked child; a second open is `AI_EIO`. A cut-off last
line is removed. A damaged line elsewhere is `AI_EPARSE`, as to go on without it could pay twice.

```
{"t":"open","v":1}
{"t":"add","i":0,"type":"fix","key":"0123456789abcdef#1","digest":"backend:anthropic",
 "model":"anthropic/claude-opus-5-6","endpoint":"/api/chat","request":{},"prompt_cache":{}}    (no "type": text; "reply" when the cache had it)
{"t":"sending","chunk":"NONCE","provider":"anthropic","base":"https://...","at":1798912345,"until":1798912646,"i":[0,1]}
{"t":"sent","chunk":"NONCE","id":"msgbatch_..."}
{"t":"notsent","chunk":"NONCE","why":"..."}
{"t":"result","i":0,"reply":{}}                       (neutral, success or failure; "unpriced":true when
                                                       it may have been paid and nobody knows)
{"t":"ended","chunk":"NONCE"}
{"t":"again","i":0,"key":"0123456789abcdef#2"}
```

`NONCE` is 16 random hex digits (`/dev/urandom`); the custom id of entry i is `NONCE-i`.

### Crash safety

1. `sending` is written and synced to disk (`F_FULLFSYNC` where there is one) *before* the request.
2. A success writes `sent`. A complete error reply of 4xx (not 408) or 529, or `sent == 0`, writes `notsent`, and
   the entries are queued again. Creation is retried automatically only after 429 or 529.
3. Anything else (timeout, broken connection, 5xx, crash, a cut-off `sent` line) leaves the chunk
   **unknown**. Its entries are never sent again until the next `collect`, `wait` or `submit` has settled it with `find`:
   - It lists the provider's batches back to 24 h before `at`, by the clock here: the `Date` of the list says how far
     the provider's differs. Candidates have as many
     requests as the chunk. An ended one is checked by the custom ids in its results: ours gives `sent`.
   - A candidate still running cannot be told apart, so the chunk stays unknown until it ends.
   - No candidate left and at least 10 minutes since `until`, when the attempt was over by its time limit: `notsent`.
   - More than 29 days since `at`: the entries fail, "may have been charged for".
4. Answers go to the cache first, then `result` to the file. A crash between them fetches them again
   and writes the same cache key twice, which is harmless.

The API has no idempotency key for creation, which is why this is needed. Left over: deleting the batch
file, or putting the same request in two files, a key of another
workspace (which does not list the batch), or moving the clock by more than a day after an interrupted submission, pays twice. The manual says so. `base` in the file is only
compared with the one in use: the key never goes to an address that a file names.

### Provider operations and core hooks

```c
typedef struct { const char *id; const char *native; size_t n; } ai__batch_item; /* JSON text, n bytes */
typedef struct {
    int ended;                       /* the results are there */
    int gone;                        /* they were, and are not any more */
} ai__batch_state;
/* kind: 0 a native reply, 1 an error body, 2 expired, 3 cancelled. Non-zero: stop. */
typedef int (*ai__batch_result_fn)(void *arg, const char *id, int kind, const tld_json_obj *native);
typedef struct {
    int max_requests;
    size_t max_bytes;                /* of the native requests, with AI__BATCH_ITEM bytes for each */
    double keep;                     /* seconds for which results can be fetched */
    /* Make a batch, within so many seconds. On failure *sent is 1 when it may have been made all the same. */
    int (*submit)(const ai__cloud *c, const ai__batch_item *it, int n, double seconds, char id[128], int *sent, ai__err *e);
    int (*state)(const ai__cloud *c, const char *id, ai__batch_state *s, ai__err *e);
    /* Hand each result to fn, in any order. What cannot be read is left out. */
    int (*results)(const ai__cloud *c, const char *id, ai__batch_result_fn fn, void *arg, ai__err *e);
    /* Look for the batch of n requests whose ids start with nonce, made between from and to (as of
     * time() here, what the provider's clock differs is for find to know): 1 and its id, 0 the provider has none, 2 it cannot be told yet, -1 with *e */
    int (*find)(const ai__cloud *c, const char *nonce, int n, int64_t from, int64_t to, char id[128], ai__err *e);
    int (*cancel)(const ai__cloud *c, const char *id, ai__err *e);
} ai__batch_ops;
```

Anthropic: `POST /v1/messages/batches` with `{"requests":[{"custom_id","params"}]}`;
`GET .../ID`, `GET .../ID/results` (built from the id, not from `results_url`, so the key goes to
our host only; read line by line), `POST .../ID/cancel`, `GET ...?limit=1000&after_id=`.

Hooks in tld.h, exported, undocumented, next to `ai__fill`. `ai__ask_make` shares the code that builds
the request and key with `ai__chat`, so the two cannot differ:

```c
typedef struct {
    char base[24];                   /* the key without "#n" */
    char *endpoint, *model, *digest, *body, *prompt_cache;    /* malloc'd; prompt_cache may be NULL */
    int fresh;
} ai__ask;
TLD_API int  ai__ask_make(const ai_opts *o, const ai_type *t, const char *prompt, ai__ask *out);  /* t NULL: text */
TLD_API void ai__ask_free(ai__ask *a);
TLD_API int  ai__ask_cached(const ai__ask *a, int n, char **reply);      /* 1 found, 0 not, -1 */
TLD_API int  ai__ask_store(const ai__ask *a, int n, const char *reply);  /* file and loaded cache */
TLD_API int  ai__ask_read(const ai__ask *a, const char *reply, int replay, const ai_type *t, void *out,
                          const char **text);         /* neutral reply, also a failure -> text or
                                                         struct, ai_last(); replay: cost 0 */
TLD_API int  ai__ask_count(const char *reply);        /* into the totals */
/* make, store, read, count: TLD_OK or TLD_FAIL. cached ignores .fresh: the caller looks at it.
 * store fails when the entry cannot be written, where an ordinary call only warns. */
TLD_API int  ai__set_error(int status, const char *fmt, ...);            /* -1; AI_OK clears */
```

## 12. Check: an OpenAI-style provider, and OpenRouter

Their details here are from memory and are to be checked when they are built.

| Difference | Covered by |
|---|---|
| `Authorization: Bearer KEY` | `auth_header`, `auth_prefix` |
| SSE without event names, ended by `data: [DONE]` | `event` gets `""` as the name and returns 1 at `[DONE]`. The SSE layer knows neither. |
| Usage in a last chunk, when asked for | the translator asks; `event` merges it |
| Tool arguments as a JSON string, in pieces by index | `event` joins, `reply` parses. Bad JSON there is a reply that does not fit: a 200 whose `arguments` is not an object, which core retries |
| One `tool` message per result, with an id | `ai__call_ids` |
| Strict schemas want every member required | the translator edits the schema, and drops nulls of optional members from the reply |
| No cache marker; cached tokens reported within the prompt count | `"prompt_cache"` is accepted and adds nothing; `reply` subtracts for `ai__usage.input` |
| OpenRouter reports dollars | `ai__usage.cost`, which wins over the price table |
| OpenRouter names, `openrouter/anthropic/claude-...` | routing splits at the first `/` only |
| OpenRouter: an error inside a 200 | `reply` and `event` may fail with an `ai__err` |
| Reasoning data to send back | `carry` |
| Batch by file upload, two result files | `submit` uploads then creates; `results` reads both files. The upload needs a multipart body: `content_type` and `body` of `ai__http_req` are enough. |
| Batch metadata can hold the nonce | `find` gets simpler |
| No batches (OpenRouter) | `batch` NULL |
| Embeddings (OpenAI) | not covered: `ai__cloud_send` refuses them for every provider. Add a path and a pair of translators to the struct then; NULL is today's refusal |
| A batch that fails as a whole, as in the provider's validation | not covered: its requests end as "no readable answer, may be charged". Add an `ai__err` and whether it was charged to `ai__batch_state`, for `ai__batch_finish` |
| A provider outside `tld_cloud.h` | not meant: providers are in this file and in the table `ai__providers` |

An OpenAI provider is thus one `ai__provider`, four translators, five batch operations, price rows and a
line in the table of `ai_cloud_use`; OpenRouter is a second description sharing the translators. The
walk-through is why `auth_*` are data, `event` decides the end, `ai__usage` has `cost`, and `submit`
works above the HTTP layer. Nothing else is generalised.

A test greps tld.h and every layer but Anthropic's (marked by `/* ---- cloud: anthropic ---- */`
banners) for `anthropic`, `claude`, `x-api-key` and the field names above. Doc comments and the one line of the
provider table are exempt.

## 13. Build

- `find_package(CURL)`. Found: `tld-cloud` (static library), the `cloud-*` tests and the example. Not found:
  a `message(STATUS ...)` that says so.
- `.gitignore`: `!tld_cloud.h`. `tools/tlddoc.c` gets a third header and `docs/tld_cloud.md`; the corpus
  of `tld_doc.h` still covers `tld.h` only. CI images get the libcurl development package.
- C11, `-Wall -Wextra -Werror -pedantic`; libcurl 7.68 or later (`CURLOPT_PROTOCOLS_STR` from 7.85, else
  `CURLOPT_PROTOCOLS`).

## 14. Tests each step adds

No test contacts a provider. `tests/cloud/run.sh` always sets a fake `ANTHROPIC_API_KEY` or unsets it,
unsets `TLD_AI_KEY_CMD`, sets `TLD_AI_HOST` to a closed port, and passes `base_url` of
`tests/cloud/mock_anthropic.py`. The mock checks each request as the API would (unknown members, sampling
options, tool result ids, thinking blocks unchanged) and answers 400 otherwise.

**Step A, core (tld.h).** `tests/ai/backend.c`, no curl:
- routing: first `/`, unregistered prefix, replace, remove, limit, bad names; wins over `.send`; no
  socket opened with no server there
- bodies and keys of all existing requests byte for byte as before (fixed expected keys), and the
  golden body of a routed call; `prompt_cache` is not in the key or cache line; process-wide `num_ctx` and
  `keep_alive` are left out, per-call ones are in
- each `reason`; no retry after a failed request, retry after a misfit; the same for conversations
- usage, cost, unknown cost; totals with failed and retried attempts, replays, cancellation, 8 threads
- `carry` comes back unchanged, is left out for another backend, survives a replay
- `ai__ask_*`: key equals the one of the ordinary call; store, then replay
- update `status_name.h` and the last-member check in `stream.c`; `oom-ai` scenarios; `null`; `ai-tsan`

**Step B, HTTP, keys, prices.**
- SSE: split at every byte, CRLF, comments, several `data:`; a fuzz target (`fuzz_cloud.c`, with the translators)
- retries: each status, `retry-after` obeyed and too long, retry header, count of requests seen by the
  mock; none after a timeout or a broken body
- 302 not followed; `http://` to a non-loopback host and `localhost` refused; self-signed https refused
- keys: variable, command, order, failure, timeout, control bytes, re-read after 401; the fake key is in no
  output, error, cache file, batch file or argv, also when the server echoes it
- prices: every row, both writes, Haiku at 100,000 and 100,001 with cached tokens counted, batch, factor,
  reported cost, dated names, unknown model, `ai_price_set`

**Step C, Anthropic.**
- golden request for every row of the table in section 10; each refused option
- every stop reason, HTTP error and stream error; error event before and after text; missing `message_stop`
- text, struct, conversation with two parallel calls, over three turns: history is a prefix of the next
  request, blocks unchanged, results in one message; numbers and empty objects in tool input survive
- streaming equals not streaming; cancel; local and Claude models in one program and under `ai_parallel`
- embeddings and decisions fail clearly; no message names a field the user did not set
- `oom-cloud`, thread sanitizer, the layer grep, `single-header-cloud` (two files, strict C11)

**Step D, batches.**
- text and struct, results out of order, collect after restart, same program twice sends one batch
- cache: an ordinary call replays; misfit then live second attempt; expired, errored, refused, cancelled; `again`
- crash (child killed) at each journal write and between request and reply; 500, timeout and dropped
  connection on creation, with and without the batch existing; same-sized foreign batch running and
  ended; 10 minute rule (edit `at` in the file). The mock counts creations: never two for one chunk.
- cut-off last line at every byte; second open; splitting by count and size; cost at half price, counted once

**Step E, documentation.** Top comment of tld.h (CLOUD MODELS, ENVIRONMENT, CACHE AND REPLAY), manual of
tld_cloud.h, README, CHANGELOG, an example, CI; the examples compile (`doc-examples`).

## 15. Limits and open points

- Not tried against the real API, by rule. First live use should be one cheap request per feature.
- tld_json reads integers above 2^53 as doubles. A tool call with such a number would be sent back
  changed, and a recent model may reject the history. A reply with `\u0000` does not parse (`AI_EPARSE`).
- Caching looks back 20 blocks, so a turn with very many parallel calls can miss the cache, and prompts
  below the model's minimum are not cached. Both are silent; `cache_read_tokens` shows them.
- A conversation of one turn pays 1.25 times input for its prompt without using the cache. `"off"`
  avoids that.
- The documentation says that errored batch entries are not billed. It does not say so for error
  replies to ordinary requests; section 5 assumes it.
- Which refusals are billed can change; the cost of a refusal is the least certain estimate.
- 16000 output tokens by default and the 10 minute rule are judgements, not documented values.
