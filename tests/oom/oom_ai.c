/* oom-ai: allocation-failure sweep over the ai module (see oom.h), against the mock server:
 * run it through tests/ai/run.sh oom, which starts tests/ai/mock_ollama.py and points
 * TLD_AI_HOST at it. Every call uses the cache, whose write is best effort: when only
 * that fails the call succeeds and warns, which is not a finding. */
#include "oom.h"
#define TLD_IMPLEMENTATION
#include "tld.h"

/* a scenario ends with ai_reset(): also close the idle connection, which a failed request
 * closes too, so that every run starts and ends with the same number of blocks */
#define ai_reset() (ai_reset(), ai__idle_close(0))

#define TEAM(X) X(bug, "A software defect") X(billing, "Payments and refunds")
AI_CHOICE(team, "Which team should handle this ticket?", TEAM)
#define URG(X) X(l0, "none") X(l1, "someday") X(l2, "routine") X(l3, "soon") X(l4, "urgent") X(l5, "critical")
AI_SCALE(urg, "How urgent is this ticket?", URG)
#define FIX(X) X(str, title, "One-line summary") X(str, steps, "What to change") X(num, risk, "Risk 0 to 1") X(bool, needs_db_change, "Schema change")
AI_STRUCT(fix, FIX)
#define ISSUE(X) X(str, title, "One-line summary", 0, 0, 60) X(strs, tags, "Short tags", 0, 0, 20)
AI_STRUCT(issue, ISSUE)
#define NOTES(X) X(strs, facts, "One fact per entry", 2, 2) X(nums, scores, "Scores", 1) X(list(issue), issues, "One entry per problem", 0, 2)
AI_STRUCT(notes, NOTES)

#define OPTS(X) X(str, path, "Path") X(opt(str), s, "S") X(opt(int), i, "I") X(opt(strs), ss, "SS", 0, 2) \
                X(opt(list(issue)), issues, "Issues", 0, 2)
AI_STRUCT(opts, OPTS)
#define NOARGS(X) X(opt(str), tag, "Tag") X(opt(ints), ids, "IDs")
AI_STRUCT(noargs, NOARGS)

static const char *TICKET = "The app crashes on start since the update";

static int sc_text(void)
{
        const char *s = ai_text("Summarise: %s", TICKET);
        int ok = s != NULL && s[0] != 0;
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_text_opts(void)
{
        const char *stop[] = {"END", NULL};
        const char *s = ai_text_with(AI_OPTS(.system = "Be brief.", .temperature = AI_F(0), .seed = AI_I(7), .stop = stop,
                                             .think = "high", .keep_alive = "10m", .extra_options = "{\"repeat_penalty\": 1.1}"),
                                     "Summarise: %s", TICKET);
        int ok = s != NULL;
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_choose(void)
{
        struct team_answer t = ai_choose(team, TICKET);
        ai_reset();
        return t.ok ? 0 : 1;
}
static int sc_rate(void)
{
        struct urg_answer u = ai_rate(urg, TICKET);
        ai_reset();
        return u.ok ? 0 : 1;
}
static int sc_yesno(void)
{
        double p = ai_yesno("Is a refund requested?", "{\"ticket\": \"refund please\", \"n\": 2}");
        ai_reset();
        return p >= 0 ? 0 : 1;
}
static int sc_fill(void)
{
        struct fix f;
        int rc = ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &f, fix, "Propose a fix for: %s", TICKET);
        int ok = rc == TLD_OK && f.title != NULL;
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_fill_dyn(void)
{
        ai_field f[] = {{.name = "title", .kind = AI_T_str, .desc = "One-line summary"},
                        {.name = "risk", .kind = AI_T_num, .desc = "Risk 0 to 1"},
                        {.name = "steps", .kind = AI_T_int, .desc = "Number of steps"},
                        {.name = "db", .kind = AI_T_bool, .desc = "Schema change"}};
        ai_type t = {.name = "fix", .f = f, .n = 4};
        const char *j = ai_fill_dyn_with(AI_OPTS(.max_retries = AI_I(0)), &t, "Propose a fix for: %s", TICKET);
        int ok = j != NULL;
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_fill_list(void)
{
        struct notes n;
        int rc = ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &n, notes, "Read: %s", TICKET);
        int ok = rc == TLD_OK && n.facts.n == 2 && n.facts.v[1] != NULL && n.scores.n == 2 && n.issues.n == 2 &&
                 n.issues.v[1].title != NULL && n.issues.v[1].tags.n == 2;
        /* a failure leaves the struct zeroed, never half filled */
        if(rc != TLD_OK && (n.facts.n || n.facts.v || n.scores.v || n.issues.n || n.issues.v)) abort();
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_fill_list_dyn(void)
{
        ai_field isf[] = {{.name = "title", .kind = AI_T_str, .max_len = 60, .desc = "One-line summary"},
                          {.name = "tags", .kind = AI_T_str, .list = 1, .max_len = 20, .desc = "Short tags"}};
        ai_type ist = {.name = "issue", .f = isf, .n = 2};
        ai_field f[] = {{.name = "facts", .kind = AI_T_str, .list = 1, .min = 2, .max = 2, .desc = "One fact per entry"},
                        {.name = "scores", .kind = AI_T_num, .list = 1, .min = 1, .desc = "Scores"},
                        {.name = "issues", .kind = AI_T_rec, .list = 1, .of = &ist, .max = 2, .desc = "One entry per problem"}};
        ai_type t = {.name = "notes", .f = f, .n = 3};
        const char *j = ai_fill_dyn_with(AI_OPTS(.max_retries = AI_I(0)), &t, "Read: %s", TICKET);
        int ok = j != NULL;
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_fill_opt(void)
{
        struct opts o;
        int rc = ai_fill_with(AI_OPTS(.max_retries = AI_I(0)), &o, opts, "Read: %s", TICKET);
        int ok = rc == TLD_OK && o.path && o.s.set && o.s.v && o.i.set && o.ss.set && o.ss.v.n == 2 && o.issues.set &&
                 o.issues.v.n == 2 && o.issues.v.v[1].title;
        if(rc != TLD_OK && (o.path || o.s.set || o.s.v || o.i.set || o.ss.set || o.ss.v.v || o.issues.set || o.issues.v.v)) abort();
        ai_reset();
        return ok ? 0 : 1;
}
/* calls that leave optional arguments out: some, and all of them ({}) (no server) */
static int sc_chat_opt(void)
{
        ai_chat *c = ai_chat_new(NULL);
        int ok = c && ai_chat_tool(c, "read", "Read", opts) == TLD_OK && ai_chat_tool(c, "list", "List", noargs) == TLD_OK &&
                 ai_chat_assistant(c, "[{\"name\":\"read\",\"args\":{\"path\":\"a\",\"s\":null,\"i\":3}},"
                                      "{\"name\":\"list\",\"args\":{}}]", "%s", "") == TLD_OK;
        struct opts o;
        struct noargs n;
        ok = ok && ai_chat_args(c, 0, &o, opts) == TLD_OK && ai_chat_args(c, 1, &n, noargs) == TLD_OK;
        if(ok && (!o.path || o.s.set || o.i.v != 3 || n.tag.set || n.ids.set)) abort();
        ok = ok && ai_chat_msg(c, 0).calls;
        ai_chat_free(c);
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_choose_dyn(void)
{
        ai_label L[] = {{"bug", "A software defect"}, {"billing", "Payments and refunds"}};
        ai_labels c = {.name = "team", .question = "Which team?", .labels = L, .n = 2};
        ai_pick p = ai_choose_dyn(&c, TICKET);
        ai_reset();
        return p.ok ? 0 : 1;
}
static int sc_rate_dyn(void)
{
        ai_label L[] = {{"l0", "none"}, {"l1", "someday"}, {"l2", "routine"},
                        {"l3", "soon"}, {"l4", "urgent"}, {"l5", "critical"}};
        ai_labels c = {.name = "urg", .question = "How urgent?", .labels = L, .n = 6};
        ai_rating r = ai_rate_dyn(&c, TICKET);
        ai_reset();
        return r.ok ? 0 : 1;
}
static int sc_embed(void)
{
        const char *texts[3] = {"one", "two", "three"};
        ai_vecs m = ai_embed_all(texts, 3);
        int ok = m.x != NULL;
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_review(void)
{
        const char *a = ai_review("Which team?", TICKET);
        int ok = a != NULL || ai_status() == AI_OK;
        ai_reset();
        return ok ? 0 : 1;
}

static int sc_chat(void)
{
        ai_chat *c = ai_chat_new(AI_OPTS(.system = "Use the tools.", .max_retries = AI_I(0)));
        int ok = c && ai_chat_tool(c, "fix", "Propose a fix", fix) == TLD_OK &&
                 ai_chat_tool(c, "issue", "File an issue", issue) == TLD_OK &&
                 ai_chat_user(c, "Handle: %s", TICKET) == TLD_OK;
        const char *r = ok ? ai_chat_run(c) : NULL;
        ok = r && ai_chat_calls(c) == 2;
        struct fix f;
        ok = ok && ai_chat_args(c, 0, &f, fix) == TLD_OK && f.title;
        for (int i = 0; ok && i < 2; i++) {
                ai_call k = ai_chat_call(c, i);
                ok = k.name && k.args && ai_chat_result(c, i, "done: %s", k.name) == TLD_OK;
        }
        ok = ok && ai_chat_run(c) && ai_chat_calls(c) == 0;
        ai_chat_free(c);
        ai_reset();
        return ok ? 0 : 1;
}
/* a conversation built by the program, read back and restored into another (no server) */
static int sc_chat_history(void)
{
        ai_chat *a = ai_chat_new(NULL), *b = ai_chat_new(NULL);
        int ok = a && b && ai_chat_tool(a, "issue", "File an issue", issue) == TLD_OK &&
                 ai_chat_tool(b, "issue", "File an issue", issue) == TLD_OK &&
                 ai_chat_user(a, "Handle: %s", TICKET) == TLD_OK &&
                 ai_chat_assistant(a, "[{\"name\":\"issue\",\"args\":{\"title\":\"Crash\",\"tags\":[\"app\"]}}]", "%s", "") ==
                         TLD_OK &&
                 ai_chat_result(a, 0, "%s", "filed") == TLD_OK && ai_chat_assistant(a, NULL, "%s", "Filed.") == TLD_OK;
        int next = 0;
        for (int i = 0; ok && i < ai_chat_len(a); i++) {
                ai_msg m = ai_chat_msg(a, i);
                ok = m.role && (!strcmp(m.role, "user")        ? ai_chat_user(b, "%s", m.text)
                                : !strcmp(m.role, "assistant") ? (next = 0, ai_chat_assistant(b, m.calls, "%s", m.text))
                                                               : ai_chat_result(b, next++, "%s", m.text)) == TLD_OK;
        }
        ok = ok && ai_chat_len(b) == 4;
        ai_chat_free(a);
        ai_chat_free(b);
        ai_reset();
        return ok ? 0 : 1;
}

/* a function of the program answers (ai_config.send); its reply is malloc'd here, so a
 * reply that tld does not free is a leak, also when the call fails */
static int send_reply(void *arg, const char *method, const char *path, const char *body, double timeout,
                      ai_text_fn emit, void *emit_arg, int *status, char **reply)
{
        const char *s = *method == 'G' ? "{\"models\":[{\"name\":\"inkling-2-mini:latest\",\"digest\":\"sha256:f\"}]}"
                        : *(int *) arg == 200 ? "{\"message\":{\"role\":\"assistant\",\"content\":\"hi\"}}"
                                              : "{\"error\":\"boom\"}";
        (void) path, (void) body, (void) timeout, (void) emit, (void) emit_arg;
        *status = *method == 'G' ? 200 : *(int *) arg;
        *reply = malloc(strlen(s) + 1);
        if(!*reply){
                return 1;
        }
        strcpy(*reply, s);
        return 0;
}
static int sc_send(void)
{
        int st = 200;
        int bad = 500;
        int ok = ai_defaults(AI_CONFIG(.send = send_reply, .send_arg = &st)) == TLD_OK && ai_text("Summarise: %s", TICKET) &&
                 ai_defaults(AI_CONFIG(.send = send_reply, .send_arg = &bad)) == TLD_OK && !ai_text("Summarise: %s", TICKET) &&
                 strstr(ai_error(), "HTTP 500: boom");
        /* one allocation fails per run: the second try puts the server back for the others */
        if(ai_defaults(NULL) != TLD_OK){
                ok = 0;
                if(ai_defaults(NULL) != TLD_OK) abort();
        }
        ai_reset();
        return ok ? 0 : 1;
}

/* Streamed replies (ai_opts.on_text). A run may fail after pieces were delivered, but what
 * was delivered is then a beginning of the reply, and after a success it is all of it. */
struct pieces {
        char text[2048];
        int n, stop_at;         /* stop_at: the piece that cancels, 0 for none */
};
static int on_piece(void *arg, const char *piece)
{
        struct pieces *p = arg;
        size_t k = strlen(p->text);
        if(!piece || !*piece || k + strlen(piece) >= sizeof p->text || (p->stop_at && p->n >= p->stop_at)) abort();
        strcpy(p->text + k, piece);
        return ++p->n == p->stop_at;
}
#define STREAM(p) .on_text = on_piece, .on_text_arg = (p)

static int sc_stream(void)
{
        static const char *want = "Mock reply to: The app crashes on start since the update";
        struct pieces p = {{0}, 0, 0};
        const char *s = ai_text_with(AI_OPTS(STREAM(&p)), "%s", TICKET);
        int ok = s != NULL;
        if(ok ? strcmp(s, want) || strcmp(p.text, want) : strncmp(p.text, want, strlen(p.text))) abort();
        if(!ok && ai_status() != AI_ENOMEM) abort();
        ai_reset();
        return ok ? 0 : 1;
}
/* the same reply from the cache: the occurrence is reset, so each run replays the first
 * (run.sh oom; with TLD_AI_FRESH=1 it comes from the server) */
static int sc_stream_replay(void)
{
        int ok = sc_stream() == 0;
        tld_hash_free(ai__seen);
        ai__seen = NULL;
        return ok ? 0 : 1;
}
/* 0 only when the call ended as it should: an allocation that failed must not be hidden
 * behind the cancel or the server's error */
static int sc_stream_cancel(void)
{
        int ok = 1;
        for(int at = 1; ok && at <= 3; at += 2){
                struct pieces p = {{0}, 0, at};
                const char *s = ai_text_with(AI_OPTS(STREAM(&p)), "%s", TICKET);
                if(s) abort();
                ok = ai_status() == AI_ECANCEL && p.n == at;
        }
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_stream_error(void)
{
        struct pieces p = {{0}, 0, 0};
        const char *s = ai_text_with(AI_OPTS(STREAM(&p)), "[stream error] %s", TICKET);
        int ok = !s && ai_status() == AI_EHTTP && strstr(ai_error(), "mock stream failure") && p.n > 0;
        if(s) abort();
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_stream_chat(void)
{
        struct pieces p = {{0}, 0, 0};
        ai_chat *c = ai_chat_new(AI_OPTS(.system = "Use the tools.", .max_retries = AI_I(0), STREAM(&p)));
        int ok = c && ai_chat_tool(c, "fix", "Propose a fix", fix) == TLD_OK &&
                 ai_chat_tool(c, "issue", "File an issue", issue) == TLD_OK &&
                 ai_chat_user(c, "Handle: %s", TICKET) == TLD_OK;
        const char *r = ok ? ai_chat_run(c) : NULL;
        if(ok && !r && (ai_chat_len(c) != 1 || ai_chat_calls(c))) abort();
        ok = r && !*r && !p.n && ai_last()->thinking && ai_chat_calls(c) == 2;
        for (int i = 0; ok && i < 2; i++) ok = ai_chat_result(c, i, "done: %d", i) == TLD_OK;
        r = ok ? ai_chat_run(c) : NULL;
        if(ok && !r && (ai_chat_len(c) != 4 || ai_chat_calls(c) != 2)) abort();
        ok = r && p.n > 0 && !strcmp(p.text, r);
        ai_chat_free(c);
        ai_reset();
        return ok ? 0 : 1;
}
/* a reply for which every buffer of the stream has to grow: a line and a text of more than 1 kB,
 * thinking of 200 bytes, and more tool calls than a new array has room for */
static int sc_stream_long(void)
{
        struct pieces p = {{0}, 0, 0};
        const char *s = ai_text_with(AI_OPTS(STREAM(&p)), "[stream long]");
        int ok = s != NULL;
        if(ok && (strcmp(s, p.text) || strlen(s) != 1500 || !ai_last()->thinking || strlen(ai_last()->thinking) != 200)) abort();
        if(!ok && ai_status() != AI_ENOMEM) abort();
        ai_reset();
        return ok ? 0 : 1;
}
/* a function of the program that emits its reply, or leaves that to tld (*arg 0); with *arg 2 it
 * goes on after a cancel and returns the reply, which is then tld's to free */
static int no_reply;     /* send_pieces had no memory: after a cancel tld does not say so */
static int send_pieces(void *arg, const char *method, const char *path, const char *body, double timeout,
                       ai_text_fn emit, void *emit_arg, int *status, char **reply)
{
        const char *s = *method == 'G' ? "{\"models\":[{\"name\":\"inkling-2-mini:latest\",\"digest\":\"sha256:f\"}]}"
                                       : "{\"message\":{\"role\":\"assistant\",\"content\":\"hi you\"}}";
        (void) path, (void) body, (void) timeout;
        *status = 200;
        if(emit && *(int *) arg && (emit(emit_arg, "hi ") | emit(emit_arg, "you")) && *(int *) arg == 1){
                return 1;
        }
        *reply = malloc(strlen(s) + 1);
        if(!*reply){
                no_reply = 1;
                return 1;
        }
        strcpy(*reply, s);
        return 0;
}
static int sc_stream_send(void)
{
        int emits = 2;
        int ok = 1;
        no_reply = 0;
        for(; ok && emits >= 0; emits--){
                struct pieces p = {{0}, 0, 0}, q = {{0}, 0, 1};
                ok = ai_defaults(AI_CONFIG(.send = send_pieces, .send_arg = &emits)) == TLD_OK &&
                     ai_text_with(AI_OPTS(STREAM(&p)), "Summarise: %s", TICKET) && !strcmp(p.text, "hi you") &&
                     p.n == 1 + (emits > 0) && !ai_text_with(AI_OPTS(STREAM(&q)), "Summarise: %s", TICKET) &&
                     ai_status() == AI_ECANCEL && q.n == 1 && !no_reply;
        }
        if(ai_defaults(NULL) != TLD_OK){        /* as in sc_send */
                ok = 0;
                if(ai_defaults(NULL) != TLD_OK) abort();
        }
        ai_reset();
        return ok ? 0 : 1;
}

/* a backend (ai_backend) whose replies are static texts but for the copy tld frees: text with a
 * prompt_cache, a failure that says what it used, and a conversation whose message has a carry */
#define USED "\"prompt_eval_count\":10,\"eval_count\":2,\"usage\":{\"cache_read_tokens\":4,\"cost_usd\":0.5}"
static int backend_reply(void *arg, const char *method, const char *path, const char *body, double timeout,
                         ai_text_fn emit, void *emit_arg, int *status, char **reply)
{
        const char *s = *(int *) arg != 200 ? "{\"error\":\"slow down\",\"reason\":\"limit\"," USED "}"
                        : strstr(body, "\"role\":\"tool\"") || !strstr(body, "\"tools\"")
                                ? "{\"message\":{\"role\":\"assistant\",\"content\":\"{\\\"title\\\":\\\"t\\\",\\\"tags\\\":[\\\"a\\\"]}\"}," USED "}"
                                : "{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"thinking\":\"hm\",\"tool_calls\":[{\"function\":"
                                  "{\"name\":\"issue\",\"arguments\":{\"title\":\"t\",\"tags\":[]}}}],"
                                  "\"carry\":{\"by\":\"mine\",\"data\":[1]}}," USED "}";
        (void) method, (void) path, (void) timeout, (void) emit, (void) emit_arg;
        *status = *(int *) arg;
        *reply = malloc(strlen(s) + 1);
        if(!*reply){
                return 1;
        }
        strcpy(*reply, s);
        return 0;
}
static int backend_status;
static int use_backend(int st)
{
        backend_status = st;
        return ai_backend("mine", backend_reply, &backend_status) == TLD_OK;
}
static int sc_backend(void)
{
        struct issue s;
        const ai_opts *o = AI_OPTS(.model = "mine/a", .system = "S", .prompt_cache = "1h", .max_retries = AI_I(0));
        int ok = use_backend(200) && ai_text_with(o, "Summarise: %s", TICKET) && ai_last()->cost.v == 0.5 &&
                 ai_fill_with(o, &s, issue, "Summarise: %s", TICKET) == TLD_OK;
        if(!ok && ai_status() != AI_ENOMEM && !strstr(ai_error(), "gave no answer")) abort();
        ok = ok && use_backend(429) && !ai_text_with(o, "Summarise: %s", TICKET) && ai_status() == AI_ELIMIT &&
             ai_last()->cost.v == 0.5;
        ai_reset();
        return ok ? 0 : 1;
}
static int sc_backend_chat(void)
{
        int ok = use_backend(200);
        for(int other = 0; ok && other < 2; other++){   /* then the carry is left out */
                ai_chat *c = ai_chat_new(AI_OPTS(.model = "mine/a", .prompt_cache = "1h"));
                ok = c && ai_chat_tool(c, "issue", "File an issue", issue) == TLD_OK && ai_chat_user(c, "%s", TICKET) == TLD_OK &&
                     ai_chat_run(c) && ai_chat_calls(c) == 1 && ai_chat_result(c, 0, "%s", "done") == TLD_OK;
                if(ok && other){
                        ok = ai_backend("second", backend_reply, &backend_status) == TLD_OK;
                        free(c->model);         /* from here on the default model */
                        c->model = NULL;
                        ok = ok && ai_defaults(AI_CONFIG(.llm = "second/a")) == TLD_OK;
                }
                ok = ok && ai_chat_run(c) && ai_chat_len(c) == 4;
                ai_chat_free(c);
        }
        if(ai_defaults(NULL) != TLD_OK){        /* as in sc_send */
                ok = 0;
                if(ai_defaults(NULL) != TLD_OK) abort();
        }
        ai_reset();
        return ok ? 0 : 1;
}
/* what a batch does: make the request, store its reply, find it again and read it */
static int sc_ask(void)
{
        static const char reply[] = "{\"message\":{\"role\":\"assistant\",\"thinking\":\"hm\",\"content\":"
                                    "\"{\\\"title\\\":\\\"t\\\",\\\"tags\\\":[\\\"a\\\"]}\"}," USED "}";
        ai__ask a, b;
        struct issue s;
        const char *text = NULL;
        char *found = NULL;
        const ai_opts *o = AI_OPTS(.model = "mine/a", .system = "S", .prompt_cache = "1h");
        int ok = use_backend(200) && ai__ask_make(o, NULL, TICKET, &a) == TLD_OK;
        if(ok){
                ok = ai__ask_make(o, issue__type(), TICKET, &b) == TLD_OK;
                ok = ok && ai__ask_store(&b, 1, reply) == TLD_OK && ai__ask_cached(&b, 1, &found) == 1 &&
                     ai__ask_read(&b, found, 1, issue__type(), &s, NULL) == TLD_OK && s.tags.n == 1;
                ok = ok && ai__ask_read(&a, reply, 0, NULL, NULL, &text) == TLD_OK && text && ai__ask_count(reply) == TLD_OK;
                free(found);
                ai__ask_free(&a);
                ai__ask_free(&b);
        }
        ai_reset();
        return ok ? 0 : 1;
}

#define CACHE_WARNING "cannot write a cache entry: out of memory"

static const struct oom_scenario scenarios[] = {
        {"text", sc_text, "ai_text", CACHE_WARNING, 0},
        {"text_opts", sc_text_opts, "ai_text_with every option, extra_options", CACHE_WARNING, 0},
        {"choose", sc_choose, "ai_choose (AI_CHOICE)", CACHE_WARNING, 0},
        {"rate", sc_rate, "ai_rate (AI_SCALE)", CACHE_WARNING, 0},
        {"yesno", sc_yesno, "ai_yesno with a JSON state", CACHE_WARNING, 0},
        {"fill", sc_fill, "ai_fill_with (AI_STRUCT)", CACHE_WARNING, 0},
        {"fill_dyn", sc_fill_dyn, "ai_fill_dyn_with (run-time ai_type)", CACHE_WARNING, 0},
        {"fill_list", sc_fill_list, "ai_fill_with, list members (AI_STRUCT)", CACHE_WARNING, 0},
        {"fill_list_dyn", sc_fill_list_dyn, "ai_fill_dyn_with, list members", CACHE_WARNING, 0},
        {"fill_opt", sc_fill_opt, "ai_fill_with, optional members (opt)", CACHE_WARNING, 0},
        {"chat_opt", sc_chat_opt, "tool calls that leave optional arguments out", NULL, 0},
        {"choose_dyn", sc_choose_dyn, "ai_choose_dyn (run-time ai_labels)", CACHE_WARNING, 0},
        {"rate_dyn", sc_rate_dyn, "ai_rate_dyn (run-time ai_labels)", CACHE_WARNING, 0},
        {"embed", sc_embed, "ai_embed_all", CACHE_WARNING, 0},
        {"chat", sc_chat, "ai_chat_*: two tools, the calls, results, the final answer", CACHE_WARNING, 0},
        {"chat_history", sc_chat_history, "ai_chat_assistant, ai_chat_msg: build, read back, restore", NULL, 0},
        {"send", sc_send, "ai_text answered by a function of the program (ai_config.send)", CACHE_WARNING, 0},
        {"stream", sc_stream, "ai_text_with on_text", CACHE_WARNING, 0},
        {"stream_replay", sc_stream_replay, "the same, from the cache when TLD_AI_FRESH is not set", CACHE_WARNING, 0},
        {"stream_cancel", sc_stream_cancel, "on_text cancels, at the first piece and at the third", NULL, 0},
        {"stream_error", sc_stream_error, "the server breaks off a streamed reply with an error", NULL, 0},
        {"stream_chat", sc_stream_chat, "a streamed conversation: two tools, the calls, results, the answer", CACHE_WARNING, 0},
        {"stream_long", sc_stream_long, "a streamed reply for which every buffer has to grow", CACHE_WARNING, 0},
        {"stream_send", sc_stream_send, "a function of the program emits its reply, or not; then a cancel", CACHE_WARNING, 0},
        {"backend", sc_backend, "text and a struct from a backend (ai_backend), then a failure", CACHE_WARNING, 0},
        {"backend_chat", sc_backend_chat, "a conversation with a carry, which goes on with another backend", CACHE_WARNING, 0},
        {"ask", sc_ask, "the hooks for batches: ai__ask_make, _store, _cached, _read, _count", NULL, 0},
        {"review", sc_review, "ai_review", NULL, 0},
};

int main(int argc, char *argv[])
{
        if(!getenv("TLD_AI_HOST")){
                fprintf(stderr, "oom-ai: run through tests/ai/run.sh oom (needs the mock server)\n");
                return 2;
        }
        /* The cache warning is the evidence that a failed allocation was reported; it is a
           tld.h WARNING line, which the quiet test default (TLD_VERBOSE=0) would hide. */
        setenv("TLD_VERBOSE", "1", 0);
        return oom_main(argc, argv, scenarios, (int) (sizeof scenarios / sizeof scenarios[0]), "the ai module of tld.h");
}
