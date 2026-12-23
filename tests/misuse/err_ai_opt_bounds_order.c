/* AI_STRUCT: an optional list whose min is above its max: a hard compile error. */
#include "tld.h"
#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define ARGS(X) X(opt(strs), l, "L", 3, 2)
AI_STRUCT(args, ARGS)
