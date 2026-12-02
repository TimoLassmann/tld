/* List bounds on an AI_STRUCT member that is not a list: a hard compile error. */
#include "tld.h"
#define FIX(X) X(str, title, "One-line summary", 1, 3)
AI_STRUCT(fix, FIX)
