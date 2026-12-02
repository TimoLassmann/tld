/* project: sources from compile_commands.json, then the files they #include "...", within
 * the project; missing files and non-C entries are skipped. */
#include "tc.h"
#include "check.h"

static int has(const tc_files *f, const char *rel)
{
        for(int i = 0; i < f->n; i++){
                if(strcmp(tc_rel(f, f->path[i]), rel) == 0){
                        return 1;
                }
        }
        return 0;
}

int main(int argc, char **argv)
{
        char cc[4096];
        tc_files f;
        if(argc < 2){
                fprintf(stderr, "usage: test_project FIXTURES\n");
                return 2;
        }
        snprintf(cc, sizeof cc, "%s/proj/compile_commands.json", argv[1]);
        CHECK(tc_project_load(cc, &f) == TLD_OK);
        for(int i = 0; i < f.n; i++){
                fprintf(stderr, "file %s\n", tc_rel(&f, f.path[i]));
        }
        CHECK(f.n == 4);
        CHECK(has(&f, "src/main.c"));
        CHECK(has(&f, "src/other.c"));
        CHECK(has(&f, "include/api.h"));        /* through -Iinclude */
        CHECK(has(&f, "src/part.c"));           /* a unity build includes a .c file */
        CHECK(!has(&f, "src/notc.cpp"));
        /* the sources come first, in database order */
        CHECK(strcmp(tc_rel(&f, f.path[0]), "src/main.c") == 0);
        tc_files_free(&f);

        snprintf(cc, sizeof cc, "%s/proj/no-such.json", argv[1]);
        CHECK(tc_project_load(cc, &f) == TLD_FAIL);
        return CHECK_DONE();
}
