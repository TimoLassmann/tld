/* AI_STRUCT: opt of an opt: a hard compile error. */
#include "tld.h"
#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define ARGS(X) X(opt(opt(int)), n, "N")
AI_STRUCT(args, ARGS)
