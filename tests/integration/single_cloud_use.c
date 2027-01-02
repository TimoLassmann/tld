/* single-header-cloud test, TU 2 of 2: declarations only. Calls every function of
 * tld_cloud.h, as a program would. Without a key nothing is sent. */
#include "tld_cloud.h"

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
        return TLD_OK;
}
