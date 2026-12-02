/* TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
 * Witness for case t019: exits 0 when the behaviour is correct, non-zero when it is not. */
#include "tld.h"
#include <stdio.h>
#include <unistd.h>

/* free(NULL) is valid C; MFREE(NULL) must be silent. Both output streams go to a
   temporary file while MFREE runs; the file must stay empty. */
int main(void)
{
        char *p = NULL;
        FILE *f = tmpfile();
        if(f == NULL){
                return 3;
        }
        fflush(stdout);
        fflush(stderr);
        int o1 = dup(1);
        int o2 = dup(2);
        dup2(fileno(f), 1);
        dup2(fileno(f), 2);
        MFREE(p);
        fflush(stdout);
        fflush(stderr);
        dup2(o1, 1);
        dup2(o2, 2);
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fclose(f);
        return n == 0 ? 0 : 1;
}
