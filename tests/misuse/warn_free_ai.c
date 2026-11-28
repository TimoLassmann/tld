/* free() on library memory from the ai module: rejected with -Wall -Werror (const). */
#include <stdlib.h>
#include "tld.h"
void f(void);
void f(void) { free(ai_text("hello")); }
