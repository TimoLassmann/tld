/* An AI_STRUCT string with a negative max_len: a hard compile error. */
#include "tld.h"
#define FIX(X) X(str, title, "One-line summary", 0, 0, -1)
AI_STRUCT(fix, FIX)
