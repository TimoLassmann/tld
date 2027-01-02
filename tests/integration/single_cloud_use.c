/* single-header-cloud test, TU 2 of 2: declarations only. Calls every function of
 * tld_cloud.h, as a program would. Without a key nothing is sent. */
#include "tld_cloud.h"
#include <unistd.h>

#define NOTE(X) X(str, text, "A note")
AI_STRUCT(note, NOTE)

int single_cloud_use(void)
{
        ai_price row = {.model = "anthropic/claude-opus-5-6", .input = 1, .output = 2};
        ai_cloud_config c = {.base_url = "http://127.0.0.1:9"};
        if (ai_cloud_use("anthropic", &c) != TLD_OK || ai_price_set(&row, 1) != TLD_OK) return TLD_FAIL;
        ai_cloud_forget_keys();
        if (ai_text_with(AI_OPTS(.model = "anthropic/claude-opus-5-6"), "Hi") || ai_status() != AI_EAUTH) {
                tld_error("a call without a key: %s", ai_error());
                return TLD_FAIL;
        }
        char path[] = "/tmp/single-cloud.XXXXXX";
        int fd = mkstemp(path), ok;
        ai_batch_counts n;
        struct note s;
        if (fd < 0) return TLD_FAIL;
        close(fd);
        ai_batch *b = ai_batch_open(path);
        const ai_opts *o = AI_OPTS(.model = "anthropic/claude-opus-5-6");
        ok = b && ai_batch_text(b, o, "Hi") == 0 && ai_batch_fill(b, o, note, "Hi") == 1 && ai_batch_submit(b) == TLD_FAIL &&
             ai_status() == AI_EAUTH && ai_batch_collect(b, &n) == TLD_OK && n.queued == 2 && ai_batch_wait(b, 0, NULL) == TLD_FAIL &&
             !ai_batch_get(b, 0) && ai_batch_get_fill(b, 1, &s, note) == TLD_FAIL && ai_batch_again(b, 0) == TLD_FAIL &&
             ai_batch_cancel(b) == TLD_OK;
        ai_batch_close(b);
        unlink(path);
        if (!ok) tld_error("a batch without a key: %s", ai_error());
        return ok ? TLD_OK : TLD_FAIL;
}
