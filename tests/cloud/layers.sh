#!/bin/sh
# tests/cloud/layers.sh SRC_DIR: only the layer of a provider knows it. The code of tld.h and
# of every layer of tld_cloud.h but "anthropic" names no field, header or model of the Messages
# API; comments may, and so may the line of ai__providers that lists the provider.
set -u
T=$(mktemp -d "${TMPDIR:-/tmp}/cloud-layers.XXXXXX")
trap 'rm -rf "$T"' EXIT
fail=0
WORDS='anthropic|claude|x-api-key|api\.openai|tool_use|tool_result|input_schema|max_tokens|cache_control|ephemeral|stop_reason|stop_sequence|stop_details|message_(start|delta|stop)|content_block|output_config|redacted_thinking|_input_tokens|/v1/messages|custom_id|msgbatch|message_batch|processing_status|in_progress|request_counts|results_url'
strip() { # without comments, each line with its number
    awk '{ line = $0; out = ""
           while (length(line)) {
               if (inside) { i = index(line, "*/"); if (!i) break; line = substr(line, i + 2); inside = 0 }
               else { i = index(line, "/*"); if (!i) { out = out line; break }
                      out = out substr(line, 1, i - 1); line = substr(line, i + 2); inside = 1 } }
           print NR ": " out }'
}
strip <"$1/tld.h" >"$T/tld"
strip <"$1/tld_cloud.h" >"$T/cloud"
from=$(grep -n 'cloud: anthropic ----' "$1/tld_cloud.h" | cut -d: -f1)
to=$(grep -n 'cloud: requests ----' "$1/tld_cloud.h" | cut -d: -f1)
[ -n "$from" ] && [ -n "$to" ] || { echo "FAIL  the banners of tld_cloud.h have changed"; exit 1; }
sed "$from,${to}d" "$T/cloud" | grep -v 'ai__providers\[\] = {&ai__anthropic};$' >"$T/rest"
for f in tld rest; do
    if grep -n -i -E "$WORDS" "$T/$f"; then echo "FAIL  names of a provider outside its layer ($f)"; fail=1; fi
done
n=$(sed -n "$from,${to}p" "$T/cloud" | grep -c -i -E "$WORDS")
[ "$n" -gt 30 ] || { echo "FAIL  the anthropic layer has only $n such lines: is the search right?"; fail=1; }
# the one command serves every provider: an example that always prints the same key would give it to all of them
if grep -n 'find-generic-password -s [^"]' $(for f in README.md tld_cloud.h examples/cloud.c examples/batch.c docs/design/cloud.md; do echo "$1/$f"; done); then
    echo "FAIL  an example of TLD_AI_KEY_CMD that does not use TLD_AI_KEY_FOR"; fail=1
fi
[ $fail = 0 ] && echo "ok    $n lines name the provider, all of them in its layer"
exit $fail
