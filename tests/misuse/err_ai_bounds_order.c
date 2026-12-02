/* An AI_STRUCT list whose min is above its max: a hard compile error. */
#include "tld.h"
#define NOTES(X) X(strs, facts, "One fact per entry", 5, 3)
AI_STRUCT(notes, NOTES)
