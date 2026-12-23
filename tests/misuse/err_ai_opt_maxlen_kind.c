/* AI_STRUCT: max_len on an optional member that is not a string: a hard compile error. */
#include "tld.h"
#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define ARGS(X) X(opt(num), x, "X", 0, 0, 10)
AI_STRUCT(args, ARGS)
