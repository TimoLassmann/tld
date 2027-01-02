#!/bin/sh
# tests/cloud/run.sh GROUP BIN_DIR [SUFFIX]
# Tests of tld_cloud.h against tests/cloud/mock_anthropic.py, a strict stand-in for the
# Messages API that returns canned answers. They say nothing about how real models answer.
# Nothing here contacts a provider: every program has a fake key and a base URL on this
# machine, or runs without the first and fails. Run from the repository root (ctest does).
# SUFFIX: of the programs of another build, as -tsan.
#
# GROUP: mock cache secret tls example real-api-on-mock threads batch batch-crash batch-threads oom
set -u
GROUP=$1
B=$2
X=${3:-}
T=$(mktemp -d "${TMPDIR:-/tmp}/cloud-test.XXXXXX")
KEY=sk-test-THIS-IS-NOT-A-KEY-0123456789        # as in cloud.c
FAIL=0
WORDS=$T/words  # what no file may hold; not an argument of grep, since cloud-secret looks at those of all processes
printf '%s\nx-api-key\n' "$KEY" >"$WORDS"
PIDS=""

cleanup() {
    for p in $PIDS; do kill "$p" 2>/dev/null; done
    wait 2>/dev/null
    rm -rf "$T"
}
trap cleanup EXIT INT TERM

# the mocks' interpreter, as in tests/ai/run.sh
if command -v uv >/dev/null 2>&1; then
    PY=$(uv run --no-project python -c 'import sys; print(sys.executable)' 2>/dev/null)
fi
[ -n "${PY:-}" ] || PY=$(command -v python3)
[ -n "$PY" ] || { echo "FAIL  no python for the mock server"; exit 1; }

# No real key, server or proxy of whoever runs this reaches a program below.
unset ANTHROPIC_API_KEY ANTHROPIC_WORKSPACE_ID TLD_AI_KEY_CMD TLD_AI_LLM TLD_AI_DECIDER TLD_AI_EMBEDDER TLD_AI_NUM_CTX TLD_AI_TIMEOUT TLD_AI_FRESH
unset http_proxy https_proxy HTTPS_PROXY all_proxy ALL_PROXY
free_port() { "$PY" -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1])'; }
CLOUD_CLOSED=$(free_port)
export CLOUD_CLOSED TLD_AI_HOST=http://127.0.0.1:$CLOUD_CLOSED TLD_AI_DB=off TLD_AI_REVIEWS=$T/reviews

# The batch groups fork step after step from a process that may have threads, of the system's libraries: ThreadSanitizer, and
# under it macOS, would end the children for that alone.
if grep -q -a __tsan_init "$B/cloud-test$X"; then
    export TSAN_OPTIONS="${TSAN_OPTIONS:+$TSAN_OPTIONS:}die_after_fork=0" OBJC_DISABLE_INITIALIZE_FORK_SAFETY=YES
fi

# start NAME SCRIPT [ARGS...]: run SCRIPT PORT ARGS, wait until it listens; sets PORT
start() {
    name=$1 script=$2
    shift 2
    PORT=$(free_port)
    MOCK_KEY=$KEY "$PY" "$script" "$PORT" "$@" 2>"$T/$name.err" &
    PIDS="$PIDS $!"
    "$PY" - "$PORT" <<'PY' || { echo "FAIL  $name did not start"; cat "$T/$name.err"; exit 1; }
import socket, sys, time
for _ in range(200):
    try:
        socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=1).close()
        sys.exit(0)
    except OSError:
        time.sleep(0.05)
sys.exit(1)
PY
}
start_mock() { # NAME: sets CLOUD_MOCK and CLOUD_LOG
    : >"$T/$1.log"
    start "$1" tests/cloud/mock_anthropic.py "$T/$1.log"
    export CLOUD_MOCK=http://127.0.0.1:$PORT CLOUD_LOG=$T/$1.log
}
check() { # NAME RESULT(0 = pass) DETAIL
    if [ "$2" = 0 ]; then echo "PASS  $1"; else echo "FAIL  $1: $3"; FAIL=1; fi
}
run() { # NAME CLOUD_TEST_GROUP...: run cloud-test, show what went wrong
    what=$1
    shift
    "$B/cloud-test$X" "$@" >"$T/out" 2>"$T/err"; rc=$?
    grep -q -E 'Sanitizer|runtime error' "$T/err" && rc=1
    n=$(grep -c '^ok' "$T/out")
    check "$what ($n checks)" $rc "rc=$rc
$(grep -v '^ok' "$T/out" | head -60)
$(head -60 "$T/err")"
}

group_mock() {
    start_mock m
    MOCK_KEY=$KEY "$PY" tests/cloud/strict.py "$CLOUD_MOCK" MOCK_KEY >"$T/strict" 2>&1; rc=$?
    check "the mock refuses what the API refuses ($(grep -c '^ok' "$T/strict") requests)" $rc "$(grep -v '^ok' "$T/strict")"
    run "text, structs, conversations, streams, HTTP" text struct chat stream http
    [ ! -s "$T/m.err" ]; check "the mock ran without an error" $? "$(head -30 "$T/m.err")"
}

group_threads() {
    start_mock t
    run "cloud and local models on 8 threads" threads changes
}

# The mock for batches: a directory that the key is looked for in afterwards
batch_mock() {
    start_mock b
    export CLOUD_DIR=$T/batch
    mkdir "$CLOUD_DIR"
}
group_batch() { # submit, collect, results of every kind, splitting
    batch_mock
    run "batches: run again, collect, replay" batch batch-mixed batch-cancel batch-io batch-secret batch-workspace
    : >"$T/b.log"
    "$B/cloud-test-small" batch-split >"$T/out" 2>"$T/err"; rc=$?
    check "batches of limited size ($(grep -c '^ok' "$T/out") checks)" $rc "rc=$rc $(grep -v '^ok' "$T/out"; cat "$T/err")"
    key=$KEY; unset KEY
    # a batch file as it is left behind: it holds the prompts, and no key
    TLD_AI_DB=off ANTHROPIC_API_KEY=$key "$B/cloud-example-batch" -u "$CLOUD_MOCK" -b "$T/x.batch" README.md CHANGELOG.md >"$T/out" 2>"$T/err"; rc=$?
    [ $rc = 0 ] && grep -q '^README.md: ' "$T/out" && grep -q '^cost: \$0\.0' "$T/out"
    check "the example of batches" $? "rc=$rc $(cat "$T/out" "$T/err")"
    made=$(grep -c '"made"' "$T/b.log")
    "$B/cloud-example-batch" -u "$CLOUD_MOCK" -b "$T/x.batch" README.md CHANGELOG.md >"$T/out2" 2>"$T/err"; rc=$?
    [ $rc = 0 ] && cmp -s "$T/out" "$T/out2" && [ "$made" = "$(grep -c '"made"' "$T/b.log")" ]
    check "run again, it prints the same and needs no key" $? "rc=$rc $(cat "$T/out2" "$T/err")"
    grep -q '"t":"result"' "$T/x.batch" && ! grep -q -i -F -f "$WORDS" "$T/x.batch" "$T/out" "$T/err"
    check "no key in the batch file" $? "$(wc -c <"$T/x.batch") bytes"
    [ ! -s "$T/b.err" ]; check "the mock ran without an error" $? "$(head -30 "$T/b.err")"
}
group_batch_crash() { # never two batches for one
    batch_mock
    run "a clock that is wrong" batch-clock # first: the next group leaves batches that run
    run "interrupted submissions" batch-lost
    start_mock k # another: batches of the same size that still run there could be the ones looked for
    run "a program killed at any point" batch-killed
    [ ! -s "$T/b.err" ] && [ ! -s "$T/k.err" ]; check "the mocks ran without an error" $? "$(head -30 "$T/b.err" "$T/k.err")"
}
group_batch_threads() {
    batch_mock
    run "batches on threads" batch-threads
    # macOS ends a process that forks and then uses its frameworks, which is what libcurl does under this tool
    [ "$X" = -tsan ] || run "batches in several processes" batch-race
}

group_cache() { # a second run replays the first, without a key
    start_mock c
    export TLD_AI_DB=$T/cloud.cache
    run "a first run stores its replies" cache-first
    run "a second run sends nothing and needs no key" cache-again
    ! grep -q -i -F -f "$WORDS" "$T/cloud.cache" && [ -s "$T/cloud.cache" ]
    check "the cache file holds no key" $? "$(wc -c <"$T/cloud.cache") bytes"
}

group_secret() { # the key is in nothing that is written, and in no argument list
    start_mock s
    export TLD_AI_DB=$T/secret.cache CLOUD_KEYFILE=$T/key CLOUD_PS=$T/ps
    printf '%s\n' "$KEY" >"$T/key"
    run "errors without the key" secret
    cp "$T/out" "$T/secret.out"
    cp "$T/err" "$T/secret.err"
    run "a key from a command" argv
    grep -q 'cloud-test' "$T/ps"; check "the argument lists were seen" $? "$(head -5 "$T/ps")"
    found=$(grep -l -e "$KEY" "$T/secret.out" "$T/secret.err" "$T/out" "$T/err" "$T/ps" "$T/secret.cache" "$T/s.log" "$T/s.err")
    [ -z "$found" ] && [ -s "$T/secret.cache" ]
    check "the key is in no output, error, cache file or argument list" $? "$found"
}

group_tls() { # a server with a certificate that nobody vouches for
    command -v openssl >/dev/null 2>&1 || { echo "SKIP  tls: no openssl to make a certificate"; return; }
    openssl req -x509 -newkey rsa:2048 -nodes -keyout "$T/tls.key" -out "$T/tls.crt" -days 2 -subj /CN=127.0.0.1 \
        -addext subjectAltName=IP:127.0.0.1 >"$T/openssl" 2>&1 || { check "make a certificate" 1 "$(cat "$T/openssl")"; return; }
    : >"$T/tls.log"
    start tls tests/cloud/mock_anthropic.py "$T/tls.log" --tls "$T/tls.crt" "$T/tls.key"
    export CLOUD_MOCK=https://127.0.0.1:$PORT CLOUD_TLS=https://127.0.0.1:$PORT CLOUD_LOG=$T/tls.log
    run "an unknown certificate is refused" tls
    [ ! -s "$T/tls.log" ]; check "and nothing was sent to its server" $? "$(cat "$T/tls.log")"
    CLOUD_CA=$T/tls.crt run "a known one is not" tls-known
}

group_example() { # examples/cloud.c: a Claude model and a local one
    start_mock e
    start ollama tests/ai/mock_ollama.py 0.93
    printf 'Dear team, I was charged twice for invoice 1234.\n' >"$T/mail.txt"
    ANTHROPIC_API_KEY=$KEY TLD_AI_HOST=http://127.0.0.1:$PORT "$B/cloud-example" -u "$CLOUD_MOCK" "$T/mail.txt" >"$T/out" 2>"$T/err"; rc=$?
    [ $rc = 0 ] && grep -q '^cost: \$0\.0' "$T/out" && grep -q '"/v1/messages"' "$T/e.log" && grep -q '^mock: ' "$T/ollama.err"
    check "the example asks both models and prints the cost" $? "rc=$rc $(cat "$T/out" "$T/err")"
    TLD_AI_HOST=http://127.0.0.1:$PORT "$B/cloud-example" -u "$CLOUD_MOCK" "$T/mail.txt" >"$T/out" 2>"$T/err"; rc=$?
    [ $rc = 1 ] && grep -q 'ANTHROPIC_API_KEY' "$T/err"
    check "without a key it says so" $? "rc=$rc $(cat "$T/out" "$T/err")"
}

group_real_api_on_mock() { # cloud/claude_real_api_test.c, which is made for the real API: that it runs, and what it says of a failure
    start_mock l
    key=$KEY; unset KEY
    ANTHROPIC_API_KEY=$key "$B/claude-real-api-test" -u "$CLOUD_MOCK" >"$T/out" 2>"$T/err"; rc=$?
    n=$(grep -c '^ok' "$T/out")
    [ $rc = 0 ] && grep -q '^0 failed, 0 open' "$T/out"
    check "every part of the real-API test, on the mock ($n checks)" $? "rc=$rc $(cat "$T/out" "$T/err")"
    for want in 3 0; do # sent by one process, fetched by the next
        ANTHROPIC_API_KEY=$key "$B/claude-real-api-test" -u "$CLOUD_MOCK" -b "$T/live.batch" >"$T/out" 2>"$T/err"; rc=$?
        [ $rc = $want ]; check "its batch, exit code $want" $? "rc=$rc $(cat "$T/out" "$T/err")"
    done
    "$B/claude-real-api-test" -u "$CLOUD_MOCK" >"$T/out" 2>"$T/err"; rc=$?
    [ $rc = 1 ] && [ "$(grep -c '^FAIL' "$T/out")" = 1 ]
    check "without a key it fails once and ends" $? "rc=$rc $(cat "$T/out" "$T/err")"
}

group_oom() { # every allocation fails in turn (tests/oom/oom_cloud.c)
    start_mock o
    bin=$(cd "$B" && pwd)
    mkdir -p "$T/oom"
    (cd "$T/oom" && ASAN_OPTIONS=detect_leaks=0 "$bin/oom-cloud") 2>"$T/oom.txt"; rc=$?
    check "allocation-failure sweep over tld_cloud.h" $rc "rc=$rc
$(grep -v '^ OK ' "$T/oom.txt" | head -40)
$(for f in "$T"/oom/oom-*.err; do [ -f "$f" ] && head -60 "$f"; done)"
}

case $GROUP in
mock | cache | secret | tls | example | threads | batch | oom) group_$GROUP ;;
batch-crash) group_batch_crash ;;
real-api-on-mock) group_real_api_on_mock ;;
batch-threads) group_batch_threads ;;
*) echo "unknown group $GROUP"; exit 2 ;;
esac
exit $FAIL
