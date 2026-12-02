/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t017: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <string.h>

static int check(char *path, const char *expect)
{
        char *out = NULL;
        if(tld_get_dirname(path, &out) != OK){
                return 1;
        }
        int bad = strcmp(out, expect) != 0;
        MFREE(out);
        return bad;
ERROR:
        return 1;
}

int main(void)
{
        if(check("/file", "/")){
                return 1;
        }
        if(check("/a/b/file.txt", "/a/b")){
                return 2;
        }
        if(check("a/file.txt", "a")){
                return 3;
        }
        return 0;
}
