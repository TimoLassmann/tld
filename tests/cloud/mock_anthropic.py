"""Stand-in for the Anthropic Messages API, used only to test tld_cloud.h. It returns canned
answers in the documented shapes; it is not a model, and it never talks to a real service.

    MOCK_KEY=KEY mock_anthropic.py PORT LOG [--tls CERT KEYFILE]

The key comes by the environment, since a test looks for it in the arguments of all processes.

It is strict: a request that the real API refuses, as far as its documentation says so (read
2027-01-02, version 2026-10-21), gets the same status and error shape here. Beyond the fields
themselves it checks what depends on earlier requests: every call it made has its result in the
next message and there only, and a message that it wrote comes back unchanged. Each thinking block
is signed over the whole conversation before it, as recent models do.

What it answers is decided by marks in the last user text, "[mark]" or "[mark value]":

    [say TEXT] [words N] [empty]        the text of the reply (default "Hello from Claude.")
    [think] [redacted] [blocks]         thinking; redacted thinking; a block of an unknown type
    [calls N]                           N calls of each tool instead of one
    [badjson]                           the arguments of a call are not JSON
    [misfit N]                          the first N replies to a schema do not fit tld's struct
    [stop REASON] [category C] [partial] another stop reason; for a refusal; after some text
    [usage IN OUT READ W5M W1H] [geo G] these counts instead of the simulated ones
    [fail STATUS N]                     the first N requests with this text get that status,
    [type T] [code C] [retry-after S] [should-retry B]   described by these
    [error TYPE]                        an error event, after the text
    [error-early TYPE]                  the same, before it
    [split N] [crlf] [pings]            the stream in pieces of N bytes; CRLF lines; more events
    [cut N]                             the connection ends after N bytes of the stream
    [nostop]                            no message_stop
    [tell-key]                          the error event, or the errored result of a batch, repeats the key
    [org-key]                           the key belongs to no workspace: the request has to name one
    [linger]                            the connection stays open after message_stop, silent
    [delta]                             a delta of an unknown type
    [hang] [stall]                      no reply; no more after the first event
    [spent] [spent workspace]           a spending limit that the user set is reached
    [redirect] [echo-key] [html]        a 302; an error that repeats the key; an error that is no JSON

It has the Message Batches too. Results come in another order than the requests, are made when the
batch is, and are there once it has ended. The list has pages of 5, whatever the limit asked for.
Marks in any request of a batch, about the batch:

    [slow S]                            it is in progress for S seconds (default 0)
    [made S]                            it says it was created S seconds later than it was (-S: earlier)
    [drop] [late-500] [no-id]           it is made, and then: no reply and the connection ends; a 500; a
                                        reply without an id
    [lost] [create-fail STATUS N]       it is not made: the connection ends; the first N times that status
    [stuck]                             it is made and the reply never comes
    [archived]                          it ended and its results are gone
    [short N]                           the connection ends after N lines of the results, the first time

and about the request itself: [errored TYPE] [expired] [canceled], [begun] (a cancellation comes too late for it),
[none] (no result), [nul] (a result with U+0000). A request that the Messages API refuses is an errored
result, as its documentation says.

LOG gets a line of JSON per request: {"method","path","key","version","body","status"}, where "key"
says whether it was the right one, "workspace" when a header names one, and "made" with its id when it made a batch. The key itself is not
written anywhere.
"""
import base64, datetime, hashlib, json, os, re, socket, socketserver, ssl, sys, threading, time, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

port, log_path, KEY = int(sys.argv[1]), sys.argv[2], os.environ["MOCK_KEY"]
VERSION = "2026-10-21"
ADAPTIVE = ["claude-fable-5-2", "claude-opus-5-6", "claude-opus-5", "claude-sonnet-5-6", "claude-haiku-5-5",
            "claude-opus-4-6", "claude-sonnet-4-6"]
ALWAYS = ["claude-fable-5-2", "claude-opus-5-6", "claude-sonnet-5-6"]      # thinking cannot be turned off
EFFORT = ADAPTIVE + ["claude-opus-4-5"]                                   # has effort, and no adaptive thinking
MODELS = EFFORT + ["claude-haiku-4-5", "claude-haiku-4-5-20251001", "claude-unpriced-9"]
lock = threading.Lock()
written = {}      # call id -> the whole content it was part of
prefixes = {}     # hash of a prefix -> its tokens: the simulated prompt cache
fails = {}        # text -> how many requests failed
misfits = {}
batches = []      # the newest last


class Bad(Exception):
    def __init__(self, msg, status=400, type="invalid_request_error", details=None, retry_after=None):
        self.msg, self.status, self.type, self.details, self.retry_after = msg, status, type, details, retry_after


def need(cond, msg, **k):
    if not cond:
        raise Bad(msg, **k)


def only(o, where, *keys):
    need(isinstance(o, dict), "%s: Input should be an object" % where)
    for k in o:
        need(k in keys, "%s%s: Extra inputs are not permitted" % (where + "." if where else "", k))


def canon(x):
    def strip(v):
        if isinstance(v, dict):
            return {k: strip(w) for k, w in v.items() if k != "cache_control"}
        return [strip(w) for w in v] if isinstance(v, list) else v
    return json.dumps(strip(x), sort_keys=True, ensure_ascii=False)


def sha(*parts):
    h = hashlib.sha256()
    for p in parts:
        h.update(p.encode() + b"\0")
    return h.hexdigest()


def sign(body, n, before, thinking):
    return "sig_" + sha(canon(body.get("system")), canon(body.get("tools")), canon(body["messages"][:n]),
                        canon(before), thinking)


def check_mark(c, where, seen):
    if c is None:
        return
    only(c, where + ".cache_control", "type", "ttl")
    need(c.get("type") == "ephemeral", where + ".cache_control.type: Input should be 'ephemeral'")
    need(c.get("ttl", "5m") in ("5m", "1h"), where + ".cache_control.ttl: Input should be '5m' or '1h'")
    need(not (c.get("ttl") == "1h" and "5m" in seen), "a ttl='1h' cache_control block must not come after a ttl='5m' one")
    seen.append(c.get("ttl", "5m"))
    need(len(seen) <= 4, "A maximum of 4 blocks with cache_control may be provided.")


def check_schema(s, where):
    need(isinstance(s, dict), where + ": schema must be an object")
    known = {"type", "properties", "required", "additionalProperties", "items", "description", "title", "enum", "const",
             "anyOf", "allOf", "$ref", "$defs", "definitions", "default", "format", "pattern", "minItems"}
    for k in s:
        need(k in known, "%s: For '%s' type, property '%s' is not supported" % (where, s.get("type"), k))
    need(s.get("minItems", 0) in (0, 1), where + ": For 'array' type, 'minItems' values other than 0 or 1 are not supported")
    if s.get("type") == "object":
        need(s.get("additionalProperties") is False, where + ": For 'object' type, 'additionalProperties' must be explicitly set to false")
        for r in s.get("required", []):
            need(r in s.get("properties", {}), where + ": required names a property that is not there")
        for k, v in s.get("properties", {}).items():
            check_schema(v, where + ".properties." + k)
    if "items" in s:
        check_schema(s["items"], where + ".items")


def magic(b):
    return ("image/png" if b[:8] == b"\x89PNG\r\n\x1a\n" else "image/jpeg" if b[:3] == b"\xff\xd8\xff" else
            "image/gif" if b[:4] == b"GIF8" else "image/webp" if b[:4] == b"RIFF" and b[8:12] == b"WEBP" else None)


def check_block(b, role, where, seen):
    need(isinstance(b, dict) and isinstance(b.get("type"), str), where + ": Input should be a block")
    t = b["type"]
    if t == "text":
        only(b, where, "type", "text", "cache_control")
        need(isinstance(b.get("text"), str) and b["text"], "messages: text content blocks must be non-empty")
    elif t == "image":
        need(role == "user", where + ": image blocks are only permitted in user messages")
        only(b, where, "type", "source", "cache_control")
        only(b["source"], where + ".source", "type", "media_type", "data")
        need(b["source"].get("type") == "base64", where + ".source.type")
        try:
            raw = base64.b64decode(b["source"]["data"], validate=True)
        except Exception:
            raise Bad(where + ".source.base64: invalid base64 data")
        need(magic(raw) == b["source"].get("media_type"), where + ".source: the image does not have the media type given")
    elif t == "tool_use":
        need(role == "assistant", where + ": tool_use blocks can only be in assistant messages")
        only(b, where, "type", "id", "name", "input", "cache_control")
        need(re.fullmatch(r"[a-zA-Z0-9_-]+", b.get("id", "")), where + ".id: String should match pattern '^[a-zA-Z0-9_-]+$'")
        need(re.fullmatch(r"[a-zA-Z0-9_-]{1,128}", b.get("name", "")), where + ".name")
        need(isinstance(b.get("input"), dict), where + ".input: Input should be a valid dictionary")
    elif t == "tool_result":
        need(role == "user", where + ": tool_result blocks can only be in user messages")
        only(b, where, "type", "tool_use_id", "content", "is_error", "cache_control")
        need(isinstance(b.get("content", ""), (str, list)), where + ".content")
    elif t in ("thinking", "redacted_thinking"):
        need(role == "assistant", where + ": thinking blocks may not be in user messages")
        need("cache_control" not in b, where + ".cache_control: Extra inputs are not permitted")
        only(b, where, "type", "data") if t[0] == "r" else only(b, where, "type", "thinking", "signature")
    elif t == "mock_note":
        need(role == "assistant", where + ": not in user messages")
    else:
        raise Bad("%s: Input tag '%s' found using 'type' does not match any of the expected tags" % (where, t))
    check_mark(b.get("cache_control"), where, seen)


def check(body):
    need(isinstance(body, dict), "the body is not an object")
    for k in ("temperature", "top_p", "top_k"):
        need(k not in body, "%s: this parameter is not supported in API version %s" % (k, VERSION))
    only(body, "", "model", "max_tokens", "messages", "system", "tools", "tool_choice", "thinking", "output_config",
         "stop_sequences", "stream", "cache_control", "metadata", "service_tier", "inference_geo")
    need("model" in body, "model: Field required")
    need("max_tokens" in body, "max_tokens: Field required")
    need(type(body["max_tokens"]) is int and body["max_tokens"] > 0, "max_tokens: Input should be greater than 0")
    need(isinstance(body.get("messages"), list), "messages: Field required")
    need(body["messages"], "messages: at least one message is required")
    need(body["model"] in MODELS, "model: " + str(body["model"]), status=404, type="not_found_error")
    need(isinstance(body.get("stream", False), bool), "stream: Input should be a valid boolean")
    for s in body.get("stop_sequences", []):
        need(isinstance(s, str) and s.strip(), "stop_sequences: each stop sequence must contain non-whitespace")
    seen = []
    names = set()
    for i, t in enumerate(body.get("tools", [])):
        w = "tools.%d" % i
        only(t, w, "name", "description", "input_schema", "strict", "cache_control")
        need(re.fullmatch(r"[a-zA-Z0-9_-]{1,128}", t.get("name", "")), w + ".name: String should match pattern")
        need(t["name"] not in names, "tools: Tool names must be unique.")
        names.add(t["name"])
        need(isinstance(t.get("input_schema"), dict) and t["input_schema"].get("type") == "object", w + ".input_schema.type: Field required")
        check_mark(t.get("cache_control"), w, seen)
    need(isinstance(body.get("system", ""), (str, list)), "system: Input should be a valid list")
    if isinstance(body.get("system"), list):
        for i, b in enumerate(body["system"]):
            only(b, "system.%d" % i, "type", "text", "cache_control")
            need(b.get("type") == "text" and b.get("text"), "system: text content blocks must be non-empty")
            check_mark(b.get("cache_control"), "system.%d" % i, seen)
    th = body.get("thinking")
    if th is not None:
        need(th.get("type") in ("adaptive", "disabled"), "thinking.type: Input tag is not supported for this model")
        if th["type"] == "adaptive":
            only(th, "thinking", "type", "display")
            need(th.get("display") in (None, "summarized", "omitted"), "thinking.display")
            need(body["model"] in ADAPTIVE, "adaptive thinking is not supported on this model")
        else:
            only(th, "thinking", "type")
            need(body["model"] not in ALWAYS, "\"thinking.type.disabled\" is not supported for this model.")
    oc = body.get("output_config")
    if oc is not None:
        only(oc, "output_config", "effort", "format")
        need(oc.get("effort", "low") in ("low", "medium", "high", "xhigh", "max"),
             "output_config.effort: Input should be 'low', 'medium', 'high', 'xhigh' or 'max'")
        need("effort" not in oc or body["model"] in EFFORT, "This model does not support the effort parameter.")
        if "format" in oc:
            only(oc["format"], "output_config.format", "type", "schema")
            need(oc["format"].get("type") == "json_schema", "output_config.format.type: Input should be 'json_schema'")
            check_schema(oc["format"].get("schema"), "output_config.format.schema")
    msgs = body["messages"]
    need(msgs[0].get("role") == "user", "messages: first message must use the \"user\" role")
    for i, m in enumerate(msgs):
        w = "messages.%d" % i
        only(m, w, "role", "content")
        need(m.get("role") in ("user", "assistant"), w + ".role: Input should be 'user' or 'assistant'")
        c = m.get("content")
        need(isinstance(c, (str, list)) and c, w + ": all messages must have non-empty content")
        if isinstance(c, str):
            c = [{"type": "text", "text": c}]
        for k, b in enumerate(c):
            check_block(b, m["role"], "%s.content.%d" % (w, k), seen)
        calls = [b["id"] for b in c if b["type"] == "tool_use"]
        need(len(set(calls)) == len(calls), w + ": `tool_use` ids must be unique")
        results = [b["tool_use_id"] for b in c if b["type"] == "tool_result"]
        last = msgs[i - 1]["content"] if i and msgs[i - 1]["role"] == "assistant" else []
        open_calls = [b["id"] for b in last if isinstance(b, dict) and b["type"] == "tool_use"]
        for r in results:
            need(r in open_calls, "%s: unexpected `tool_use_id` found in `tool_result` blocks: %s. Each `tool_result` block must have a "
                 "corresponding `tool_use` block in the previous message." % (w, r))
        need(len(set(results)) == len(results), w + ": each tool_use must have a single result")
        need(set(results) == set(open_calls), "%s: `tool_use` ids were found without `tool_result` blocks immediately after: %s"
             % (w, ", ".join(sorted(set(open_calls) - set(results)))))
        kinds = [b["type"] == "tool_result" for b in c]
        need(kinds == sorted(kinds, reverse=True), w + ": `tool_result` blocks must come first")
        if m["role"] != "assistant":
            continue
        for k, b in enumerate(c):      # what the mock wrote comes back as it was
            if b["type"] == "thinking":
                need(b.get("signature") == sign(body, i, c[:k], b["thinking"]),
                     "%s.content.%d: Invalid `signature` in `thinking` block: it is bound to a different conversation" % (w, k))
            if b["type"] == "tool_use" and b["id"] in written:
                need(c == written[b["id"]], "%s: `thinking` or `redacted_thinking` blocks in the latest assistant message cannot be "
                     "modified. These blocks must remain as they were in the original response." % w)
        need(c[-1]["type"] not in ("thinking", "redacted_thinking"), w + ": the final block in an assistant message cannot be `thinking`.")
    need(msgs[-1]["role"] == "user", "This model does not support assistant message prefill. The conversation must end with a user message.")
    check_mark(body.get("cache_control"), "", seen)


def usage(body):
    """Counts as the prompt cache would give them: a prefix that an earlier request stored is read."""
    tokens = lambda x: len(canon(x)) // 4 + 1
    at, hashes, total = [], sha(body["model"], canon(body.get("tools")), canon(body.get("system"))), 0
    total = tokens([body.get("tools"), body.get("system")])
    at.append((hashes, total))
    for m in body["messages"]:
        hashes = sha(hashes, canon(m))
        total += tokens(m)
        at.append((hashes, total))
    sys_mark = [b["cache_control"] for b in body.get("system") or [] if isinstance(b, dict) and "cache_control" in b]
    top = body.get("cache_control")
    marks = ([(at[0], sys_mark[0])] if sys_mark else []) + ([(at[-1], top)] if top else [])
    u = {"input_tokens": total, "output_tokens": 0, "cache_creation_input_tokens": 0, "cache_read_input_tokens": 0,
         "cache_creation": {"ephemeral_5m_input_tokens": 0, "ephemeral_1h_input_tokens": 0}, "service_tier": "standard"}
    if marks:
        (_, end), c = marks[-1]
        with lock:
            read = max([prefixes.get(h, 0) for h, t in at if t <= end] + [0])
            for (h, t), _ in marks:
                prefixes[h] = t
        u["cache_read_input_tokens"] = read
        u["cache_creation_input_tokens"] = end - read
        u["cache_creation"]["ephemeral_1h_input_tokens" if c.get("ttl") == "1h" else "ephemeral_5m_input_tokens"] = end - read
        u["input_tokens"] = total - end
    return u


def value(s, misfit):
    t = s.get("type")
    if t == "object":
        return {k: value(v, misfit) for k, v in s["properties"].items()}
    if t == "array":
        return [value(s["items"], misfit)] * (1 if not misfit else 40)
    return {"string": "x" * 5000 if misfit else "text", "number": 0.5, "integer": 7, "boolean": True}[t]


def args_for(s):
    special = {"n": 42, "x": 0.1, "city": "Perth", "note": "caf\u00e9 \"q\" \\ \U0001F600"}
    out = {}
    for k, p in s.get("properties", {}).items():
        v = value(p, False)
        if k in special and type(special[k]) in {"string": (str,), "integer": (int,), "number": (float,)}.get(p["type"], ()):
            v = special[k]
        out[k] = v
    return out


def reply(body, marks, text):
    """The content, the stop reason and its details."""
    content = []
    schemas = {t["name"]: t["input_schema"] for t in body.get("tools", [])}
    last = body["messages"][-1]["content"]
    if "think" in marks or (body.get("thinking") or {}).get("type") == "adaptive":
        shown = (body.get("thinking") or {}).get("display") == "summarized"
        for k in range(2 if "think" in marks else 1):
            s = "Step %d: consider \"it\"." % (k + 1) if shown else ""
            content.append({"type": "thinking", "thinking": s, "signature": sign(body, len(body["messages"]), content, s)})
    if "redacted" in marks:
        content.append({"type": "redacted_thinking", "data": "RW5jcnlwdGVk"})
    if "blocks" in marks:
        content.append({"type": "mock_note", "deep": {"empty": {}, "list": [], "none": None, "n": 1.5}})
    results = [b for b in last if isinstance(b, dict) and b["type"] == "tool_result"] if isinstance(last, list) else []
    fmt = (body.get("output_config") or {}).get("format")
    stop = "end_turn"
    if "empty" in marks:
        content = []
    elif schemas and not results:
        content.append({"type": "text", "text": "Let me look."})
        for name, s in schemas.items():
            for k in range(int(marks.get("calls") or 1)):
                a = args_for(s)
                if "badjson" in marks:
                    a = "{\"city\": \"Per"
                content.append({"type": "tool_use", "id": "toolu_" + sha(canon(body), name, str(k))[:16], "name": name, "input": a})
        stop = "tool_use"
    elif fmt:
        with lock:
            bad = misfits.get(text, 0) < int(marks.get("misfit") or 0)
            misfits[text] = misfits.get(text, 0) + 1
        content.append({"type": "text", "text": json.dumps(value(fmt["schema"], bad))})
    elif results:
        content.append({"type": "text", "text": "Results: " + "; ".join(r.get("content", "(none)") for r in results)})
    elif "words" in marks:
        content.append({"type": "text", "text": " ".join("w%d" % i for i in range(int(marks["words"])))})
    else:
        content.append({"type": "text", "text": marks.get("say") or "Hello from Claude."})
    details = None
    if "stop" in marks:
        stop = marks["stop"]
        if stop == "refusal":
            details = {"type": "refusal", "category": marks.get("category"), "explanation": "Not this."}
            if "partial" not in marks:
                content = []
        if stop == "schema_enforcement_failed":
            content = []
    return content, stop, details


def marks_of(body):
    """The marks in the last user text, and that text."""
    text = ""
    for m in body["messages"]:
        for b in m["content"] if isinstance(m["content"], list) else [{"type": "text", "text": m["content"]}]:
            if m["role"] == "user" and b["type"] == "text":
                text = b["text"]
    return {m.group(1): m.group(2) for m in re.finditer(r"\[([a-z0-9-]+)(?: ([^\]]*))?\]", text)}, text


def message(body, marks, text):
    """The complete reply to a request."""
    content, stop, details = reply(body, marks, text)
    u = usage(body)
    u["output_tokens"] = len(canon(content)) // 4 + 1
    if "usage" in marks:
        i, o, r, w5, w1 = map(int, marks["usage"].split())
        u.update(input_tokens=i, output_tokens=o, cache_read_input_tokens=r, cache_creation_input_tokens=w5 + w1,
                 cache_creation={"ephemeral_5m_input_tokens": w5, "ephemeral_1h_input_tokens": w1})
    if "geo" in marks:
        u["inference_geo"] = marks["geo"]
    for b in content:
        if b["type"] == "tool_use":
            written[b["id"]] = content
    return {"id": "msg_mock", "type": "message", "role": "assistant", "model": body["model"], "content": content,
            "stop_reason": stop, "stop_sequence": None, "stop_details": details, "usage": u}


def shape(type, msg):
    return {"type": "error", "error": {"type": type, "message": msg}, "request_id": None}


def told(marks):
    return ": x-api-key: " + KEY if "tell-key" in marks else ""


class Batch:
    def __init__(self, body):
        only(body, "", "requests")
        need(isinstance(body.get("requests"), list) and body["requests"], "requests: List should have at least 1 item")
        need(len(body["requests"]) <= 100000, "requests: List should have at most 100000 items")
        ids = set()
        self.marks, self.results, self.cancelled = {}, [], None
        for i, r in enumerate(body["requests"]):
            w = "requests.%d" % i
            only(r, w, "custom_id", "params")
            need(isinstance(r.get("custom_id"), str) and re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", r["custom_id"]), w + ".custom_id: String should match pattern")
            need(r["custom_id"] not in ids, w + ".custom_id: must be unique")
            ids.add(r["custom_id"])
            need(isinstance(r.get("params"), dict), w + ".params: Field required")
            marks, msg = {}, None
            try:
                check(r["params"])
                need("stream" not in r["params"] or not r["params"]["stream"], "stream: not supported in a batch")
                marks, text = marks_of(r["params"])
                msg = message(r["params"], marks, text)
                msg["usage"]["service_tier"] = "batch"
                res = {"type": "succeeded", "message": msg}
            except Bad as e:
                res = {"type": "errored", "error": shape(e.type, e.msg)}
            if "errored" in marks:
                res = {"type": "errored", "error": shape(marks["errored"] or "api_error", "It went wrong" + told(marks))}
            for k in ("expired", "canceled"):
                if k in marks:
                    res = {"type": k}
            if "nul" in marks:
                msg["content"][0]["text"] = "a\0b"
            self.marks.update(marks)
            self.results.append((r["custom_id"], res, marks))

    def start(self):
        self.at = time.time()
        self.id = "msgbatch_" + sha(str(self.at), str(len(batches)))[:24]
        batches.append(self)

    def ended(self):
        return self.cancelled is not None or time.time() >= self.at + float(self.marks.get("slow") or 0)

    def lines(self):
        out = []
        for cid, res, marks in self.results:
            if self.cancelled and "begun" not in marks:
                res = {"type": "canceled"}
            if "none" not in marks:
                out.append({"custom_id": cid, "result": res})
        return out[1::2] + out[0::2][::-1]      # not the order of the requests

    def show(self):
        iso = lambda t: datetime.datetime.fromtimestamp(t, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%fZ")
        at, end = self.at + float(self.marks.get("made") or 0), self.ended()
        n = dict.fromkeys(("processing", "succeeded", "errored", "canceled", "expired"), 0)
        if end:
            for r in self.lines():
                n[r["result"]["type"]] += 1
            n["errored"] += len(self.results) - sum(n.values())
        else:
            n["processing"] = len(self.results)
        return {"id": self.id, "type": "message_batch", "processing_status": "ended" if end else "in_progress", "request_counts": n,
                "created_at": iso(at), "expires_at": iso(at + 86400), "ended_at": iso(at) if end else None,
                "archived_at": iso(at) if end and "archived" in self.marks else None, "cancel_initiated_at": self.cancelled and iso(self.cancelled),
                "results_url": "http://203.0.113.1/never-ask-here" if end else None}


def pieces(s, n=7):
    return [s[i:i + n] for i in range(0, len(s), n)] or [""]


def events(msg, marks):
    """The events of a stream for the complete message msg."""
    start = {k: v for k, v in msg.items()}
    start.update(content=[], stop_reason=None, stop_sequence=None, stop_details=None, usage=dict(msg["usage"], output_tokens=1))
    yield "message_start", {"type": "message_start", "message": start}
    yield "ping", {"type": "ping"}
    if "error-early" in marks:
        yield "error", {"type": "error", "error": {"type": marks["error-early"], "message": "Overloaded"}}
        return
    for i, b in enumerate(msg["content"]):
        d = lambda delta: ("content_block_delta", {"type": "content_block_delta", "index": i, "delta": delta})
        if b["type"] == "text":
            yield "content_block_start", {"type": "content_block_start", "index": i, "content_block": {"type": "text", "text": ""}}
            for p in pieces(b["text"]):
                yield d({"type": "text_delta", "text": p})
        elif b["type"] == "thinking":
            yield "content_block_start", {"type": "content_block_start", "index": i, "content_block": {"type": "thinking", "thinking": "", "signature": ""}}
            for p in pieces(b["thinking"]):
                yield d({"type": "thinking_delta", "thinking": p})
            yield d({"type": "signature_delta", "signature": b["signature"]})
        elif b["type"] == "tool_use":
            yield "content_block_start", {"type": "content_block_start", "index": i, "content_block": dict(b, input={})}
            s = b["input"] if isinstance(b["input"], str) else json.dumps(b["input"]) if b["input"] else ""
            for p in [""] + pieces(s):
                yield d({"type": "input_json_delta", "partial_json": p})
        else:
            yield "content_block_start", {"type": "content_block_start", "index": i, "content_block": b}
        if "delta" in marks:
            yield d({"type": "novel_delta", "novel": 1})
        if "pings" in marks:
            yield "ping", {"type": "ping"}
            yield "later_event", {"type": "later_event", "x": [1]}
        yield "content_block_stop", {"type": "content_block_stop", "index": i}
    if "error" in marks:
        yield "error", {"type": "error", "error": {"type": marks["error"], "message": "Overloaded" + told(marks)}}
        return
    u = msg["usage"]
    yield "message_delta", {"type": "message_delta", "delta": {"stop_reason": msg["stop_reason"], "stop_sequence": None, "stop_details": msg["stop_details"]},
                            "usage": {"output_tokens": u["output_tokens"], "input_tokens": u["input_tokens"], "cache_read_input_tokens": None}}
    if "nostop" not in marks:
        yield "message_stop", {"type": "message_stop"}


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def note(self, body, status, **more):
        if self.headers.get("anthropic-workspace-id"):
            more["workspace"] = self.headers["anthropic-workspace-id"]
        with lock, open(log_path, "a") as f:
            f.write(json.dumps({"method": self.command, "path": self.path, "key": self.headers.get("x-api-key") == KEY,
                                "version": self.headers.get("anthropic-version"), "body": body, "status": status, **more}) + "\n")

    def admit(self):
        need(self.headers.get("x-api-key"), "x-api-key header is required", status=401, type="authentication_error")
        need(self.headers.get("x-api-key") == KEY, "invalid x-api-key", status=401, type="authentication_error")
        need(self.headers.get("anthropic-version"), "anthropic-version: header is required")
        need(self.headers.get("anthropic-version") == VERSION, "anthropic-version: not a version this mock has")
        w = self.headers.get("anthropic-workspace-id")
        if w is not None:
            need(re.fullmatch(r"wrkspc_[a-zA-Z0-9]+", w), "anthropic-workspace-id header must be a valid workspace ID.")
            need(w != "wrkspc_elsewhere", "Workspace `0f0e0d0c-0000-4000-8000-000000000000` not found.", status=404, type="not_found_error")

    def send(self, status, data, headers=(), type="application/json"):
        raw = data if isinstance(data, bytes) else json.dumps(data).encode()
        self.send_response_only(status)
        self.send_header("Date", self.date_time_string())
        self.send_header("Content-Type", type)
        self.send_header("Content-Length", str(len(raw)))
        for k, v in headers:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(raw)

    def fail(self, e, body, headers=()):
        self.note(body, e.status)
        err = {"type": e.type, "message": e.msg}
        if e.details:
            err["details"] = {"error_code": e.details}
        self.send(e.status, {"type": "error", "error": err, "request_id": "req_mock%d" % e.status}, headers)

    def batch(self, rest):
        """The batch that the path names."""
        with lock:
            found = [b for b in batches if rest == b.id]
        need(found, "Message batch not found", status=404, type="not_found_error")
        return found[0]

    def do_GET(self):
        url = urllib.parse.urlsplit(self.path)
        try:
            self.admit()
            need(url.path.startswith("/v1/messages/batches"), "Not Found", status=404, type="not_found_error")
            rest = url.path[len("/v1/messages/batches"):].strip("/").split("/")
            if rest == [""]:
                q = {k: v[0] for k, v in urllib.parse.parse_qs(url.query).items()}
                only(q, "", "limit", "after_id", "before_id")
                need(1 <= int(q.get("limit", "20")) <= 1000, "limit: Input should be between 1 and 1000")
                with lock:
                    l = batches[::-1]
                if "after_id" in q:
                    at = [i for i, b in enumerate(l) if b.id == q["after_id"]]
                    need(at, "after_id: not found")
                    l = l[at[0] + 1:]
                n = min(5, int(q.get("limit", "20")))
                page = [b.show() for b in l[:n]]
                out = {"data": page, "has_more": len(l) > n, "first_id": page[0]["id"] if page else None, "last_id": page[-1]["id"] if page else None}
            elif len(rest) == 1:
                out = self.batch(rest[0]).show()
            else:
                b = self.batch(rest[0])
                need(rest[1:] == ["results"], "Not Found", status=404, type="not_found_error")
                need(b.ended(), "the batch has not ended")
                need("archived" not in b.marks, "the results are no longer available", status=404, type="not_found_error")
                lines = [(json.dumps(x, ensure_ascii=False) + "\n").encode() for x in b.lines()]
                self.note("", 200)
                self.send_response_only(200)
                self.send_header("Content-Type", "application/x-jsonl")
                self.send_header("Content-Length", str(sum(map(len, lines))))
                self.end_headers()
                if "short" in b.marks:
                    self.wfile.write(b"".join(lines[:int(b.marks.pop("short"))]))
                    self.wfile.flush()
                    return self.end_now()
                self.wfile.write(b"".join(lines))
                return
        except Bad as e:
            return self.fail(e, "")
        self.note("", 200)
        self.send(200, out)

    def create(self, raw, body):
        b = Batch(body)
        if "create-fail" in b.marks:
            status, n = (b.marks["create-fail"].split() + ["1000000"])[:2]
            k = sha(canon([r["params"] for r in body["requests"]]))     # the ids are others each time
            with lock:
                fails[k] = now = fails.get(k, 0) + 1
            if now <= int(n):
                h = [("retry-after", b.marks["retry-after"])] if "retry-after" in b.marks else []
                return self.fail(Bad("It went wrong", status=int(status), type={"429": "rate_limit_error", "529": "overloaded_error"}.get(status, "api_error")), raw, h)
        if "lost" in b.marks:
            self.note(raw, 0)
            return self.end_now()
        with lock:
            b.start()
        self.note(raw, 200, made=b.id)
        if "drop" in b.marks:
            return self.end_now()
        if "stuck" in b.marks:
            return self.gone(30)
        if "late-500" in b.marks:
            return self.send(500, shape("api_error", "Internal server error"))
        out = b.show()
        if "no-id" in b.marks:
            del out["id"]
        self.send(200, dict(out, processing_status="in_progress"))

    def do_POST(self):
        raw = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()
        try:
            self.admit()
            m = re.fullmatch("/v1/messages/batches/([^/]+)/cancel", self.path)
            if m:
                b = self.batch(m.group(1))
                need(not b.ended(), "the batch has ended already")
                b.cancelled = time.time()
                self.note(raw, 200)
                return self.send(200, dict(b.show(), processing_status="canceling"))
            need(self.headers.get("content-type", "").startswith("application/json"), "content-type must be application/json")
            need(self.path in ("/v1/messages", "/v1/messages/batches"), "Not Found", status=404, type="not_found_error")
            try:
                body = json.loads(raw)
            except ValueError:
                raise Bad("The request body is not valid JSON")
            if self.path.endswith("/batches"):
                return self.create(raw, body)
            check(body)
        except Bad as e:
            return self.fail(e, raw)
        marks, text = marks_of(body)
        if "org-key" in marks and not self.headers.get("anthropic-workspace-id"):
            return self.fail(Bad("This API key is not scoped to a workspace, so this request must include the anthropic-workspace-id header with the ID "
                                 "of the workspace to use. Add the header, or use an API key that is scoped to a workspace."), raw)
        if "spent" in marks:
            return self.fail(Bad("You have reached your specified %sAPI usage limits. You will regain access on 2027-02-01 at 00:00 UTC."
                                 % ("workspace " if marks["spent"] else "")), raw)
        if "fail" in marks:
            status, n = (marks["fail"].split() + ["1000000"])[:2]
            with lock:
                fails[text] = fails.get(text, 0) + 1
                now = fails[text] <= int(n)
            if now:
                h = [(k, marks[k]) for k in ("retry-after",) if k in marks]
                h += [("x-should-retry", marks["should-retry"])] if "should-retry" in marks else []
                types = {"429": "rate_limit_error", "529": "overloaded_error", "401": "authentication_error", "403": "permission_error",
                         "402": "billing_error", "504": "timeout_error", "413": "request_too_large"}
                return self.fail(Bad("It went wrong", status=int(status), type=marks.get("type") or types.get(status, "api_error"),
                                     details=marks.get("code")), raw, h)
        if "redirect" in marks:
            self.note(raw, 302)
            return self.send(302, {"moved": True}, [("Location", "http://127.0.0.1:%d/elsewhere" % port)])
        if "echo-key" in marks:
            return self.fail(Bad("your header x-api-key: %s is odd, %s" % (self.headers["x-api-key"], self.headers["x-api-key"])), raw)
        if "html" in marks:
            self.note(raw, 502)
            return self.send(502, b"<html>Bad gateway</html>", type="text/html")
        if "hang" in marks:
            self.note(raw, 0)
            self.gone(30)
            return
        msg = message(body, marks, text)
        self.note(raw, 200)
        if not body.get("stream"):
            return self.send(200, msg)
        nl = "\r\n" if "crlf" in marks else "\n"
        out = [("event: %s%sdata: %s%s%s" % (e, nl, json.dumps(d, ensure_ascii=False), nl, nl)).encode() for e, d in events(msg, marks)]
        self.send_response_only(200)
        self.send_header("Content-Type", "text/event-stream; charset=utf-8")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        self.connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        if "stall" in marks:
            self.chunk(out[0])
            return self.gone(30)
        data = b"".join(out)
        if "cut" in marks:
            self.chunk(data[:int(marks["cut"])])
            return self.end_now()
        if "split" in marks:
            n = int(marks["split"])
            for i in range(0, len(data), n):
                self.chunk(data[i:i + n])
        else:
            for e in out:
                self.chunk(e)
        if "linger" in marks:
            return self.gone(30)
        self.wfile.write(b"0\r\n\r\n")
        self.wfile.flush()

    def chunk(self, b):
        self.wfile.write(b"%x\r\n%s\r\n" % (len(b), b))
        self.wfile.flush()

    def gone(self, seconds):
        """Wait until the client hangs up, then end the connection."""
        self.connection.settimeout(seconds)
        try:
            self.connection.recv(1)
        except OSError:
            pass
        self.close_connection = True

    def end_now(self):
        self.close_connection = True
        self.connection.shutdown(socket.SHUT_RDWR)


class Server(ThreadingHTTPServer):
    def server_bind(self):
        # HTTPServer's own looks up the name of the host here, which nothing needs: 35 s on GitHub's macOS
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]

    daemon_threads = True
    request_queue_size = 128

    def handle_error(self, request, address):
        if not isinstance(sys.exc_info()[1], (ConnectionError, ssl.SSLError)):
            super().handle_error(request, address)


if __name__ == "__main__":
    server = Server(("127.0.0.1", port), H)
    if "--tls" in sys.argv:
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(*sys.argv[sys.argv.index("--tls") + 1:][:2])
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
    server.serve_forever()
