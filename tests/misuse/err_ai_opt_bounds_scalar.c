/* AI_STRUCT: list bounds on an optional member that is not a list: a hard compile error. */
#include "tld.h"
#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define ARGS(X) X(opt(int), n, "N", 1, 5)
AI_STRUCT(args, ARGS)
