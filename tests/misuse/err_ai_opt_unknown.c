/* AI_STRUCT: opt of a kind that does not exist: a hard compile error. */
#include "tld.h"
#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define ARGS(X) X(opt(date), d, "D")
AI_STRUCT(args, ARGS)
