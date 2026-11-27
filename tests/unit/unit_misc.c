#include "tld.h"
#include "test.h"
#include <stdio.h>

/* unit-misc PATH ...: the path helpers on the user's paths. */
static int demo(int n, char **args)
{
        for(int i = 0; i < n; i++){
                tld_strbuf *full = NULL;
                tld_strbuf *name = NULL;
                tld_strbuf *dir = NULL;
                tld_section("%s", args[i]);
                fprintf(stdout, "%s\n", args[i]);
                int exists = tld_path_exists(args[i]);
                fprintf(stdout, "  exists:      %s\n", exists ? "yes" : "no");
                if(tld_path_filename(args[i], &name) == TLD_OK){
                        fprintf(stdout, "  filename:    %s\n", TLD_STR(name));
                        tld_strbuf_free(name);
                }
                if(tld_path_dirname(args[i], &dir) == TLD_OK){
                        fprintf(stdout, "  dirname:     %s\n", TLD_STR(dir));
                        tld_strbuf_free(dir);
                }
                if(exists && tld_path_full(&full, args[i]) == TLD_OK){
                        fprintf(stdout, "  full path:   %s\n", TLD_STR(full));
                }
                if(full){
                        tld_strbuf_free(full);
                }
        }
        tld_success("done");
        return TLD_OK;
}

int main(int argc, char *argv[])
{
        char **orig = NULL;
        int orig_n = argc;
        /* keep the full command line (with options) for tld_cmdline_capture */
        orig = malloc(sizeof(char *) * (size_t)(argc + 1));
        if(!orig){
                return EXIT_FAILURE;
        }
        for(int i = 0; i <= argc; i++){
                orig[i] = argv[i];
        }
        test_init(&argc, argv, "[PATH ...]",
                  "With no arguments: captures the command line with tld_cmdline_capture.\n"
                  "With PATH: for each path prints whether it exists, its filename, dirname\n"
                  "and (if it exists) full path (tld_path_exists, tld_path_filename,\n"
                  "tld_path_dirname, tld_path_full).\n"
                  "Example: unit-misc /etc/hosts .");

        tld_strbuf* cmd = NULL;

        tld_section("tld_cmdline_capture");
        TEST_RUN(tld_cmdline_capture(&cmd, orig_n, orig));

        tld_kv("command", "%s", TLD_STR(cmd));

        tld_strbuf_free(cmd);
        cmd = NULL;
        tld_success("captured");

        if(argc > 1){
                TEST_RUN(demo(argc - 1, argv + 1));
        }
        free(orig);
        return EXIT_SUCCESS;
ERROR:
        if(cmd){
                tld_strbuf_free(cmd);
        }
        free(orig);
        return EXIT_FAILURE;
}
