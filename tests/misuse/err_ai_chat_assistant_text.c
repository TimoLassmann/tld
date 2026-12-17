/* text as the format of ai_chat_assistant: must not compile (AI__LITERAL) */
#include "tld.h"
void f(ai_chat *c, const char *text);
void f(ai_chat *c, const char *text) { (void)ai_chat_assistant(c, NULL, text); }
