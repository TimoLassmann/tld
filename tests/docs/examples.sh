#!/bin/sh
# tests/docs/examples.sh TLDDOC CC SRC_DIR WORK_DIR tld|cloud|doc [CFLAGS [LIBCURL]]
# Every code example in the doc comments of tld.h (tld), tld_cloud.h (cloud) or tld_doc.h (doc) compiles,
# links and runs without failing or crashing. tlddoc --examples writes each example as
# its own program (WORK_DIR/tld-NN.c, WORK_DIR/tld_doc-NN.c, ...). CFLAGS are the build's own
# (a sanitizer build passes its -fsanitize flags).
#
# The tld.h examples run with tests/ai/mock_ollama.py as their server, a MOCK that
# returns canned answers to the ai_ calls: this checks that the examples work as C
# programs, not what a real model answers. They never contact a real Ollama. The
# tld_cloud.h examples have a mock provider too, tests/cloud/mock_anthropic.py: their
# implementation is built from a copy of tld_cloud.h whose address of the provider is the
# mock's, and the key is a fake, so none can reach the provider. tld_doc.h needs no server.
set -u
TLDDOC=$1
CC=$2
SRC=$3
W=$4
WHICH=$5
CFLAGS=${6:-}
CURL=${7:-}
case $WHICH in
tld) stem=tld; header=tld.h ;;
cloud) stem=tld_cloud; header=tld_cloud.h ;;
doc) stem=tld_doc; header=tld_doc.h ;;
*) echo "usage: examples.sh TLDDOC CC SRC_DIR WORK_DIR tld|cloud|doc"; exit 2 ;;
esac
MOCK_PID=""
CLOUD_PID=""
cleanup() { [ -n "$MOCK_PID" ] && kill "$MOCK_PID" 2>/dev/null; [ -n "$CLOUD_PID" ] && kill "$CLOUD_PID" 2>/dev/null; wait 2>/dev/null; }
trap cleanup EXIT INT TERM

rm -rf "$W"
mkdir -p "$W"
W=$(cd "$W" && pwd)       # the examples run there, and may leave files
"$TLDDOC" --examples "$W" "$SRC" >/dev/null || exit 1

F="$CFLAGS -std=c11 -Wall -Wextra -Werror -Wno-unused-variable -Wno-unused-but-set-variable \
   -Wno-unused-label -Wno-unused-function -I$SRC"
if [ "$WHICH" != doc ]; then
        # The mock's interpreter: uv's python when uv is installed, else python3 (as in
        # tests/ai/run.sh).
        PY=""
        if command -v uv >/dev/null 2>&1; then
                PY=$(uv run --no-project python -c 'import sys; print(sys.executable)' 2>/dev/null)
        fi
        [ -n "$PY" ] || PY=$(command -v python3)
        [ -n "$PY" ] || { echo "FAIL  no python for the mock server"; exit 1; }
        PORT=$("$PY" -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1])')
        "$PY" "$SRC/tests/ai/mock_ollama.py" "$PORT" 2>"$W/mock.log" &
        MOCK_PID=$!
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
        if [ "$WHICH" = cloud ]; then
                CLOUD_PORT=$("$PY" -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1])')
                unset TLD_AI_KEY_CMD ANTHROPIC_WORKSPACE_ID http_proxy https_proxy HTTPS_PROXY all_proxy ALL_PROXY
                export ANTHROPIC_API_KEY=sk-test-doc-examples
                MOCK_KEY=$ANTHROPIC_API_KEY "$PY" "$SRC/tests/cloud/mock_anthropic.py" "$CLOUD_PORT" "$W/cloud.log" 2>"$W/cloud.err" &
                CLOUD_PID=$!
                "$PY" -c 'import socket,sys,time
for _ in range(200):
    try: socket.create_connection(("127.0.0.1", int(sys.argv[1])), 1).close(); sys.exit(0)
    except OSError: time.sleep(0.05)
sys.exit(1)' "$CLOUD_PORT" || { echo "FAIL  mock provider did not start"; exit 1; }
                mkdir -p "$W/copy"
                sed "s|\"https://api\.[a-z.]*\"|\"http://127.0.0.1:$CLOUD_PORT\"|" "$SRC/tld_cloud.h" >"$W/copy/tld_cloud.h"
                grep -q "base_url = \"http://127.0.0.1:$CLOUD_PORT\"" "$W/copy/tld_cloud.h" && ! grep -q '"https://[a-z]' "$W/copy/tld_cloud.h" ||
                        { echo "FAIL  the address of the provider was not replaced"; exit 1; }
        fi
        export TLD_AI_HOST=http://127.0.0.1:$PORT TLD_AI_DB=off TLD_AI_REVIEWS=$W/reviews
        unset TLD_AI_LLM TLD_AI_DECIDER TLD_AI_EMBEDDER TLD_AI_NUM_CTX TLD_AI_TIMEOUT TLD_AI_FRESH
        echo "NOTE  the ai_ examples of $header run against a MOCK server (tests/ai/mock_ollama.py,"
        echo "      canned answers at $TLD_AI_HOST), not a real Ollama or model"
fi

case $WHICH in
tld) printf '#define TLD_IMPLEMENTATION\n#include "tld.h"\n' ;;
cloud) printf '#define TLD_IMPLEMENTATION\n#define TLD_CLOUD_IMPLEMENTATION\n#include "copy/tld_cloud.h"\n' ;;
doc) printf '#define TLD_IMPLEMENTATION\n#define TLD_DOC_IMPLEMENTATION\n#include "tld_doc.h"\n' ;;
esac >"$W/impl.c"
# shellcheck disable=SC2086
$CC $CFLAGS -std=c11 -I"$SRC" -c "$W/impl.c" -o "$W/impl.o" || exit 1

n=0
fail=0
for f in "$W/$stem"-*.c; do
        [ -f "$f" ] || continue
        n=$((n + 1))
        what=$(head -1 "$f" | sed 's|^/\* Example from the doc comment of \(.*\) (tlddoc.*|\1|')
        # shellcheck disable=SC2086
        if ! $CC $F "$f" "$W/impl.o" -o "${f%.c}" ${CURL:+"$CURL"} -lm -lpthread 2>"${f%.c}.err"; then
                echo "FAIL  $what: does not compile ($f)"
                sed 's/^/      /' "${f%.c}.err" | head -20
                fail=$((fail + 1))
        elif ! (cd "$W" && exec "${f%.c}") >"${f%.c}.out" 2>&1; then
                echo "FAIL  $what: the program failed or crashed ($f)"
                sed 's/^/      /' "${f%.c}.out" | head -20
                fail=$((fail + 1))
        fi
done
[ "$n" -gt 0 ] || { echo "FAIL  no examples found in $header"; exit 1; }
if [ "$WHICH" = cloud ] && ! grep -q '"status": 200' "$W/cloud.log"; then
        echo "FAIL  no example reached the mock provider"
        fail=$((fail + 1))
fi
if [ "$WHICH" != doc ]; then
        calls=$(grep -c '^mock: ' "$W/mock.log")
        suffix=" against the MOCK server ($calls model calls answered with canned replies)"
        # the examples ignore a failed call, so a mock nobody reached must fail the test
        [ "$calls" -gt 0 ] || { echo "FAIL  no example reached the mock server"; fail=$((fail + 1)); }
else
        suffix=""
fi
[ "$fail" = 0 ] || { echo "doc-examples: $fail of $n $header examples failed$suffix"; exit 1; }
echo "doc-examples: all $n $header examples compile and run$suffix"
