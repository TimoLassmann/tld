#!/bin/sh
# tests/ai/run.sh GROUP BIN_DIR
# Tests of the ai module against tests/ai/mock_ollama.py, which returns canned answers in the
# documented Ollama shapes. They check requests, caching, replay, review, threads,
# options, the HTTP client and ai_defaults; they say nothing about how real models
# answer. Run from the repository root (ctest does). Never contacts a real
# Ollama: every program gets TLD_AI_HOST pointing at a mock on a random free port, or at a
# closed port.
#
# GROUP: plumbing noserver http json cache defaults toolcalls optional send streamed backend sanitize tsan oom all
set -u
GROUP=${1:-all}
B=${2:-build/tests}
T=$(mktemp -d "${TMPDIR:-/tmp}/ai-test.XXXXXX")
FAIL=0
PIDS=""

cleanup() {
    for p in $PIDS; do kill "$p" 2>/dev/null; done
    wait 2>/dev/null
    rm -rf "$T"
}
trap cleanup EXIT INT TERM

# The mock's interpreter: uv's python when uv is installed, else python3. Resolved to
# a path once, so the mock runs as a direct child that kill reaches.
if command -v uv >/dev/null 2>&1; then
    PY=$(uv run --no-project python -c 'import sys; print(sys.executable)' 2>/dev/null)
fi
[ -n "${PY:-}" ] || PY=$(command -v python3)
[ -n "$PY" ] || { echo "FAIL  no python for the mock server"; exit 1; }

# Safety net: nothing below may reach a real server by accident.
CLOSED=$("$PY" -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1])')
export TLD_AI_HOST=http://127.0.0.1:$CLOSED TLD_AI_DB=$T/default.cache TLD_AI_REVIEWS=$T/reviews
unset TLD_AI_LLM TLD_AI_DECIDER TLD_AI_EMBEDDER TLD_AI_NUM_CTX TLD_AI_TIMEOUT TLD_AI_FRESH

free_port() { "$PY" -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1])'; }

# start_mock NAME [mock args...] -> sets PORT and HOST; the log is $T/NAME.log
start_mock() {
    name=$1
    shift
    PORT=$(free_port)
    HOST=http://127.0.0.1:$PORT
    "$PY" tests/ai/mock_ollama.py "$PORT" "$@" 2>"$T/$name.log" &
    PIDS="$PIDS $!"
    "$PY" - "$PORT" <<'EOF' || { echo "FAIL  mock server did not start"; exit 1; }
import sys, time, urllib.request
for _ in range(100):
    try:
        urllib.request.urlopen("http://127.0.0.1:%s/api/version" % sys.argv[1], timeout=1)
        sys.exit(0)
    except Exception:
        time.sleep(0.05)
sys.exit(1)
EOF
}
conns() { grep -c '^conn:' "$T/$1.log"; }
reqs() { grep -c '^mock: ' "$T/$1.log"; }
count() { grep -c "$1" "$T/$2.log"; }
check() { # check NAME RESULT(0 = pass) DETAIL
    if [ "$2" = 0 ]; then echo "PASS  $1"; else echo "FAIL  $1: $3"; FAIL=1; fi
}
# limit SECONDS CMD...: run CMD, killed by SIGALRM after SECONDS (exit 142; alarm survives exec)
limit() { s=$1; shift; "$PY" -c "import os,signal,sys
signal.alarm(int(sys.argv[1]))
try: os.execvp(sys.argv[2], sys.argv[2:])
except OSError: sys.exit(127)" "$s" "$@"; }

group_plumbing() {
    start_mock a 0.93
    export TLD_AI_HOST=$HOST
    TLD_AI_DB=$T/a.cache limit 60 "$B/ai-triage" tests/ai/ticket.txt >"$T/out1.txt"; rc=$?
    n1=$(reqs a)
    [ $rc = 0 ] && [ "$n1" = 5 ]; check "triage first run sends 5 requests" $? "rc=$rc requests=$n1"

    TLD_AI_DB=$T/a.cache limit 60 "$B/ai-triage" tests/ai/ticket.txt >"$T/out2.txt"
    n2=$(reqs a)
    [ "$n2" = "$n1" ] && cmp -s "$T/out1.txt" "$T/out2.txt"
    check "triage rerun replays from cache" $? "new requests=$((n2 - n1))"

    TLD_AI_DB=$T/a.cache TLD_AI_FRESH=On limit 60 "$B/ai-triage" tests/ai/ticket.txt >/dev/null
    n3=$(reqs a)
    [ "$n3" -gt "$n2" ]; check "TLD_AI_FRESH=On bypasses the cache" $? "no new requests"

    TLD_AI_DB=$T/b.cache limit 60 "$B/ai-triage" tests/ai/t2.txt >"$T/out3.txt"
    grep -q 'Mock reply' "$T/out3.txt"; check "billing branch returns text" $? "$(cat "$T/out3.txt")"

    TLD_AI_DB=$T/o.cache limit 60 "$B/ai-opts" tests/ai/img.png >"$T/opts.txt"; rc=$?
    "$PY" - "$T/o.cache" <<'EOF'
import json, sys
r = json.loads(open(sys.argv[1]).readline())["request"]
o = r.get("options", {})
ok = (r["model"] == "inkling-2-mini" and r["messages"][0] == {"role": "system", "content": "Be brief."}
      and r["messages"][1].get("images") == ["iVBORyBmYWtl"] and r["stream"] is False
      and o.get("temperature") == 0 and o.get("seed") == 7 and o.get("stop") == ["END"]
      and o.get("repeat_penalty") == 1.1 and r.get("think") == "high" and r.get("keep_alive") == "10m"
      and open(sys.argv[1]).readline().count('"seed"') == 1)
sys.exit(0 if ok else 1)
EOF
    [ $? = 0 ] && [ $rc = 0 ] && grep -q 'tokens 40/12 cache 0' "$T/opts.txt"
    check "all options reach the request body" $? "rc=$rc $(cat "$T/opts.txt")"

    TLD_AI_DB=$T/c.cache TLD_AI_NUM_CTX=16384 limit 60 "$B/ai-par" 4 >/dev/null
    "$PY" - "$T/c.cache" <<'EOF'
import json, sys
seen = {}
for line in open(sys.argv[1]):
    e = json.loads(line)
    seen.setdefault(e["endpoint"], set()).add(e["request"].get("options", {}).get("num_ctx"))
ok = seen["/api/chat"] == {16384} and seen["/api/embed"] == {16384} and seen["/v1/systemone"] == {None}
sys.exit(0 if ok else 1)
EOF
    check "TLD_AI_NUM_CTX goes to chat and embed, not decisions" $? "unexpected num_ctx values"

    start_mock p 0.93
    export TLD_AI_HOST=$HOST
    TLD_AI_DB=$T/p.cache limit 60 "$B/ai-par" 8 >"$T/par.txt"
    p1=$(reqs p)
    grep -q '16/16 ok' "$T/par.txt" && [ "$p1" = 34 ]
    check "par: 16 parallel jobs, 34 requests" $? "requests=$p1, $(head -1 "$T/par.txt")"
    TLD_AI_DB=$T/p.cache limit 60 "$B/ai-par" 8 >/dev/null
    p2=$(reqs p)
    [ "$p2" = "$p1" ]; check "par rerun on 8 threads replays from cache" $? "new requests=$((p2 - p1))"
    grep -q 'dim 8, nearest: \[Variant' "$T/par.txt"
    check "embeddings and nearest neighbours" $? "$(sed -n 2p "$T/par.txt")"
    echo "      timing: $(head -1 "$T/par.txt")"

    start_mock r 0.55
    export TLD_AI_HOST=$HOST
    TLD_AI_DB=$T/r.cache TLD_AI_REVIEWS=$T/rev limit 60 "$B/ai-triage" tests/ai/ticket.txt >/dev/null 2>"$T/rev1.txt"; rc=$?
    f=$(ls "$T"/rev/*.json 2>/dev/null | head -1)
    [ $rc = 3 ] && [ -n "$f" ] && grep -q '"status": "open"' "$f"
    check "low confidence opens a review file (exit 3)" $? "rc=$rc file=$f"
    TLD_AI_DB=$T/r.cache TLD_AI_REVIEWS=$T/rev limit 60 "$B/ai-triage" tests/ai/ticket.txt >/dev/null 2>&1; rc=$?
    [ $rc = 3 ]; check "an open review stays open on rerun" $? "rc=$rc"
    "$PY" - "$f" <<'EOF'
import json, sys
r = json.load(open(sys.argv[1]))
assert r["what"] and r["payload"] and r["answer"] is None
r["status"], r["answer"] = "done", "billing"
json.dump(r, open(sys.argv[1], "w"), indent=2)
EOF
    before=$(reqs r)
    TLD_AI_DB=$T/r.cache TLD_AI_REVIEWS=$T/rev limit 60 "$B/ai-triage" tests/ai/ticket.txt >"$T/rev.txt" 2>&1; rc=$?
    after=$(reqs r)
    [ $rc = 0 ] && grep -q 'reviewer chose billing' "$T/rev.txt" && [ "$after" = "$before" ]
    check "answered review resumes with no new requests" $? "rc=$rc new requests=$((after - before))"
}

group_noserver() {
    TLD_AI_HOST=http://127.0.0.1:$CLOSED limit 20 "$B/ai-apis" AI_ENOSERVER 3 >"$T/ns.txt"; rc=$?
    [ $rc = 0 ]; check "no server: every API fails fast with AI_ENOSERVER" $? "rc=$rc
$(cat "$T/ns.txt")"
    TLD_AI_HOST=http://127.0.0.1:$CLOSED limit 20 "$B/ai-text" hi 2>"$T/ns2.txt"; rc=$?
    [ $rc = 1 ] && grep -q 'AI_ENOSERVER: no Ollama server' "$T/ns2.txt"
    check "no server: the message names the problem" $? "$(cat "$T/ns2.txt")"
    TLD_AI_HOST=http://127.0.0.1:$CLOSED TLD_AI_TIMEOUT=5s TLD_AI_NUM_CTX=12x TLD_AI_FRESH=maybe \
        limit 20 "$B/ai-text" hi 2>"$T/env.txt"; rc=$?
    [ $rc = 1 ] && grep -q 'ignoring TLD_AI_TIMEOUT=5s' "$T/env.txt" &&
        grep -q 'ignoring TLD_AI_NUM_CTX=12x' "$T/env.txt" && grep -q 'ignoring TLD_AI_FRESH=maybe' "$T/env.txt"
    check "environment values that do not parse are ignored with a warning" $? "$(cat "$T/env.txt")"
    long=$(printf '%0300d' 0)
    for h in "http://h$long:1" "http://127.0.0.1:1/$long" "http://127.0.0.1:1$long"; do
        TLD_AI_HOST=$h limit 20 "$B/ai-text" hi 2>"$T/lh.txt"; rc=$?
        [ $rc = 1 ] && grep -q 'AI_EHTTP.*expected http://host:port' "$T/lh.txt" || break
    done
    check "a host name, path or port too long is a bad host, not a shortened one" $? "$(cat "$T/lh.txt")"
    (unset TLD_AI_REVIEWS; TLD_AI_HOST=http://127.0.0.1:$CLOSED limit 20 "$B/ai-defaults" longreview) \
        >"$T/lr.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "a review directory too long for a path fails with AI_EARG" $? "$(cat "$T/lr.txt")"
}

group_http() {
    # 7 requests (the probe, the models, 5 calls) after the one of start_mock
    for how in keep close; do
        if [ $how = keep ]; then start_mock k$how 0.93; want=1; else start_mock k$how 0.93 --close; want=7; fi
        n=$(conns k$how)
        TLD_AI_HOST=$HOST TLD_AI_DB=$T/k$how.cache limit 60 "$B/ai-triage" tests/ai/ticket.txt >"$T/k1.txt"; rc=$?
        n=$(( $(conns k$how) - n ))
        [ $rc = 0 ] && [ "$(reqs k$how)" = 5 ] && [ $n = $want ]
        check "triage, a server that would $how connections: $want" $? "rc=$rc connections=$n"
        n=$(conns k$how)
        TLD_AI_HOST=$HOST TLD_AI_DB=$T/k$how.2.cache limit 60 "$B/ai-par" 8 >"$T/k2.txt"; rc=$?
        n=$(( $(conns k$how) - n ))
        [ $rc = 0 ] && grep -q '16/16 ok' "$T/k2.txt" && { [ $how = close ] || [ $n -le 8 ]; }
        check "par on 8 threads, a server that would $how connections" $? "rc=$rc connections=$n $(cat "$T/k2.txt")"
    done

    start_mock ch 0.93 --chunked
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/ch.cache limit 60 "$B/ai-triage" tests/ai/ticket.txt >"$T/ch1.txt"; rc=$?
    [ $rc = 0 ] && [ "$(reqs ch)" = 5 ] && grep -q '^fix: mock title' "$T/ch1.txt"
    check "chunked replies: triage" $? "rc=$rc $(cat "$T/ch1.txt")"
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/ch2.cache limit 60 "$B/ai-par" 8 >"$T/ch2.txt"; rc=$?
    [ $rc = 0 ] && grep -q '16/16 ok' "$T/ch2.txt" && grep -q 'dim 8, nearest: \[Variant' "$T/ch2.txt"
    check "chunked replies: par and embeddings" $? "rc=$rc $(cat "$T/ch2.txt")"

    start_mock slow 0.93 --slow 3
    t0=$(date +%s)
    TLD_AI_HOST=$HOST TLD_AI_TIMEOUT=1 limit 20 "$B/ai-text" hi 2>"$T/slow.txt"; rc=$?
    t1=$(date +%s)
    [ $rc = 1 ] && grep -q 'AI_EHTTP: .*timed out' "$T/slow.txt" && [ $((t1 - t0)) -le 2 ]
    check "TLD_AI_TIMEOUT=1: a slow reply fails with AI_EHTTP in time" $? "rc=$rc $((t1 - t0)) s $(cat "$T/slow.txt")"
    (unset TLD_AI_HOST; limit 20 "$B/ai-defaults" timeout "$HOST") >"$T/dslow.txt"; rc=$?
    [ $rc = 0 ]; check "ai_defaults timeout: a slow reply fails in time" $? "$(cat "$T/dslow.txt")"

    TLD_AI_HOST=https://127.0.0.1:$CLOSED limit 20 "$B/ai-apis" AI_EHTTP 3 >"$T/https.txt"; rc=$?
    [ $rc = 0 ] && grep -q 'https is not supported' "$T/https.txt"
    check "https host: every API fails with AI_EHTTP" $? "rc=$rc
$(cat "$T/https.txt")"

    start_mock nm 0.93
    TLD_AI_HOST=$HOST TLD_AI_LLM=not-installed limit 20 "$B/ai-text" hi 2>"$T/nm.txt"; rc=$?
    [ $rc = 1 ] && grep -q 'AI_ENOMODEL' "$T/nm.txt" && [ "$(reqs nm)" = 0 ]
    check "a model that is not installed gives AI_ENOMODEL" $? "$(cat "$T/nm.txt")"
    TLD_AI_HOST=$HOST TLD_AI_LLM=m$(printf '%0400d' 0) limit 20 "$B/ai-text" hi 2>"$T/nl.txt"; rc=$?
    [ $rc = 1 ] && grep -q 'AI_EARG.*model name too long' "$T/nl.txt" && [ "$(reqs nm)" = 0 ]
    check "a model name too long gives AI_EARG, not a shortened name" $? "$(cat "$T/nl.txt")"
}

group_json() {
    start_mock js 0.93
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/js.cache limit 60 "$B/ai-special" "$T/sp" >"$T/sp.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "special characters round-trip through the reply" $? "$(cat "$T/sp.txt")"
    "$PY" - "$T/js.log" "$T/sp" <<'EOF'
import json, sys
prompt = open(sys.argv[2] + ".prompt", encoding="utf-8", newline="").read()
state = open(sys.argv[2] + ".state", encoding="utf-8", newline="").read()
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: ")]
chat = [r for r in reqs if "messages" in r]
dec = [r for r in reqs if "questions" in r]
assert len(chat) == 1 and len(dec) == 2, (len(chat), len(dec))
assert chat[0]["messages"][0]["content"] == prompt, "system prompt changed"
assert chat[0]["messages"][1]["content"] == prompt, "user prompt changed"
assert dec[0]["questions"]["q"]["instructions"] == prompt, "question changed"
assert dec[0]["state"] == {"ticket": 'réfund "now"', "n": 42, "ok": True}, dec[0]["state"]
assert dec[1]["state"] == state, "plain state changed"
EOF
    check "special characters reach the server intact" $? "logged requests differ"

    start_mock dy 0.93
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/dy.cache limit 60 "$B/ai-dyn" >"$T/dy.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "run-time descriptions: ai_fill_dyn, ai_choose_dyn, ai_rate_dyn" $? "$(cat "$T/dy.txt")"
    "$PY" - "$T/dy.log" <<'EOF2'
import json, sys
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: ")]
chat = [r for r in reqs if "messages" in r]
dec = [r for r in reqs if "questions" in r]
# the dyn and macro forms send the same requests: fill (dyn, macro, dyn_with),
# choose (dyn, macro, dyn_with), rate (dyn, macro, dyn_with); the 5-level rate is refused
assert len(chat) == 3, len(chat)
assert chat[0]["format"] == chat[1]["format"], "fill schemas differ"
assert chat[0]["messages"] == chat[1]["messages"], "fill prompts differ"
assert dec[0] == dec[1], "choose requests differ"
assert dec[3] == dec[4], "rate requests differ"
EOF2
    check "run-time descriptions send the same requests as the macros" $? "logged requests differ"

    start_mock ls 0.93
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/ls.cache limit 60 "$B/ai-list" mock >"$T/ls.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "lists: ai_fill and ai_fill_dyn with list members" $? "$(cat "$T/ls.txt")"
    l1=$(reqs ls)
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/ls.cache limit 60 "$B/ai-list" mock >"$T/ls2.txt" 2>&1; rc=$?
    [ $rc = 0 ] && [ "$(reqs ls)" = "$l1" ]
    check "lists: a rerun replays the lists from the cache" $? "rc=$rc new requests=$(( $(reqs ls) - l1 )) $(cat "$T/ls2.txt")"
    "$PY" - "$T/ls.log" <<'EOF3'
import json, sys
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: ")]
chat = [r for r in reqs if "messages" in r]
dec = [r for r in reqs if "questions" in r]
# ai_fill, ai_fill_dyn, then the decision on the JSON; the rerun sent nothing
assert len(chat) == 2 and len(dec) == 1, (len(chat), len(dec))
assert chat[0]["format"] == chat[1]["format"], "list schemas differ"
assert chat[0]["messages"] == chat[1]["messages"], "list prompts differ"
p = chat[0]["format"]["properties"]
assert p["facts"] == {"type": "array", "items": {"type": "string"},
                      "description": "One fact per entry"}, p["facts"]
assert p["issues"]["type"] == "array" and p["issues"]["description"] == "One entry per problem"
it = p["issues"]["items"]
assert it["type"] == "object" and it["required"] == ["title", "risk", "tags"], it
assert it["properties"]["tags"]["items"] == {"type": "string"}, it
assert json.dumps(chat[0]["format"], separators=(",", ":")) in chat[0]["messages"][-1]["content"], \
    "the prompt does not carry the schema"
st = dec[0]["state"]
assert isinstance(st, dict) and len(st["issues"]) == 2 and st["facts"] == ["mock facts 1", "mock facts 2"], st
EOF3
    check "lists: array schemas reach the server, the JSON reaches a decision" $? "logged requests differ"

    start_mock rt 0.93 --misfit-first 2
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/rt.cache limit 60 "$B/ai-list" retry >"$T/rt.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "list bounds: a list below its minimum fails, and is retried" $? "$(cat "$T/rt.txt")"
    "$PY" - "$T/rt.log" <<'EOF4'
import json, sys
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: ")]
# no retries: one request; then the default retries: a second misfit and the reply that fits
assert len(reqs) == 3, len(reqs)
assert reqs[0] == reqs[1] == reqs[2], "a retry changed the request"
p = reqs[0]["format"]["properties"]
assert (p["facts"]["minItems"], p["facts"]["maxItems"]) == (2, 3), p["facts"]
assert p["ids"]["minItems"] == 1 and "maxItems" not in p["ids"], p["ids"]
assert p["xs"]["maxItems"] == 2 and "minItems" not in p["xs"], p["xs"]
assert (p["tags"]["minItems"], p["tags"]["maxItems"]) == (1, 2), p["tags"]
assert "minItems" not in p["any"] and "maxItems" not in p["any"], p["any"]
EOF4
    check "list bounds: minItems and maxItems reach the server, a retry repeats the request" $? "logged requests differ"

    start_mock rl 0.93 --misfit-first 2
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/rl.cache limit 60 "$B/ai-list" retry-len >"$T/rl.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "max_len: a string over it fails, and is retried" $? "$(cat "$T/rl.txt")"
    "$PY" - "$T/rl.log" <<'EOF5'
import json, sys
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: ")]
assert len(reqs) == 3, len(reqs)
assert reqs[0] == reqs[1] == reqs[2], "a retry changed the request"
p = reqs[0]["format"]["properties"]
assert p["title"]["maxLength"] == 5, p["title"]
assert p["tags"]["items"]["maxLength"] == 3 and "maxLength" not in p["tags"], p["tags"]
assert "maxLength" not in p["x"], p["x"]
EOF5
    check "max_len: maxLength reaches the server, a retry repeats the request" $? "logged requests differ"
}

group_cache() {
    start_mock tf 0.93 --fail-first /api/chat:1
    # stdout only: the step lines on stderr say "answered in" first and "from the cache" after
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/tf.cache limit 60 "$B/ai-triage" tests/ai/ticket.txt >"$T/tf1.txt" 2>"$T/tf1.err"; rc=$?
    n1=$(reqs tf)
    [ $rc = 0 ] && [ "$(count '^fail:' tf)" = 1 ] && [ "$n1" = 5 ]
    check "transient failure: the retry succeeds" $? "rc=$rc calls=$n1 $(cat "$T/tf1.txt" "$T/tf1.err")"
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/tf.cache limit 60 "$B/ai-triage" tests/ai/ticket.txt >"$T/tf2.txt" 2>/dev/null
    n2=$(reqs tf)
    [ "$n2" = "$n1" ] && cmp -s "$T/tf1.txt" "$T/tf2.txt"
    check "transient failure: rerun replays without new requests" $? "new requests=$((n2 - n1))"

    start_mock cc 0.93
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/cc.cache limit 60 "$B/ai-par" 8 >"$T/cc1.txt" 2>&1 &
    a=$!
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/cc.cache limit 60 "$B/ai-par" 8 >"$T/cc2.txt" 2>&1 &
    b=$!
    wait $a; ra=$?
    wait $b; rb=$?
    "$PY" - "$T/cc.cache" <<'EOF'
import json, sys
lines = open(sys.argv[1]).read().split("\n")
assert lines[-1] == "", "no final newline"
recs = [json.loads(l) for l in lines[:-1]]
assert len(recs) == 68, len(recs)
for r in recs:
    assert set(r) >= {"key", "endpoint", "model", "digest", "request", "response", "seconds", "created"}
    assert r["key"].count("#") == 1
EOF
    [ $? = 0 ] && [ $ra = 0 ] && [ $rb = 0 ]
    check "two processes append to one cache: 68 valid lines" $? "rc=$ra/$rb"
    before=$(reqs cc)
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/cc.cache limit 60 "$B/ai-par" 8 >/dev/null 2>&1; rc=$?
    [ $rc = 0 ] && [ "$(reqs cc)" = "$before" ]
    check "the shared cache replays" $? "rc=$rc new requests=$(( $(reqs cc) - before ))"

    printf '{"key": "trunc' >>"$T/cc.cache"
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/cc.cache limit 60 "$B/ai-par" 8 >/dev/null 2>"$T/dmg.txt"; rc=$?
    [ $rc = 0 ] && [ "$(reqs cc)" = "$before" ] && grep -q 'skipped 1 damaged line' "$T/dmg.txt"
    check "a damaged last line is skipped with a warning" $? "rc=$rc $(tail -3 "$T/dmg.txt")"
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/cc.cache TLD_AI_FRESH=1 limit 60 "$B/ai-text" after >/dev/null 2>&1
    "$PY" -c "
import json,sys
ls=open(sys.argv[1]).read().split('\n')
json.loads(ls[-2])" "$T/cc.cache"
    check "an append after a damaged line starts on a new line" $? "last line not valid"
}

group_defaults() {
    start_mock d1 0.93
    (unset TLD_AI_HOST TLD_AI_DB TLD_AI_REVIEWS
     limit 60 "$B/ai-defaults" set "$HOST" "$T/d1.cache" "$T/d1rev" defaults) >"$T/d1.txt" 2>"$T/d1.err"; rc=$?
    [ $rc = 0 ]; check "ai_defaults: calls and validation" $? "rc=$rc
$(grep -v '^ok' "$T/d1.txt") $(cat "$T/d1.err")"
    "$PY" - "$T/d1.log" defaults <<'EOF'
import json, sys
reqs = [(l.split(" ", 2)[1], json.loads(l.split(" ", 2)[2])) for l in open(sys.argv[1]) if l.startswith("mock: ")]
def models(ep): return [r["model"] for p, r in reqs if p == ep]
env = sys.argv[2] == "env"
llm, dec, emb = ("inkling-2-mini:latest", "autotrust-jev:latest", "embeddinggemma-2:latest") if env \
    else ("alt-llm", "alt-decider", "alt-embedder")
assert models("/api/chat") == [llm, "other-model", llm], models("/api/chat")
assert models("/v1/systemone") == [dec, dec, "autotrust-jev"], models("/v1/systemone")
assert models("/api/embed") == [emb, "embeddinggemma-2", "embeddinggemma-2"], models("/api/embed")
for p, r in reqs:
    if p == "/api/chat":
        o = r["options"]
        assert r["messages"][0] == {"role": "system", "content": "DEFAULT-SYS"}, r
        assert o["seed"] == 9 and o["stop"] == ["DEFAULT-STOP"] and r["keep_alive"] == "5m", r
        assert o["temperature"] == (0.25 if r["model"] == llm else 0.75), r
    else:
        assert "options" not in r and "keep_alive" not in r and "system" not in r, r
    if p == "/api/embed":
        assert r["dimensions"] == 64, r
EOF
    check "ai_defaults: models per endpoint, opts only in chat, embed_dimensions in embed" $? "logged requests differ"
    [ -s "$T/d1.cache" ] && ls "$T"/d1rev/*.json >/dev/null 2>&1 && [ ! -e "$T/default.cache" ]
    check "ai_defaults: cache path and review directory" $? "files missing"

    start_mock d2 0.93
    TLD_AI_HOST=$HOST TLD_AI_LLM=inkling-2-mini:latest TLD_AI_DECIDER=autotrust-jev:latest \
        TLD_AI_EMBEDDER=embeddinggemma-2:latest TLD_AI_DB=$T/d2.cache TLD_AI_REVIEWS=$T/d2rev TLD_AI_TIMEOUT=5 \
        limit 60 "$B/ai-defaults" set "http://127.0.0.1:$CLOSED" "$T/d2.cache" "$T/d2rev" env >"$T/d2.txt" 2>"$T/d2.err"; rc=$?
    [ $rc = 0 ]; check "environment overrides ai_defaults (calls and validation)" $? "rc=$rc
$(grep -v '^ok' "$T/d2.txt") $(cat "$T/d2.err")"
    "$PY" - "$T/d2.log" env <<'EOF'
import json, sys
reqs = [(l.split(" ", 2)[1], json.loads(l.split(" ", 2)[2])) for l in open(sys.argv[1]) if l.startswith("mock: ")]
def models(ep): return [r["model"] for p, r in reqs if p == ep]
assert models("/api/chat") == ["inkling-2-mini:latest", "other-model", "inkling-2-mini:latest"], models("/api/chat")
assert models("/v1/systemone") == ["autotrust-jev:latest"] * 2 + ["autotrust-jev"], models("/v1/systemone")
assert models("/api/embed") == ["embeddinggemma-2:latest", "embeddinggemma-2", "embeddinggemma-2"]
EOF
    [ $? = 0 ] && [ -s "$T/d2.cache" ] && ls "$T"/d2rev/*.json >/dev/null 2>&1 && [ ! -e "$T/d2.cache.unused" ] && [ ! -e "$T/d2rev.unused" ]
    check "environment overrides ai_defaults (host, models, cache, reviews)" $? "logged requests or files differ"

    start_mock d4 0.93
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/d4.cache limit 60 "$B/ai-defaults" reset "$HOST" >"$T/d4.txt" 2>&1; rc=$?
    [ $rc = 0 ] && "$PY" - "$T/d4.log" <<'EOF'
import json, sys
reqs = [(l.split(" ", 2)[1], json.loads(l.split(" ", 2)[2])) for l in open(sys.argv[1]) if l.startswith("mock: ")]
chat = [(r["model"], r["messages"][0]["content"] if r["messages"][0]["role"] == "system" else None)
        for p, r in reqs if p == "/api/chat"]
emb = [(r["model"], r.get("dimensions")) for p, r in reqs if p == "/api/embed"]
assert chat == [("alt-llm", "RESET-SYS"), ("inkling-2-mini:latest", None),
                ("inkling-2-mini:latest", None)], chat
assert emb == [("embeddinggemma-2:latest", 64), ("embeddinggemma-2:latest", None)], emb
EOF
    check "ai_defaults: a later call replaces the defaults, NULL resets" $? "rc=$rc $(grep -v '^ok' "$T/d4.txt")"

    start_mock d3 0.93
    (unset TLD_AI_HOST; limit 60 "$B/ai-defaults" stress "$HOST") >"$T/d3.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "defaults changing while 8 threads call" $? "rc=$rc $(cat "$T/d3.txt")"

    limit 20 "$B/ai-defaults" afterexit >"$T/d5.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "calls after the exit cleanup fail cleanly" $? "rc=$rc $(cat "$T/d5.txt")"
}

group_sanitize() { # the examples as built (an ASAN build type adds the sanitizers)
    start_mock sa 0.93
    export TLD_AI_HOST=$HOST
    for run in first replay; do
        TLD_AI_DB=$T/sa.cache limit 120 "$B/ai-triage" tests/ai/ticket.txt >/dev/null 2>"$T/as1.txt"; r1=$?
        TLD_AI_DB=$T/sp.cache limit 120 "$B/ai-par" 8 >/dev/null 2>"$T/as2.txt"; r2=$?
        TLD_AI_DB=$T/sd.cache limit 120 "$B/ai-defaults" stress "$HOST" >/dev/null 2>"$T/as3.txt"; r3=$?
        n=$(cat "$T/as1.txt" "$T/as2.txt" "$T/as3.txt" | grep -c -E 'runtime error|AddressSanitizer|LeakSanitizer')
        [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ] && [ "$n" = 0 ]
        check "sanitizers, $run run: triage, par, defaults stress" $? "rc=$r1/$r2/$r3 reports=$n"
        grep -h -E -A5 'SUMMARY|runtime error' "$T/as1.txt" "$T/as2.txt" "$T/as3.txt" | head -40
    done
}

group_tsan() {
    start_mock ts 0.93
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/ts.cache TLD_AI_FRESH=1 limit 300 "$B/ai-par-tsan" 8 >/dev/null 2>"$T/tsan.txt"; r1=$?
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/ts2.cache limit 300 "$B/ai-defaults-tsan" stress "$HOST" >/dev/null 2>"$T/tsan2.txt"; r2=$?
    TLD_AI_HOST=http://127.0.0.1:$CLOSED TLD_AI_DB=$T/ts3.cache limit 300 "$B/ai-send-tsan" parallel >/dev/null 2>"$T/tsan3.txt"; r3=$?
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/ts4.cache limit 300 "$B/ai-send-tsan" switch >/dev/null 2>"$T/tsan4.txt"; r4=$?
    limit 300 "$B/ai-conn-tsan" >/dev/null 2>"$T/tsan5.txt"; r5=$?
    n=$(cat "$T/tsan.txt" "$T/tsan2.txt" "$T/tsan3.txt" "$T/tsan4.txt" "$T/tsan5.txt" | grep -c 'WARNING: ThreadSanitizer')
    [ "$n" -eq 0 ] && [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ] && [ $r4 = 0 ] && [ $r5 = 0 ]
    check "ThreadSanitizer: par on 8 threads, defaults stress, send parallel and switch, connections" $? "rc=$r1/$r2/$r3/$r4/$r5, $n warnings"
    # its splits and large replies take longest: the ThreadSanitizer job runs them (ci/job.sh tsan)
    limit 300 "$B/ai-stream-tsan" request arg prompt lines errors timeout cancel retry joined cache send send-cache \
        threads threads-cache >"$T/tsan6.txt" 2>&1; r6=$?
    [ $r6 = 0 ] && ! grep -q 'WARNING: ThreadSanitizer' "$T/tsan6.txt"
    check "ThreadSanitizer: streamed replies" $? "rc=$r6 $(grep -v '^ok' "$T/tsan6.txt" | head -80)"
    limit 300 "$B/ai-backend-tsan" route replay stream threads threads-cache ask >"$T/tsan7.txt" 2>&1; r7=$?
    [ $r7 = 0 ] && ! grep -q 'WARNING: ThreadSanitizer' "$T/tsan7.txt"
    check "ThreadSanitizer: models of a backend" $? "rc=$r7 $(grep -v '^ok' "$T/tsan7.txt" | head -80)"
    [ "$n" -eq 0 ] || head -80 "$T/tsan.txt" "$T/tsan2.txt" "$T/tsan3.txt" "$T/tsan4.txt" "$T/tsan5.txt"
}

group_oom() { # allocation-failure sweep over the ai module (tests/oom/oom_ai.c)
    start_mock oom 0.93 --gen 0
    bin=$(cd "$B" && pwd)
    mkdir -p "$T/oom"
    (cd "$T/oom" && TLD_AI_HOST=$HOST TLD_AI_DB=$T/oom.cache TLD_AI_REVIEWS=$T/oom-reviews \
        TLD_AI_FRESH=1 TLD_AI_TIMEOUT=20 ASAN_OPTIONS=detect_leaks=0 limit 900 "$bin/oom-ai") \
        2>"$T/oom.txt"; rc=$?
    check "allocation-failure sweep over the ai module ($(reqs oom) mock requests)" $rc "rc=$rc"
    if [ $rc = 0 ]; then # a streamed reply from the cache: every run replays the entry that the first program stores
        for s in stream:0 stream_replay; do
            o1=${o2:-0}
            (cd "$T/oom" && TLD_AI_HOST=$HOST TLD_AI_DB=$T/oom2.cache TLD_AI_TIMEOUT=20 ASAN_OPTIONS=detect_leaks=0 \
                limit 300 "$bin/oom-ai" $s) 2>"$T/oom.txt" || rc=1
            o2=$(reqs oom)
        done
        [ $rc = 0 ] && [ -s "$T/oom2.cache" ] && [ "$o1" = "$o2" ]; rc=$?
        check "allocation-failure sweep over a streamed reply from the cache" $rc "new requests=$((o2 - o1))"
    fi
    if [ $rc != 0 ]; then
        grep -v '^ OK ' "$T/oom.txt" | head -40
        for f in "$T"/oom/oom-*.err; do [ -f "$f" ] && { echo "---- $f"; head -60 "$f"; }; done
    fi
}

group_toolcalls() {
    start_mock tl 0.93
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/tl.cache limit 60 "$B/ai-chat" mock >"$T/tl.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "chat: tool calls, results, a final answer, a second turn, ai_reset between" $? "$(cat "$T/tl.txt")"
    t1=$(reqs tl)
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/tl.cache limit 60 "$B/ai-chat" mock >"$T/tl2.txt" 2>&1; rc=$?
    [ $rc = 0 ] && [ "$(reqs tl)" = "$t1" ]
    check "chat: a rerun replays the whole conversation from the cache" $? "rc=$rc new requests=$(( $(reqs tl) - t1 ))"
    "$PY" - "$T/tl.log" <<'EOF'
import json, sys
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: /api/chat ")]
assert len(reqs) == 6, len(reqs)
r1, r2, r3, r4, plain, restored = reqs
tools = r1["tools"]
assert [t["type"] for t in tools] == ["function"] * 3
assert [t["function"]["name"] for t in tools] == ["weather", "calc", "lookup"]
assert tools[0]["function"]["parameters"] == {"type": "object", "properties": {"city": {"type": "string",
        "maxLength": 40, "description": "The city name"}}, "required": ["city"]}, tools[0]
assert all(r["tools"] == tools for r in (r2, r3, r4)), "tools changed between runs"
assert "format" not in r1 and r1["stream"] is False and r1["options"]["temperature"] == 0
assert r1["messages"] == [{"role": "system", "content": "Use the tools."},
                          {"role": "user", "content": "What is the weather in Perth, and 2 + 3?"}], r1["messages"]
m = r2["messages"]
assert m[:2] == r1["messages"]
a = m[2]
assert a["role"] == "assistant" and a["content"] == "" and a["thinking"] == "Mock thinking: calling 3 tools", a
assert [c["function"]["name"] for c in a["tool_calls"]] == ["weather", "calc", "lookup"]
assert a["tool_calls"][0]["function"]["arguments"] == {"city": "mock city"}
assert m[3:] == [{"role": "tool", "tool_name": "weather", "content": "Perth: 24 C, sunny"},
                 {"role": "tool", "tool_name": "calc", "content": "5"},
                 {"role": "tool", "tool_name": "lookup", "content": "found"}], m[3:]
assert r3["messages"][:6] == m and r3["messages"][6]["role"] == "assistant" \
    and r3["messages"][7] == {"role": "user", "content": "And in London?"}
assert len(r4["messages"]) == len(r3["messages"]) + 4
assert "tools" not in plain and plain["messages"] == [{"role": "user", "content": "hi"}]
# the conversation restored with ai_chat_msg, ai_chat_assistant, ai_chat_user and
# ai_chat_result: the same turns as the model's (its thinking and the calls' type and
# index are not kept), then the new user message
def turn(m):
    t = {k: m[k] for k in ("role", "content", "tool_name") if k in m}
    if m.get("tool_calls"):
        t["calls"] = [(c["function"]["name"], c["function"]["arguments"]) for c in m["tool_calls"]]
    return t
rm = restored["messages"]
assert restored["tools"] == tools
assert [turn(m) for m in rm[:len(r4["messages"])]] == [turn(m) for m in r4["messages"]], rm
assert rm[len(r4["messages"])]["role"] == "assistant" and "weather=London: 9 C" in rm[len(r4["messages"])]["content"]
assert rm[-1] == {"role": "user", "content": "And in Tokyo?"} and len(rm) == len(r4["messages"]) + 2, rm[-2:]
EOF
    check "chat: tools, the echoed reply and the tool messages reach the server" $? "logged requests differ"

    start_mock tm 0.93 --tool-misfit 2
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/tm.cache limit 60 "$B/ai-chat" misfit >"$T/tm.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "chat: arguments that do not fit fail, and are retried" $? "$(cat "$T/tm.txt")"
    "$PY" - "$T/tm.log" <<'EOF'
import json, sys
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: /api/chat ")]
assert len(reqs) == 4, len(reqs)          # A fails, B misfit + retry, A again
assert reqs[0] == reqs[1] == reqs[2] == reqs[3], "a failed reply changed the conversation or a retry the request"
EOF
    check "chat: a failed run leaves the conversation as it was" $? "logged requests differ"

    start_mock tu 0.93 --tool-unknown 1
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/tu.cache limit 60 "$B/ai-chat" unknown >"$T/tu.txt" 2>&1; rc=$?
    [ $rc = 0 ] && [ "$(reqs tu)" = 2 ]
    check "chat: a call of a tool that was not offered is AI_ESCHEMA" $? "rc=$rc $(cat "$T/tu.txt")"
}

group_optional() { # opt(kind): the model gives every member, then only the required ones
    start_mock given 0.93
    optional_run given
    start_mock left-out 0.93 --required-only
    optional_run left-out
}
optional_run() { # optional_run given|left-out, the mode of ai-optional and the mock's log
    m=$1
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/$m.cache limit 60 "$B/ai-optional" "$m" >"$T/$m.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "optional members $m: ai_fill, ai_fill_dyn, a tool's arguments" $? "$(cat "$T/$m.txt")"
    o1=$(reqs "$m")
    TLD_AI_HOST=$HOST TLD_AI_DB=$T/$m.cache limit 60 "$B/ai-optional" "$m" >"$T/$m.2.txt" 2>&1; rc=$?
    [ $rc = 0 ] && [ "$(reqs "$m")" = "$o1" ]
    check "optional members $m: a rerun replays from the cache" $? "rc=$rc new requests=$(( $(reqs "$m") - o1 )) $(cat "$T/$m.2.txt")"
    "$PY" - "$T/$m.log" "$m" <<'EOF'
import json, sys
reqs = [json.loads(l.split(" ", 2)[2]) for l in open(sys.argv[1]) if l.startswith("mock: /api/chat ")]
# ai_fill, ai_fill_dyn, then the conversation: the calls, the answer; no retries
assert len(reqs) == 4, len(reqs)
fill, dyn, run1, run2 = reqs
assert fill["format"] == dyn["format"] and fill["messages"] == dyn["messages"], "the two forms differ"
f = fill["format"]
assert f["required"] == ["path"], f["required"]
assert list(f["properties"]) == ["path", "s", "x", "i", "b", "ss", "xs", "is", "bs", "recs"], f
assert f["properties"]["ss"]["maxItems"] == 2 and f["properties"]["s"]["maxLength"] == 9, f
assert f["properties"]["recs"]["items"]["required"] == ["id"], f
params = [t["function"]["parameters"] for t in run1["tools"]]
assert params[0] == f, "a tool's parameters are not the schema ai_fill sends"
assert "required" not in params[1] and list(params[1]["properties"]) == ["n", "tag"], params[1]
sent = [c["function"]["arguments"] for c in run2["messages"][1]["tool_calls"]]
if sys.argv[2] == "given":
    assert len(sent[0]) == 10 and sent[1] == {"n": 1, "tag": "mock tag"}, sent
else:
    assert sent == [{"path": "mock path"}, {}], sent
EOF
    check "optional members $m: \"required\" lists only the others" $? "logged requests differ"
}

group_send() { # ai_config.send: a C function answers, TLD_AI_HOST must not matter
    TLD_AI_DB=off limit 60 "$B/ai-send" calls send "$T/fn.raw" >"$T/s1.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "send: every kind of call, with TLD_AI_HOST at a closed port" $? "rc=$rc $(cat "$T/s1.txt")"
    start_mock sd 0.93 --raw "$T/mock.raw"
    TLD_AI_HOST=$HOST TLD_AI_DB=off limit 60 "$B/ai-send" calls http >"$T/s2.txt" 2>&1; rc=$?
    [ $rc = 0 ] && [ "$(grep -c . "$T/mock.raw")" = 7 ] && cmp "$T/fn.raw" "$T/mock.raw" >>"$T/s2.txt" 2>&1
    check "send: the function gets the paths and bodies the server gets, byte for byte" $? "rc=$rc $(cat "$T/s2.txt")"
    for h in "https://127.0.0.1:$CLOSED" ftp://nowhere; do
        TLD_AI_HOST=$h TLD_AI_DB=off limit 60 "$B/ai-send" calls send >"$T/s3.txt" 2>&1; rc=$?
        [ $rc = 0 ]; check "send: an unusable TLD_AI_HOST (${h%%:*}://) does not matter" $? "rc=$rc $(cat "$T/s3.txt")"
    done
    TLD_AI_DB=off limit 60 "$B/ai-send" errors >"$T/s4.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "send: failures and replies that are no answer" $? "rc=$rc $(cat "$T/s4.txt")"
    TLD_AI_DB=off limit 60 "$B/ai-send" parallel >"$T/s5.txt" 2>&1; rc=$?
    [ $rc = 0 ]; check "send: ai_parallel on 8 threads" $? "rc=$rc $(cat "$T/s5.txt")"

    TLD_AI_HOST=$HOST TLD_AI_DB=$T/sw.cache limit 60 "$B/ai-send" switch >"$T/s6.txt" 2>&1; rc=$?
    [ $rc = 0 ] && "$PY" - "$T/sw.cache" <<'EOF'
import json, sys
got = [json.loads(l)["digest"] for l in open(sys.argv[1])]
s, a, b = "sha256:aaa", "sha256:a", "sha256:b"      # the mock's, the two functions'
assert got == [s, a, a, b, s, b, s, a, b], got
EOF
    check "send: server, function, other function, NULL: each with its own digests" $? "rc=$rc $(cat "$T/s6.txt")"

    r=""
    for run in "sha256:one 1" "sha256:one 0" "sha256:two 1" "sha256:one 0"; do
        # shellcheck disable=SC2086
        TLD_AI_DB=$T/sc.cache limit 60 "$B/ai-send" cache $run >"$T/s7.txt" 2>&1 || r="$r [$run: $(cat "$T/s7.txt")]"
    done
    [ -z "$r" ]; check "send: the cache replays an answer, but not for another digest" $? "$r"
}

group_backend() { # ai_backend beside a server; tests/ai/backend.c has the rest
    start_mock be 0.93 --gen 0
    for m in first replay; do
        TLD_AI_HOST=$HOST TLD_AI_DB=$T/be.cache limit 120 "$B/ai-backend" mix $m >"$T/be.txt" 2>&1; rc=$?
        [ $rc = 0 ] && [ "$(reqs be)" = 44 ]
        check "backend: local models and a backend's in one program, $m run" $? "rc=$rc posts=$(reqs be) $(cat "$T/be.txt")"
    done
}

group_streamed() { # the conversation of toolcalls, streamed; tests/ai/stream.c has the rest
    for m in mock mock-stream; do
        start_mock st-$m 0.93 --raw "$T/$m.raw"
        TLD_AI_HOST=$HOST TLD_AI_DB=$T/$m.cache limit 60 "$B/ai-chat" $m >"$T/st.txt" 2>&1; rc=$?
        [ $rc = 0 ] && [ "$(reqs st-$m)" = 6 ]
        check "stream: a conversation with tools, ai-chat $m" $? "rc=$rc requests=$(reqs st-$m) $(cat "$T/st.txt")"
    done
    sed 's/"stream":false/"stream":true/' "$T/mock.raw" | cmp - "$T/mock-stream.raw" >"$T/st.txt" 2>&1
    check "stream: the same requests, but for \"stream\": true" $? "$(cat "$T/st.txt")"
    for m in mock mock-stream; do     # what the one has stored, the other replays
        other=mock; [ $m = mock ] && other=mock-stream
        TLD_AI_HOST=$HOST TLD_AI_DB=$T/$m.cache limit 60 "$B/ai-chat" $other >"$T/st.txt" 2>&1; rc=$?
        [ $rc = 0 ] && [ "$(reqs st-mock-stream)" = 6 ]
        check "stream: ai-chat $other replays the cache of ai-chat $m" $? "rc=$rc $(cat "$T/st.txt")"
    done
    "$PY" - "$T/mock.cache" "$T/mock-stream.cache" <<'EOF'
import json, sys
plain, streamed = ([json.loads(l) for l in open(p)] for p in sys.argv[1:])
assert len(plain) == len(streamed) == 6, (len(plain), len(streamed))
for a, b in zip(plain, streamed):
    for k in ("key", "endpoint", "model", "digest", "request"):
        assert a[k] == b[k], (k, a[k], b[k])
    assert a["request"]["stream"] is False
    ra, rb = a["response"], b["response"]
    assert json.dumps(ra["message"]) == json.dumps(rb["message"]), (ra["message"], rb["message"])
    for k in ("model", "done", "prompt_eval_count", "eval_count", "total_duration"):
        assert ra[k] == rb[k], (k, ra, rb)
EOF
    check "stream: both caches have the same keys, requests and replies" $? "entries differ"
}

case $GROUP in
all) for g in plumbing noserver http json cache defaults toolcalls optional send streamed; do group_$g; done ;;
plumbing | noserver | http | json | cache | defaults | toolcalls | optional | send | streamed | backend | sanitize | tsan | oom) group_$GROUP ;;
*) echo "unknown group $GROUP"; exit 2 ;;
esac

[ $FAIL = 0 ] && echo "all tests passed" || echo "some tests failed"
exit $FAIL
