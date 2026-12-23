/* AI_STRUCT: a list of optional records: a hard compile error. */
#include "tld.h"
#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define ARGS(X) X(list(opt(tag)), t, "T")
AI_STRUCT(args, ARGS)
