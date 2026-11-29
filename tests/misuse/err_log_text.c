/* Text as the format of a message: a hard compile error. */
#include "tld.h"
void f(const char *text);
void f(const char *text) { tld_log(text); }
