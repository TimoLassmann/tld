#include "tld.h"
#include "test.h"

/* unit-core MESSAGE ...: each message through the message macros. */
static int demo(int n, char **args)
{
        tld_section("message macros");
        for(int i = 0; i < n; i++){
                tld_log("%s", args[i]);
                tld_warn("%s", args[i]);
                tld_kv("message", "%s", args[i]);
                tld_success("%s", args[i]);
                tld_debug("%s", args[i]);
        }
        fprintf(stdout, "%d message%s at TLD_VERBOSE %d\n", n, n == 1 ? "" : "s", tld_verbosity());
        return TLD_OK;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[MESSAGE ...]",
                  "With no arguments: writes one tld_log.\n"
                  "With MESSAGE: shows each message through tld_log, tld_warn, tld_kv,\n"
                  "tld_success and tld_debug (stderr), so -v and -vv show what each level prints.\n"
                  "Example: unit-core -vv \"hello there\"");
        if(argc > 1){
                return demo(argc - 1, argv + 1) == TLD_OK ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        /* Tests for tld_log */
        tld_section("tld_log");
        tld_log("This is a log message");
        tld_success("tld_log returned");
        return EXIT_SUCCESS;
}
