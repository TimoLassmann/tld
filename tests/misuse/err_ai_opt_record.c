/* AI_STRUCT: an optional record that is not a list: a hard compile error. */
#include "tld.h"
#define TAG(X) X(str, name, "N")
AI_STRUCT(tag, TAG)
#define ARGS(X) X(opt(tag), t, "T")
AI_STRUCT(args, ARGS)
