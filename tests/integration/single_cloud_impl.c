/* single-header-cloud test, TU 1 of 2: the implementations of tld.h and tld_cloud.h, from the
 * single headers. Links with single_cloud_use.c, so a non-static helper in a header half or a
 * missing implementation fails here. Sends nothing. */
#define TLD_IMPLEMENTATION
#define TLD_CLOUD_IMPLEMENTATION
#include "tld_cloud.h"
#include "tld_cloud.h" /* a second include must be harmless */
#include "test.h"

int single_cloud_use(void);

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "",
                  "Built from the single headers ./tld_cloud.h and ./tld.h in two translation\n"
                  "units (implementations here, declarations only in single_cloud_use.c).");
        tld_section("tld_cloud.h single header");
        unsetenv("ANTHROPIC_API_KEY");
        unsetenv("TLD_AI_KEY_CMD");
        unsetenv("ANTHROPIC_WORKSPACE_ID");
        setenv("TLD_AI_DB", "off", 1);
        TEST_RUN(single_cloud_use());
        tld_success("single-header-cloud: ok");
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
