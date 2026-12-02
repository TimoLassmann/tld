/* An AI_STRUCT list with a negative bound: a hard compile error. */
#include "tld.h"
#define NOTES(X) X(strs, facts, "One fact per entry", -1)
AI_STRUCT(notes, NOTES)
