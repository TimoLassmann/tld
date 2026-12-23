/* examples/agent.c - a chatbot with native tool calling: the LLM itself calls the tools
 * below through Ollama's /api/chat, C runs them, and each result goes back to the model.
 * The model asks the user or answers in plain text; there is no decision model.
 *   cmake --build build --target agent              # build/examples/agent
 *   cc -std=c11 -I. examples/agent.c -o agent -lpthread -lm   # or by hand
 *   ./agent                                       # chat: one message per line;
 *                                                 # /bye, /exit or ^D ends
 *   ./agent "What is the weather in Perth?"       # one message, then exit
 *   ./agent -n 4 -vv "Email Ada the weather in London"
 * -n STEPS: the most model calls for one message (default 8). The tools are dummies:
 * they return canned data and send nothing. Replies go to stdout; each tool call and
 * its result go to stderr. Exit codes: 0 done, 1 error, 2 usage. */
#define _POSIX_C_SOURCE 200809L /* setenv, getline */
#define TLD_IMPLEMENTATION
#include "tld.h"
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- each tool's arguments, filled by the LLM ---------------------------------------- */

#define WEATHER_ARGS(X) X(str, city, "The city name")
AI_STRUCT(weather, WEATHER_ARGS)

/* days is optional: the model leaves it out when the user names no number, and the
 * program then uses its default (a.days.set is 0) */
#define FORECAST_ARGS(X)                                   \
    X(str,      city, "The city name")                     \
    X(opt(int), days, "How many days, 1 to 5; leave out when the user names no number")
AI_STRUCT(forecast, FORECAST_ARGS)

#define CALC_ARGS(X)                                       \
    X(num, a,  "The first number")                         \
    X(str, op, "One of + - * /")                           \
    X(num, b,  "The second number")
AI_STRUCT(calc, CALC_ARGS)

#define CONTACT_ARGS(X) X(str, name, "The person's name")
AI_STRUCT(contact, CONTACT_ARGS)

#define EMAIL_ARGS(X)                                      \
    X(str, to,      "The recipient's email address")       \
    X(str, subject, "A short subject line")                \
    X(str, body,    "The message text")
AI_STRUCT(email, EMAIL_ARGS)

/* ---- the tools: dummies standing in for real ones ------------------------------------ */

static void tool_weather(const char *city, char *out, size_t n) {
    static const struct { const char *city, *report; } W[] = {
        {"Perth", "24 C, sunny, light easterly wind"},
        {"London", "9 C, drizzle"},
        {"Tokyo", "15 C, clear"},
    };
    for (size_t i = 0; i < sizeof W / sizeof W[0]; i++)
        if (city && !strcmp(city, W[i].city)) {
            snprintf(out, n, "%s", W[i].report);
            return;
        }
    snprintf(out, n, "error: no weather data for \"%s\" (known: Perth, London, Tokyo)",
             city ? city : "");
}

static void tool_forecast(const char *city, long days, char *out, size_t n) {
    static const struct { const char *city, *day[5]; } F[] = {
        {"Perth", {"25 C, sunny", "27 C, sunny", "31 C, hot", "29 C, windy", "24 C, cloudy"}},
        {"London", {"8 C, rain", "9 C, drizzle", "7 C, fog", "10 C, cloudy", "11 C, sunny spells"}},
        {"Tokyo", {"14 C, clear", "13 C, cloudy", "12 C, rain", "15 C, clear", "16 C, clear"}},
    };
    if (days < 1 || days > 5) {
        snprintf(out, n, "error: days must be 1 to 5, not %ld", days);
        return;
    }
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++)
        if (city && !strcmp(city, F[i].city)) {
            size_t k = 0;
            for (long d = 0; d < days && k < n; d++)
                k += (size_t)snprintf(out + k, n - k, "%sday %ld: %s", d ? "; " : "", d + 1, F[i].day[d]);
            return;
        }
    snprintf(out, n, "error: no forecast for \"%s\" (known: Perth, London, Tokyo)", city ? city : "");
}

static void tool_calc(double a, const char *op, double b, char *out, size_t n) {
    char o = op && op[0] && !op[1] ? op[0] : '?';
    switch (o) {
    case '+': snprintf(out, n, "%g", a + b); break;
    case '-': snprintf(out, n, "%g", a - b); break;
    case '*': snprintf(out, n, "%g", a * b); break;
    case '/':
        if (b == 0) snprintf(out, n, "error: division by zero");
        else snprintf(out, n, "%g", a / b);
        break;
    default: snprintf(out, n, "error: unknown operator \"%s\"", op ? op : ""); break;
    }
}

static void tool_contact(const char *name, char *out, size_t n) {
    static const struct { const char *name, *email; } C[] = {
        {"Ada", "ada@example.org"},
        {"Grace", "grace@example.org"},
    };
    for (size_t i = 0; i < sizeof C / sizeof C[0]; i++)
        if (name && strstr(name, C[i].name)) {
            snprintf(out, n, "%s", C[i].email);
            return;
        }
    snprintf(out, n, "error: no contact named \"%s\"", name ? name : "");
}

static void tool_email(const char *to, const char *subject, const char *body, char *out,
                       size_t n) {
    (void)body; /* a real tool would send it */
    if (!to || !strchr(to, '@'))
        snprintf(out, n, "error: \"%s\" is not an email address", to ? to : "");
    else
        snprintf(out, n, "sent to %s (subject \"%s\")", to, subject ? subject : "");
}

/* ---- the loop ------------------------------------------------------------------------ */

/* Runs call i of the last reply and gives the model its result; a call whose arguments
 * cannot be read gets the error as its result. The arguments are library memory: they
 * are used before the caller's next ai_reset(). TLD_OK, or TLD_FAIL when the result
 * cannot be added. */
static int run_call(ai_chat *c, int i) {
    char result[1024];
    ai_call call = ai_chat_call(c, i);
    if (!call.name) return ai_chat_result(c, i, "error: %s", ai_error());
    tld_kv("call", "%s %s", call.name, call.args);
    if (!strcmp(call.name, "weather")) {
        struct weather a;
        if (ai_chat_args(c, i, &a, weather)) return ai_chat_result(c, i, "error: %s", ai_error());
        tool_weather(a.city, result, sizeof result);
    } else if (!strcmp(call.name, "forecast")) {
        struct forecast a;
        if (ai_chat_args(c, i, &a, forecast)) return ai_chat_result(c, i, "error: %s", ai_error());
        tool_forecast(a.city, a.days.set ? a.days.v : 3, result, sizeof result);
    } else if (!strcmp(call.name, "calc")) {
        struct calc a;
        if (ai_chat_args(c, i, &a, calc)) return ai_chat_result(c, i, "error: %s", ai_error());
        tool_calc(a.a, a.op, a.b, result, sizeof result);
    } else if (!strcmp(call.name, "contact")) {
        struct contact a;
        if (ai_chat_args(c, i, &a, contact)) return ai_chat_result(c, i, "error: %s", ai_error());
        tool_contact(a.name, result, sizeof result);
    } else if (!strcmp(call.name, "email")) {
        struct email a;
        if (ai_chat_args(c, i, &a, email)) return ai_chat_result(c, i, "error: %s", ai_error());
        tool_email(a.to, a.subject, a.body, result, sizeof result);
    } else { /* ai_chat_run only accepts calls of tools the conversation has */
        snprintf(result, sizeof result, "error: unknown tool \"%s\"", call.name);
    }
    tld_kv("result", "%s", result);
    return ai_chat_result(c, i, "%s", result);
}

/* Runs the model on the conversation (it ends in a user message) until a reply calls no
 * tool, or max_steps model calls. Every call gets a result, so the conversation can go
 * on. 0 done, 1 error. */
static int answer(ai_chat *c, int max_steps) {
    int rc = 1;
    for (int s = 1; s <= max_steps; s++) {
        const char *reply = ai_chat_run(c);
        if (!reply) {
            fprintf(stderr, "agent: %s\n", ai_error());
            goto done;
        }
        int n = ai_chat_calls(c);
        tld_section("step %d: %d tool call%s", s, n, n == 1 ? "" : "s");
        if (n == 0) {
            printf("%s\n", reply);
            fflush(stdout);
            rc = 0;
            goto done;
        }
        for (int i = 0; i < n; i++)
            if (run_call(c, i)) {
                fprintf(stderr, "agent: %s\n", ai_error());
                goto done;
            }
        ai_reset(); /* the calls, arguments and reply are copied into c */
    }
    fprintf(stderr, "agent: no reply after %d steps\n", max_steps);
done:
    ai_reset();
    return rc;
}

static void usage(FILE *f, const char *prog) {
    fprintf(f, "Usage: %s [-h] [-v] [-n STEPS] [MESSAGE...]\n\n"
               "A chatbot with dummy tools (weather, forecast, calc, contact, email). The LLM\n"
               "calls the tools itself (native tool calling); the results go back to it, and it\n"
               "answers or asks you in plain text.\n"
               "With MESSAGE it answers that one message; without, it reads one message\n"
               "per line from stdin until /bye, /exit or end of input.\n\n"
               "Options:\n"
               "  -h, --help       show this help and exit\n"
               "  -n, --steps N    the most model calls for one message (default 8)\n"
               "  -v, --verbose    -vv also shows each request (TLD_VERBOSE=2)\n\n"
               "TLD_VERBOSE=0 leaves only the replies and errors.\n",
            prog);
}

/* The tools: what the model is told about each, and what is real behind it. */
enum { T_WEATHER, T_FORECAST, T_CALC, T_CONTACT, T_EMAIL, T_COUNT };
static const struct { const char *name, *desc, *behind; } TOOL[T_COUNT] = {
    [T_WEATHER] = {"weather", "Look up the current weather in a city",
                   "mock  canned weather for Perth, London and Tokyo"},
    [T_FORECAST] = {"forecast", "Look up the weather forecast for a city for the coming days",
                    "mock  canned forecasts, 3 days unless the model says how many"},
    [T_CALC]    = {"calc", "Do arithmetic on two numbers",
                   "real  + - * / on two numbers"},
    [T_CONTACT] = {"contact", "Look up a person's email address by name",
                   "mock  email addresses of Ada and Grace"},
    [T_EMAIL]   = {"email", "Send an email to an address the conversation already holds",
                   "mock  sends nothing, reports \"sent\""},
};

/* Adds the tools to c. TLD_OK or TLD_FAIL. */
static int add_tools(ai_chat *c) {
    if (ai_chat_tool(c, TOOL[T_WEATHER].name, TOOL[T_WEATHER].desc, weather) ||
        ai_chat_tool(c, TOOL[T_FORECAST].name, TOOL[T_FORECAST].desc, forecast) ||
        ai_chat_tool(c, TOOL[T_CALC].name, TOOL[T_CALC].desc, calc) ||
        ai_chat_tool(c, TOOL[T_CONTACT].name, TOOL[T_CONTACT].desc, contact) ||
        ai_chat_tool(c, TOOL[T_EMAIL].name, TOOL[T_EMAIL].desc, email))
        return TLD_FAIL;
    return TLD_OK;
}

/* What the user is talking to (stderr; TLD_VERBOSE=0 hides it). */
static void banner(int chat, int max_steps) {
    const char *llm = getenv("TLD_AI_LLM");
    tld_section("agent: a chatbot whose LLM calls tools");
    tld_kv("model", "%s", llm && *llm ? llm : "default (set TLD_AI_LLM to change)");
    for (int i = 0; i < T_COUNT; i++)
        tld_kv("tool", "%-8s %s", TOOL[i].name, TOOL[i].behind);
    tld_kv("steps", "at most %d model calls per message (-n)", max_steps);
    if (chat) tld_kv("input", "one message per line; /bye, /exit or Ctrl-D ends");
}

int main(int argc, char **argv) {
    static struct option opts[] = {{"help", no_argument, 0, 'h'},
                                   {"steps", required_argument, 0, 'n'},
                                   {"verbose", no_argument, 0, 'v'},
                                   {0, 0, 0, 0}};
    int c, verbose = 0, max_steps = 8;
    while ((c = getopt_long(argc, argv, "hn:v", opts, NULL)) != -1) {
        switch (c) {
        case 'h': usage(stdout, argv[0]); return 0;
        case 'n': {
            char *end = NULL;
            long v = strtol(optarg, &end, 10);
            if (end == optarg || *end || v <= 0 || v > 1000) { usage(stderr, argv[0]); return 2; }
            max_steps = (int)v;
            break;
        }
        case 'v': verbose++; break;
        default: usage(stderr, argv[0]); return 2;
        }
    }
    if (verbose) setenv("TLD_VERBOSE", verbose >= 2 ? "2" : "1", 1);

    ai_chat *chat = ai_chat_new(AI_OPTS(.system =
        "You are a helpful assistant with tools. Use a tool when it gives the answer; "
        "never guess what a tool would return. If something you need is missing, ask the "
        "user in a short question. Otherwise answer briefly."));
    if (!chat || add_tools(chat)) {
        fprintf(stderr, "agent: %s\n", ai_error());
        ai_chat_free(chat);
        return 1;
    }
    banner(optind >= argc, max_steps);
    int rc = 0;
    if (optind < argc) { /* one message from the arguments */
        tld_strbuf *m = NULL;
        if (tld_strbuf_alloc(&m, 256) != TLD_OK) rc = 1;
        for (int i = optind; i < argc && !rc; i++)
            rc = tld_strbuf_append(m, argv[i]) || (i + 1 < argc && tld_strbuf_append(m, " "));
        if (!rc) rc = ai_chat_user(chat, "%s", TLD_STR(m));
        if (!rc) rc = answer(chat, max_steps);
        else fprintf(stderr, "agent: %s\n", ai_error());
        tld_strbuf_free(m);
    } else { /* chat: one message per line, the conversation kept across lines */
        char *line = NULL;
        size_t cap = 0;
        for (;;) {
            fprintf(stderr, "> ");
            ssize_t len = getline(&line, &cap, stdin);
            if (len < 0) break;
            if (len > 0 && line[len - 1] == '\n') line[len - 1] = 0;
            if (!line[0]) continue;
            if (!strcmp(line, "/bye") || !strcmp(line, "/exit")) break;
            if (ai_chat_user(chat, "%s", line)) {
                fprintf(stderr, "agent: %s\n", ai_error());
                rc = 1;
                break;
            }
            if (answer(chat, max_steps)) rc = 1; /* report it, keep chatting */
        }
        free(line);
    }
    ai_chat_free(chat);
    return rc;
}
