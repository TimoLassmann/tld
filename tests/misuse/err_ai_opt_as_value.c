/* An optional member used as if it were the value, without .v: a hard compile error. */
#include "tld.h"
#define ARGS(X) X(opt(int), first, "First line")
AI_STRUCT(args, ARGS)
long f(const struct args *a);
long f(const struct args *a) { return a->first + 1; }
