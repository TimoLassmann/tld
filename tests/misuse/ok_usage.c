/* The correct forms of everything the err_ and warn_ files get wrong: must compile
 * without a warning, so the failures above are not caused by the setup. */
#include "tld.h"
/* list bounds: on lists only, 0 <= min <= max, 0 or left out for no bound; max_len: on
 * strings only, 0 <= max_len */
#define NOTES(X) X(str, title, "One-line summary", 0, 0, 80) X(strs, facts, "One fact per entry", 1, 3, 200) \
                 X(nums, scores, "Scores", 2) X(ints, years, "Years", 0, 5) X(bools, flags, "Flags", 2, 2)
AI_STRUCT(notes, NOTES)
/* opt(kind) of a plain kind, a list and a list of records, with the bounds of the kind */
#define ARGS(X) X(opt(str), name, "A name", 0, 0, 80) X(opt(int), first, "First line") \
                X(opt(strs), tags, "Tags", 1, 3, 20) X(opt(list(notes)), all, "Notes", 0, 2)
AI_STRUCT(args, ARGS)
void f(const char *text, int n, tld_hash *h);
void f(const char *text, int n, tld_hash *h)
{
        double *d = NULL;
        const char *v = NULL;
        tld_log("%s", text);
        tld_log("%d items", n);
        tld_error("%s", text);
        tld_kv(text, "%d", n);
        (void)ai_text("%s", text);
        (void)ai_fmt("%s/%d", text, n);
        ai_chat *c = NULL;
        (void)ai_chat_user(c, "%s", text);
        (void)ai_chat_result(c, 0, "%s", text);
        (void)ai_chat_assistant(c, NULL, "%s", text);
        tld_hash_get(h, "k", &v);
        if (tld_galloc(&d, 10) != TLD_OK) return;
        tld_gfree(d);
        tld_gfree(d);                   /* harmless: the first tld_gfree cleared d */
}
