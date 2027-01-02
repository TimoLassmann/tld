"""strict.py URL KEY-VARIABLE: the mock refuses what the documentation says the Messages API refuses.
Without this, a request that tld_cloud.h gets wrong could pass unnoticed."""
import copy, json, os, sys, urllib.error, urllib.request

url, key = sys.argv[1], os.environ[sys.argv[2]]
TOOL = {"name": "t", "description": "d", "input_schema": {"type": "object", "properties": {"city": {"type": "string"}}}}
BASE = {"model": "claude-opus-5-6", "max_tokens": 100, "messages": [{"role": "user", "content": "Hi [think]"}]}
fail = 0


def post(body, path="/v1/messages", method="POST", **headers):
    h = {"x-api-key": key, "anthropic-version": "2026-10-21", "content-type": "application/json"}
    h.update({k.replace("_", "-"): v for k, v in headers.items()})
    h = {k: v for k, v in h.items() if v is not None}
    req = urllib.request.Request(url + path, json.dumps(body).encode() if method == "POST" else None, h, method=method)
    try:
        with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(req, timeout=20) as r:
            return r.status, json.load(r)
    except urllib.error.HTTPError as e:
        return e.code, json.load(e)


def refused(what, body, want, status=400, **headers):
    global fail
    st, r = post(body, **headers)
    ok = st == status and r.get("type") == "error" and want in r["error"]["message"]
    print("%s  %s: %s" % ("ok  " if ok else "BAD ", what, r.get("error", r)))
    fail |= not ok


def but(**k):
    b = copy.deepcopy(BASE)
    b.update(k)
    return {a: v for a, v in b.items() if v is not None}


assert post(BASE)[0] == 200
refused("no key", BASE, "x-api-key", 401, x_api_key=None)
refused("a wrong key", BASE, "invalid", 401, x_api_key="other")
refused("no version", BASE, "anthropic-version", anthropic_version=None)
refused("no max_tokens", but(max_tokens=None), "max_tokens: Field required")
for k in ("temperature", "top_p", "top_k"):
    refused(k, but(**{k: 1}), k)
for k in ("options", "think", "keep_alive", "format", "prompt_cache", "seed"):
    refused("a member " + k, but(**{k: 1}), k + ": Extra inputs")
refused("an unknown model", but(model="claude-1"), "claude-1", 404)
refused("no messages", but(messages=[]), "at least one")
refused("empty text", but(messages=[{"role": "user", "content": [{"type": "text", "text": ""}]}]), "non-empty")
refused("an assistant at the end", but(messages=BASE["messages"] + [{"role": "assistant", "content": "x"}]), "prefill")
refused("thinking off where it cannot be", but(thinking={"type": "disabled"}), "disabled")

refused("adaptive thinking where it is not", but(model="claude-opus-4-5", thinking={"type": "adaptive"}), "adaptive")
refused("effort where it is not", but(model="claude-haiku-4-5", output_config={"effort": "low"}), "effort")
refused("a workspace that is none", BASE, "valid workspace ID", anthropic_workspace_id="main")
refused("a workspace of others", BASE, "not found", 404, anthropic_workspace_id="wrkspc_elsewhere")


def schema(**more):
    return but(output_config={"format": {"type": "json_schema", "schema": dict(
        {"type": "object", "additionalProperties": False, "properties": {}}, **more)}})


refused("an open object", schema(additionalProperties=True), "additionalProperties")
refused("maxLength", schema(properties={"a": {"type": "string", "maxLength": 3}}), "maxLength")
refused("maxItems", schema(properties={"a": {"type": "array", "items": {"type": "string"}, "maxItems": 3}}), "maxItems")
refused("minItems 2", schema(properties={"a": {"type": "array", "items": {"type": "string"}, "minItems": 2}}), "minItems")

start = but(tools=[TOOL], messages=[{"role": "user", "content": "Hi [think] [calls 2]"}])
st, r = post(start)
assert st == 200 and r["stop_reason"] == "tool_use"
said = r["content"]
ids = [b["id"] for b in said if b["type"] == "tool_use"]
results = [{"type": "tool_result", "tool_use_id": i, "content": "x"} for i in ids]


def after(content, *more, **k):
    b = copy.deepcopy(start)
    b["messages"] += [{"role": "assistant", "content": copy.deepcopy(content)}] + [{"role": "user", "content": c} for c in more]
    b.update(k)
    return b


assert post(after(said, results))[0] == 200
text = [{"type": "text", "text": "x"}]
refused("no result", after(said, text), "without `tool_result`")
refused("one result of two", after(said, results[:1]), "without `tool_result`")
refused("results in two messages", after(said, results[:1], results[1:]), "without `tool_result`")
refused("a wrong id", after(said, [results[0], dict(results[1], tool_use_id="toolu_other")]), "unexpected `tool_use_id`")
refused("text before the results", after(said, text + results), "must come first")
refused("the same result twice", after(said, results + results[:1]), "single result")
changed = copy.deepcopy(said)
changed[0]["thinking"] += "."
refused("changed thinking", after(changed, results), "different conversation")
refused("a missing thinking block", after(said[1:], results), "")
refused("no thinking at all", after([b for b in said if b["type"] != "thinking"], results), "cannot be modified")
refused("other tools than it was thought with", after(said, results, tools=[dict(TOOL, description="other")]), "different conversation")

# batches
B = "/v1/messages/batches"
one = {"custom_id": "a", "params": BASE}
refused("a batch of nothing", {"requests": []}, "at least 1", path=B)
refused("a batch without ids", {"requests": [{"params": BASE}]}, "custom_id", path=B)
refused("an id with a dot", {"requests": [dict(one, custom_id="a.b")]}, "custom_id", path=B)
refused("an id of 65 characters", {"requests": [dict(one, custom_id="a" * 65)]}, "custom_id", path=B)
refused("the same id twice", {"requests": [one, one]}, "unique", path=B)
refused("another member", {"requests": [one], "metadata": {}}, "Extra inputs", path=B)
refused("a batch that is not there", None, "not found", 404, path=B + "/msgbatch_x", method="GET")
refused("a batch without a key", {"requests": [one]}, "x-api-key", 401, path=B, x_api_key=None)
st, r = post({"requests": [dict(one, custom_id="s", params=dict(BASE, stream=True)), dict(one, custom_id="t", params=dict(BASE, temperature=1)), one,
                           dict(one, custom_id="w", params=but(messages=[{"role": "user", "content": "Hi [slow 30]"}]))]}, path=B)
assert st == 200 and r["processing_status"] == "in_progress" and r["results_url"] is None, r
refused("results before the end", None, "not ended", path=B + "/" + r["id"] + "/results", method="GET")
assert post(None, path=B + "/" + r["id"], method="GET")[1]["request_counts"]["processing"] == 4
st, r = post({"requests": [dict(one, custom_id="s", params=dict(BASE, stream=True)), dict(one, custom_id="t", params=dict(BASE, temperature=1)), one]}, path=B)
st, r = post(None, path=B + "/" + r["id"], method="GET")
ok = r["processing_status"] == "ended" and r["request_counts"]["errored"] == 2 and r["request_counts"]["succeeded"] == 1
print("%s  what a batch cannot have is an errored result: %s" % ("ok  " if ok else "BAD ", r["request_counts"]))
fail |= not ok
refused("cancelling what has ended", None or {}, "ended already", path=B + "/" + r["id"] + "/cancel")
sys.exit(fail)
