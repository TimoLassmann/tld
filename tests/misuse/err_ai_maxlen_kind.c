/* max_len on an AI_STRUCT member that is not a string: a hard compile error. */
#include "tld.h"
#define FIX(X) X(num, risk, "Risk 0 to 1", 0, 0, 10)
AI_STRUCT(fix, FIX)
