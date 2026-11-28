/* regress-json: tests for the JSON fixes and additions. */
#include "tld.h"
#include "test.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int n_fail = 0;
static int n_check = 0;

#define CHECK(x) do {                                                   \
                n_check++;                                              \
                if(!(x)){                                               \
                        fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #x); \
                        n_fail++;                                       \
                }                                                       \
        } while(0)

static int parse_cstr(const char *s, tld_json_obj **out)
{
        return tld_json_parse(s, out);
}

/* parse from an explicit byte range (may contain NUL bytes) */
static int parse_bytes(const char *s, int len, tld_json_obj **out)
{
        return tld_json_parse_n(s, (size_t) len, out);
}

static tld_json_val* get_val(tld_json_obj *o, const char *key)
{
        for(int i = 0; i < o->n; i++){
                if(strcmp(TLD_STR(o->key[i]), key) == 0){
                        return o->v[i];
                }
        }
        return NULL;
}

static void test_roundtrip_prompts(void)
{
        const char* prompts[] = {
                "He said \"hello\" and left",
                "back\\slash, double \\\\ and trailing \\",
                "x\\\\",
                "Line1\nLine2\r\nLine3\n",
                "col1\tcol2\t\tcol3",
                "emoji \xF0\x9F\x98\x80 rocket \xF0\x9F\x9A\x80 flag \xF0\x9F\x87\xA6\xF0\x9F\x87\xBA",
                "caf\xC3\xA9 na\xC3\xAFve \xE2\x82\xAC",
                "42",
                "true",
                "false",
                "null",
                "0.2",
                "-1e5",
                "",
                "{",
                "}",
                "[1,2]",
                ",",
                ":",
                "{\"inner\": \"json\"}",
                "control \x01\x02\x1f bell \x07 backspace \b formfeed \f",
                "slash / and </script>",
                "Return JSON: {\"answer\": \"yes\", \"why\": \"because \\\"x\\\"\"}"
        };
        int n = (int)(sizeof(prompts) / sizeof(prompts[0]));

        for(int i = 0; i < n; i++){
                tld_strbuf* b = NULL;
                tld_json_obj* o = NULL;
                tld_json_obj* p = NULL;
                const char* got = NULL;
                tld_strbuf_alloc(&b, 64);

                o = TLD_JSON_OBJECT(
                        TLD_JAUTO("model", "llama3.2"),
                        TLD_JSTR("prompt", prompts[i]),
                        TLD_JARR("messages", TLD_JSON_ARRAY(
                                   TLD_JOBJ(NULL, TLD_JSON_OBJECT(TLD_JSTR("role", "user"),
                                                     TLD_JSTR("content", prompts[i]))),
                                   TLD_JSTR(NULL, prompts[i])
                                   ))
                        );
                CHECK(o != NULL);
                CHECK(tld_json_dump(o, b, 0) == TLD_OK);
                CHECK(parse_cstr(TLD_STR(b), &p) == TLD_OK);
                if(p){
                        CHECK(tld_json_get_str(p, "prompt", &got) == TLD_OK);
                        CHECK(got != NULL && strcmp(got, prompts[i]) == 0);
                        if(got && strcmp(got, prompts[i]) != 0){
                                fprintf(stderr, "  expected [%s]\n  got      [%s]\n", prompts[i], got);
                        }
                        got = NULL;
                        CHECK(tld_json_get_str(p, "messages[0].content", &got) == TLD_OK);
                        CHECK(got != NULL && strcmp(got, prompts[i]) == 0);
                        got = NULL;
                        CHECK(tld_json_get_str(p, "messages[1]", &got) == TLD_OK);
                        CHECK(got != NULL && strcmp(got, prompts[i]) == 0);
                        got = NULL;
                        CHECK(tld_json_get_str(p, "model", &got) == TLD_OK);
                        CHECK(got != NULL && strcmp(got, "llama3.2") == 0);
                        /* type is string, never retyped */
                        CHECK(get_val(p, "prompt")->type == TLD_JSON_STR);
                }
                tld_json_obj_free(o);
                tld_json_obj_free(p);
                tld_strbuf_free(b);
        }
}

static void test_escapes(void)
{
        tld_json_obj* o = NULL;
        const char* s = NULL;
        int64_t i = 0;

        CHECK(parse_cstr("{\"a\":\"caf\\u00e9 \\u00E9 \\ud83d\\ude00 \\/ \\b\\f\\n\\r\\t \\\\ \\\"q\\\"\"}", &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "a", &s) == TLD_OK);
        CHECK(s && strcmp(s, "caf\xC3\xA9 \xC3\xA9 \xF0\x9F\x98\x80 / \b\f\n\r\t \\ \"q\"") == 0);
        tld_json_obj_free(o);
        o = NULL;

        /* "x\\" followed by another key: the old lexer took \" as escaped */
        CHECK(parse_cstr("{\"a\":\"x\\\\\",\"b\":1}", &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "a", &s) == TLD_OK);
        CHECK(s && strcmp(s, "x\\") == 0);
        CHECK(tld_json_get_int(o, "b", &i) == TLD_OK && i == 1);
        tld_json_obj_free(o);
        o = NULL;

        /* lone surrogates become U+FFFD */
        CHECK(parse_cstr("{\"a\":\"\\ud83d x \\ude00\"}", &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "a", &s) == TLD_OK);
        CHECK(s && strcmp(s, "\xEF\xBF\xBD x \xEF\xBF\xBD") == 0);
        tld_json_obj_free(o);
        o = NULL;

        /* escaped key */
        CHECK(parse_cstr("{\"k\\u00e9y\":\"v\"}", &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "k\xC3\xA9y", &s) == TLD_OK);
        tld_json_obj_free(o);
        o = NULL;

        /* raw UTF-8 passes through */
        CHECK(parse_cstr("{\"a\":\"\xF0\x9F\x98\x80\"}", &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "a", &s) == TLD_OK && strcmp(s, "\xF0\x9F\x98\x80") == 0);
        tld_json_obj_free(o);
}

static void test_whitespace(void)
{
        tld_json_obj* o = NULL;
        const char* s = NULL;
        int64_t i = 0;
        int b = 0;
        CHECK(parse_cstr("\r\n{\r\n\t\"a\" :\r\n \"x y\" ,\r\n\"b\"\r\n:\r\n12\r\n,\"c\":true\r\n}\r\n", &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "a", &s) == TLD_OK && strcmp(s, "x y") == 0);
        CHECK(tld_json_get_int(o, "b", &i) == TLD_OK && i == 12);
        CHECK(tld_json_get_bool(o, "c", &b) == TLD_OK && b == 1);
        tld_json_obj_free(o);
}

static void test_quoted_typing(void)
{
        tld_json_obj* o = NULL;
        const char* keys[] = {"a", "b", "c", "d", "e", "f", "g", "h", "i"};
        const char* vals[] = {"123", "true", "truex", "{", ",", "null", "1.5", "False", "]"};
        const char* s = NULL;
        int64_t i = 0;
        double d = 0;
        int b = 0;

        CHECK(parse_cstr("{\"a\":\"123\",\"b\":\"true\",\"c\":\"truex\",\"d\":\"{\",\"e\":\",\","
                         "\"f\":\"null\",\"g\":\"1.5\",\"h\":\"False\",\"i\":\"]\"}", &o) == TLD_OK);
        CHECK(o && o->n == 9);
        for(int k = 0; k < 9 && o; k++){
                CHECK(tld_json_get_str(o, keys[k], &s) == TLD_OK && strcmp(s, vals[k]) == 0);
                CHECK(get_val(o, keys[k])->type == TLD_JSON_STR);
        }
        CHECK(tld_json_get_int(o, "a", &i) == TLD_FAIL);
        CHECK(tld_json_get_num(o, "g", &d) == TLD_FAIL);
        CHECK(tld_json_get_bool(o, "b", &b) == TLD_FAIL);
        tld_json_obj_free(o);
}

static void test_numbers(void)
{
        tld_json_obj* o = NULL;
        int64_t i = 0;
        double d = 0;
        const char* s = NULL;

        CHECK(parse_cstr("{\"big\":5123456789,\"min\":-2147483648,\"max\":2147483647,"
                         "\"over\":2147483648,\"neg\":-5123456789,\"e\":1.4e-06,\"f\":0.99,"
                         "\"z\":-0,\"huge\":99999999999999999999,\"ie\":1E3,\"frac\":2.5,"
                         "\"n\":null}", &o) == TLD_OK);
        CHECK(get_val(o, "big")->type == TLD_JSON_DBL);
        CHECK(tld_json_get_int(o, "big", &i) == TLD_OK && i == 5123456789LL);
        CHECK(tld_json_get_num(o, "big", &d) == TLD_OK && d == 5123456789.0);
        CHECK(get_val(o, "min")->type == TLD_JSON_INT);
        CHECK(tld_json_get_int(o, "min", &i) == TLD_OK && i == -2147483648LL);
        CHECK(get_val(o, "max")->type == TLD_JSON_INT);
        CHECK(tld_json_get_int(o, "max", &i) == TLD_OK && i == 2147483647LL);
        CHECK(get_val(o, "over")->type == TLD_JSON_DBL);
        CHECK(tld_json_get_int(o, "over", &i) == TLD_OK && i == 2147483648LL);
        CHECK(tld_json_get_int(o, "neg", &i) == TLD_OK && i == -5123456789LL);
        CHECK(tld_json_get_num(o, "e", &d) == TLD_OK && d == 1.4e-06);
        CHECK(tld_json_get_num(o, "f", &d) == TLD_OK && d == 0.99);
        CHECK(tld_json_get_int(o, "z", &i) == TLD_OK && i == 0);
        CHECK(tld_json_get_num(o, "huge", &d) == TLD_OK && d == 1e20);
        CHECK(tld_json_get_int(o, "huge", &i) == TLD_FAIL);
        CHECK(tld_json_get_int(o, "ie", &i) == TLD_OK && i == 1000);
        CHECK(tld_json_get_int(o, "frac", &i) == TLD_FAIL);
        CHECK(tld_json_get_num(o, "frac", &d) == TLD_OK && d == 2.5);
        CHECK(get_val(o, "n")->type == TLD_JSON_NULL);
        CHECK(tld_json_get_str(o, "n", &s) == TLD_FAIL);
        CHECK(tld_json_get_num(o, "n", &d) == TLD_FAIL);
        tld_json_obj_free(o);
}

static void test_writer_numbers(void)
{
        tld_strbuf* b = NULL;
        tld_json_obj* o = NULL;
        tld_json_obj* p = NULL;
        double d = 0;
        int64_t i = 0;
        int bo = -1;
        double third = 1.0 / 3.0;

        tld_strbuf_alloc(&b, 64);
        o = TLD_JSON_OBJECT(
                TLD_JNUM("temperature", 0.1),
                TLD_JNUM("third", third),
                TLD_JNUM("tiny", 1.4e-300),
                TLD_JNUM("big", 1.7976931348623157e308),
                TLD_JNUM("inf", INFINITY),
                TLD_JNUM("nan", NAN),
                TLD_JINT("ns", 5123456789L),
                TLD_JINT("ctx", 4096),
                TLD_JINT("neg", -7),
                TLD_JBOOL("stream", 0),
                TLD_JBOOL("think", 5),
                TLD_JNULL("nothing"),
                TLD_JAUTO("guess_dbl", "0.2"),
                TLD_JAUTO("guess_int", "12"),
                TLD_JAUTO("guess_bigint", "5123456789"),
                TLD_JAUTO("guess_bool", "true"),
                TLD_JAUTO("not_num", "2024-11"),
                TLD_JAUTO("not_bool", "truex"),
                TLD_JAUTO("empty", ""),
                TLD_JSTR("str42", "42")
                );
        CHECK(tld_json_dump(o, b, 0) == TLD_OK);
        CHECK(strstr(TLD_STR(b), "\"temperature\": 0.1,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"inf\": null,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"nan\": null,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"ns\": 5123456789,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"ctx\": 4096,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"stream\": false,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"think\": true,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"nothing\": null,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"guess_dbl\": 0.2,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"guess_int\": 12,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"guess_bigint\": 5123456789,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"guess_bool\": true,") != NULL);
        CHECK(strstr(TLD_STR(b), "\"not_num\": \"2024-11\",") != NULL);
        CHECK(strstr(TLD_STR(b), "\"not_bool\": \"truex\",") != NULL);
        CHECK(strstr(TLD_STR(b), "\"empty\": \"\",") != NULL);
        CHECK(strstr(TLD_STR(b), "\"str42\": \"42\"") != NULL);

        CHECK(parse_cstr(TLD_STR(b), &p) == TLD_OK);
        CHECK(tld_json_get_num(p, "temperature", &d) == TLD_OK && d == 0.1);
        CHECK(tld_json_get_num(p, "third", &d) == TLD_OK && d == third);
        CHECK(tld_json_get_num(p, "tiny", &d) == TLD_OK && d == 1.4e-300);
        CHECK(tld_json_get_num(p, "big", &d) == TLD_OK && d == 1.7976931348623157e308);
        CHECK(tld_json_get_int(p, "ns", &i) == TLD_OK && i == 5123456789LL);
        CHECK(tld_json_get_int(p, "neg", &i) == TLD_OK && i == -7);
        CHECK(tld_json_get_bool(p, "stream", &bo) == TLD_OK && bo == 0);
        CHECK(tld_json_get_bool(p, "think", &bo) == TLD_OK && bo == 1);
        tld_json_obj_free(o);
        tld_json_obj_free(p);
        tld_strbuf_free(b);
}

static void test_ollama_chat(void)
{
        const char* in = "{\"model\":\"x\",\"message\":{\"role\":\"assistant\",\"content\":\"Line1\\nLine2 \\\"q\\\"\"},"
                "\"done\":true,\"total_duration\":5123456789,\"eval_count\":12}";
        tld_json_obj* o = NULL;
        tld_json_obj* m = NULL;
        const char* s = NULL;
        int64_t i = 0;
        int b = 0;
        CHECK(parse_cstr(in, &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "model", &s) == TLD_OK && strcmp(s, "x") == 0);
        CHECK(tld_json_get_str(o, "message.role", &s) == TLD_OK && strcmp(s, "assistant") == 0);
        CHECK(tld_json_get_str(o, "message.content", &s) == TLD_OK && strcmp(s, "Line1\nLine2 \"q\"") == 0);
        CHECK(tld_json_get_bool(o, "done", &b) == TLD_OK && b == 1);
        CHECK(tld_json_get_int(o, "total_duration", &i) == TLD_OK && i == 5123456789LL);
        CHECK(tld_json_get_int(o, "eval_count", &i) == TLD_OK && i == 12);
        CHECK(tld_json_get_obj(o, "message", &m) == TLD_OK && m != NULL && m->n == 2);
        CHECK(tld_json_get_str(m, "content", &s) == TLD_OK);
        CHECK(tld_json_get_obj(o, "", &m) == TLD_OK && m == o);
        CHECK(tld_json_get_str(o, "message.missing", &s) == TLD_FAIL);
        CHECK(tld_json_get_str(o, "message", &s) == TLD_FAIL);
        CHECK(tld_json_get_str(o, "model.x", &s) == TLD_FAIL);
        tld_json_obj_free(o);
}

static void test_ollama_decision(void)
{
        const char* in = "{\"answers\":{\"team\":{\"type\":\"choice\",\"choice\":\"billing\","
                "\"probabilities\":{\"bug\":1.4e-06,\"billing\":0.99},\"confidence\":0.99}},"
                "\"usage\":{\"input_tokens\":197,\"output_tokens\":0}}";
        tld_json_obj* o = NULL;
        tld_json_obj* pr = NULL;
        const char* s = NULL;
        double d = 0;
        int64_t i = -1;
        CHECK(parse_cstr(in, &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "answers.team.type", &s) == TLD_OK && strcmp(s, "choice") == 0);
        CHECK(tld_json_get_str(o, "answers.team.choice", &s) == TLD_OK && strcmp(s, "billing") == 0);
        CHECK(tld_json_get_num(o, "answers.team.probabilities.bug", &d) == TLD_OK && d == 1.4e-06);
        CHECK(tld_json_get_num(o, "answers.team.probabilities.billing", &d) == TLD_OK && d == 0.99);
        CHECK(tld_json_get_num(o, "answers.team.confidence", &d) == TLD_OK && d == 0.99);
        CHECK(tld_json_get_int(o, "usage.input_tokens", &i) == TLD_OK && i == 197);
        CHECK(tld_json_get_int(o, "usage.output_tokens", &i) == TLD_OK && i == 0);
        CHECK(tld_json_get_obj(o, "answers.team.probabilities", &pr) == TLD_OK && pr->n == 2);
        CHECK(tld_json_get_num(o, "answers.team.probabilities.other", &d) == TLD_FAIL);
        tld_json_obj_free(o);
}

/* Computed once into a table: compilers may fuse the multiply-adds differently at
 * different call sites (gcc on arm64), so recomputing could give another last bit. */
static double embed_tab[4][768];
static int embed_tab_done = 0;

static double embed_value(int row, int col)
{
        if(!embed_tab_done){
                for(int r = 0; r < 4; r++){
                        for(int c = 0; c < 768; c++){
                                embed_tab[r][c] = sin(r * 1.7 + c * 0.37) * 0.0712345678901 + (c % 7) * 1e-9;
                        }
                }
                embed_tab_done = 1;
        }
        return embed_tab[row][col];
}

static void test_ollama_embed(void)
{
        tld_strbuf* b = NULL;
        tld_json_obj* o = NULL;
        tld_json_arr* a = NULL;
        char num[64];
        int ok = 1;
        int64_t i = 0;
        tld_strbuf_alloc(&b, 1 << 17);
        tld_strbuf_append(b, "{\"model\":\"nomic-embed-text\",\"embeddings\":[");
        for(int r = 0; r < 4; r++){
                tld_strbuf_append(b, r ? ",[" : "[");
                for(int c = 0; c < 768; c++){
                        snprintf(num, sizeof(num), "%s%.17g", c ? "," : "", embed_value(r, c));
                        tld_strbuf_append(b, num);
                }
                tld_strbuf_append(b, "]");
        }
        tld_strbuf_append(b, "],\"total_duration\":14143917,\"load_duration\":1019500,\"prompt_eval_count\":8}");

        CHECK(tld_json_parse(TLD_STR(b), &o) == TLD_OK);
        CHECK(tld_json_get_arr(o, "embeddings", &a) == TLD_OK && a->n == 4);
        for(int r = 0; r < 4 && o; r++){
                tld_json_arr* row = NULL;
                char path[64];
                snprintf(path, sizeof(path), "embeddings[%d]", r);
                CHECK(tld_json_get_arr(o, path, &row) == TLD_OK && row->n == 768);
                for(int c = 0; c < 768; c++){
                        double d = 0;
                        snprintf(path, sizeof(path), "embeddings[%d][%d]", r, c);
                        if(tld_json_get_num(o, path, &d) != TLD_OK || d != embed_value(r, c)){
                                ok = 0;
                        }
                }
        }
        CHECK(ok);
        CHECK(tld_json_get_num(o, "embeddings[4][0]", NULL) == TLD_FAIL);
        CHECK(tld_json_get_num(o, "embeddings[0][768]", NULL) == TLD_FAIL);
        CHECK(tld_json_get_int(o, "prompt_eval_count", &i) == TLD_OK && i == 8);

        /* dump and re-parse keeps every float exactly */
        tld_strbuf_clear(b);
        CHECK(tld_json_dump(o, b, 0) == TLD_OK);
        tld_json_obj_free(o);
        o = NULL;
        CHECK(tld_json_parse(TLD_STR(b), &o) == TLD_OK);
        ok = 1;
        for(int r = 0; r < 4 && o; r++){
                for(int c = 0; c < 768; c++){
                        double d = 0;
                        char path[64];
                        snprintf(path, sizeof(path), "embeddings[%d][%d]", r, c);
                        if(tld_json_get_num(o, path, &d) != TLD_OK || d != embed_value(r, c)){
                                ok = 0;
                        }
                }
        }
        CHECK(ok);
        tld_json_obj_free(o);
        tld_strbuf_free(b);
}

static void test_ollama_lists(void)
{
        const char* tags = "{\"models\":["
                "{\"name\":\"llama3.2:latest\",\"model\":\"llama3.2:latest\",\"modified_at\":\"2025-05-04T17:37:44.706015396-07:00\","
                "\"size\":2019393189,\"digest\":\"a80c4f17acd55265feec403c7aef86be0c25983ab279d83f3bcd3abbcb5b8b72\","
                "\"details\":{\"parent_model\":\"\",\"format\":\"gguf\",\"family\":\"llama\",\"families\":[\"llama\"],"
                "\"parameter_size\":\"3.2B\",\"quantization_level\":\"Q4_K_M\"}},"
                "{\"name\":\"nomic-embed-text:latest\",\"model\":\"nomic-embed-text:latest\",\"modified_at\":\"2025-01-02T10:00:00Z\","
                "\"size\":274302450,\"digest\":\"0a109f422b47e3a30ba2b10eca18548e944e8a23073ee3f3e947efcf3c45e59f\","
                "\"details\":{\"parent_model\":\"\",\"format\":\"gguf\",\"family\":\"nomic-bert\",\"families\":[\"nomic-bert\"],"
                "\"parameter_size\":\"137M\",\"quantization_level\":\"F16\"}},"
                "{\"name\":\"gemma3:27b\",\"model\":\"gemma3:27b\",\"modified_at\":\"2025-03-12T08:00:00Z\","
                "\"size\":17396936887,\"digest\":\"abc\","
                "\"details\":{\"parent_model\":\"\",\"format\":\"gguf\",\"family\":\"gemma3\",\"families\":null,"
                "\"parameter_size\":\"27.4B\",\"quantization_level\":\"Q4_K_M\"}}"
                "]}";
        const char* ps = "{\"models\":[{\"name\":\"mistral:latest\",\"model\":\"mistral:latest\",\"size\":5137025024,"
                "\"digest\":\"2ae6f6dd7a3dd734790bbbf58b8909a606e0e7e97e94b7604e0aa7ae4490e6d8\","
                "\"details\":{\"parent_model\":\"\",\"format\":\"gguf\",\"family\":\"llama\",\"families\":[\"llama\"],"
                "\"parameter_size\":\"7.2B\",\"quantization_level\":\"Q4_0\"},"
                "\"expires_at\":\"2024-06-04T14:38:31.83753-07:00\",\"size_vram\":5137025024,\"context_length\":4096}]}";
        tld_json_obj* o = NULL;
        tld_json_arr* a = NULL;
        const char* s = NULL;
        int64_t i = 0;

        CHECK(parse_cstr(tags, &o) == TLD_OK);
        CHECK(tld_json_get_arr(o, "models", &a) == TLD_OK && a->n == 3);
        CHECK(tld_json_get_str(o, "models[0].name", &s) == TLD_OK && strcmp(s, "llama3.2:latest") == 0);
        CHECK(tld_json_get_str(o, "models[2].name", &s) == TLD_OK && strcmp(s, "gemma3:27b") == 0);
        CHECK(tld_json_get_str(o, "models[1].details.family", &s) == TLD_OK && strcmp(s, "nomic-bert") == 0);
        CHECK(tld_json_get_str(o, "models[0].details.families[0]", &s) == TLD_OK && strcmp(s, "llama") == 0);
        CHECK(tld_json_get_str(o, "models[0].details.parent_model", &s) == TLD_OK && strcmp(s, "") == 0);
        CHECK(tld_json_get_arr(o, "models[2].details.families", &a) == TLD_FAIL);
        CHECK(tld_json_get_int(o, "models[0].size", &i) == TLD_OK && i == 2019393189LL);
        CHECK(tld_json_get_int(o, "models[2].size", &i) == TLD_OK && i == 17396936887LL);
        CHECK(tld_json_get_str(o, "models[3].name", &s) == TLD_FAIL);
        tld_json_obj_free(o);
        o = NULL;

        CHECK(parse_cstr(ps, &o) == TLD_OK);
        CHECK(tld_json_get_str(o, "models[0].name", &s) == TLD_OK && strcmp(s, "mistral:latest") == 0);
        CHECK(tld_json_get_int(o, "models[0].size_vram", &i) == TLD_OK && i == 5137025024LL);
        CHECK(tld_json_get_int(o, "models[0].context_length", &i) == TLD_OK && i == 4096);
        CHECK(tld_json_get_str(o, "models[0].expires_at", &s) == TLD_OK && strcmp(s, "2024-06-04T14:38:31.83753-07:00") == 0);
        tld_json_obj_free(o);
        o = NULL;

        CHECK(parse_cstr("{\"models\":[]}", &o) == TLD_OK);
        CHECK(tld_json_get_arr(o, "models", &a) == TLD_OK && a->n == 0);
        CHECK(tld_json_get_str(o, "models[0].name", &s) == TLD_FAIL);
        tld_json_obj_free(o);
}

static void test_top_level_array(void)
{
        tld_json_obj* o = NULL;
        tld_json_arr* a = NULL;
        const char* s = NULL;
        int64_t i = 0;
        CHECK(parse_cstr(" [ {\"name\":\"a\"}, {\"name\":\"b\"}, 3 ] ", &o) == TLD_OK);
        CHECK(tld_json_get_arr(o, "Top Level Arr", &a) == TLD_OK && a->n == 3);
        CHECK(tld_json_get_str(o, "Top Level Arr[0].name", &s) == TLD_OK && strcmp(s, "a") == 0);
        CHECK(tld_json_get_str(o, "[1].name", &s) == TLD_OK && strcmp(s, "b") == 0);
        CHECK(tld_json_get_int(o, "[2]", &i) == TLD_OK && i == 3);
        CHECK(tld_json_get_int(o, "[3]", &i) == TLD_FAIL);
        tld_json_obj_free(o);
        o = NULL;
        CHECK(parse_cstr("[]", &o) == TLD_OK);
        CHECK(tld_json_get_arr(o, "Top Level Arr", &a) == TLD_OK && a->n == 0);
        tld_json_obj_free(o);
        o = NULL;
        CHECK(parse_cstr("{\"a\":1}", &o) == TLD_OK);
        CHECK(tld_json_get_int(o, "[0]", &i) == TLD_FAIL);
        tld_json_obj_free(o);
}

static void test_bad_paths(void)
{
        tld_json_obj* o = NULL;
        const char* s = NULL;
        int64_t i = 0;
        const char* bad[] = {"", ".a", "a.", "a..b", "a[", "a[x]", "a[]", "a[0", "a[-1]", "a[0]b",
                             "a[0]]", "b[0]", "a[99]", "a[0].c", "a[1].c[0]", "a[1][0]", "a[9999999999]", "zz"};
        CHECK(parse_cstr("{\"a\":[1,{\"c\":\"x\"}],\"b\":{\"c\":2}}", &o) == TLD_OK);
        for(int k = 0; k < (int)(sizeof(bad) / sizeof(bad[0])); k++){
                int r1 = tld_json_get_str(o, bad[k], &s);
                int r2 = tld_json_get_int(o, bad[k], &i);
                CHECK(r1 == TLD_FAIL);
                CHECK(r2 == TLD_FAIL);
                if(r1 != TLD_FAIL || r2 != TLD_FAIL){
                        fprintf(stderr, "  path [%s]\n", bad[k]);
                }
        }
        CHECK(tld_json_get_int(o, "a[0]", &i) == TLD_OK && i == 1);
        CHECK(tld_json_get_str(o, "a[1].c", &s) == TLD_OK && strcmp(s, "x") == 0);
        CHECK(tld_json_get_int(o, "b.c", &i) == TLD_OK && i == 2);
        CHECK(tld_json_get_str(NULL, "a", &s) == TLD_FAIL);
        CHECK(tld_json_get_str(o, NULL, &s) == TLD_FAIL);
        tld_json_obj_free(o);
}

static void test_malformed(void)
{
        const char* bad[] = {
                "", "   ", "\r\n", "{", "[", "}", "]", "{\"a\":1,\"b\":", "[1,2,", "[1,2", "{\"a\"", "{\"a\":",
                "{\"a\" 1}", "{\"a\":1,}", "[1,]", "[,1]", "{,}", "{\"a\":tru}", "{\"a\":truex}", "{\"a\":nul}",
                "{\"a\":\"\\u12\"}", "{\"a\":\"\\u12g4\"}", "{\"a\":\"\\x\"}", "{\"a\":01}", "{\"a\":1.}",
                "{\"a\":.5}", "{\"a\":-}", "{\"a\":1e}", "{\"a\":1e+}", "{\"a\":+1}", "{\"a\":1}x", "{}{}",
                "{} ]", "\"str\"", "42", "true", "null", "{a:1}", "{'a':1}", "{\"a\":\"unterminated",
                "{\"a\":\"\\", "{\"a\":\"\\\"}", "{\"a\":NaN}", "{\"a\":Infinity}", "{\"a\":\"\\u0000\"}",
                "{\"a\":[1 2]}", "{\"a\":{\"b\":1}", "[[[]]", "{\"a\":1 \"b\":2}", "{\"a\"::1}", "{1:2}",
                "{\"a\":\"\\ud83d\\u12\"}"
        };
        int n = (int)(sizeof(bad) / sizeof(bad[0]));
        for(int i = 0; i < n; i++){
                tld_json_obj* o = NULL;
                int r = parse_cstr(bad[i], &o);
                CHECK(r == TLD_FAIL);
                if(r != TLD_FAIL){
                        fprintf(stderr, "  input [%s] parsed\n", bad[i]);
                        tld_json_obj_free(o);
                }
        }

        /* embedded NUL byte inside a string */
        {
                tld_json_obj* o = NULL;
                const char s[] = "{\"a\":\"x\0y\"}";
                CHECK(parse_bytes(s, (int)sizeof(s) - 1, &o) == TLD_FAIL);
        }

        /* every proper prefix of a realistic response must fail */
        {
                const char* full = "{\"model\":\"x\",\"message\":{\"role\":\"assistant\",\"content\":\"a \\\"b\\\" \\u00e9\\n\","
                        "\"tool_calls\":[{\"function\":{\"name\":\"f\",\"arguments\":{\"x\":[1,2.5e-3,true,false,null]}}}]},"
                        "\"done\":true,\"total_duration\":5123456789}";
                int len = (int)strlen(full);
                int all_fail = 1;
                tld_json_obj* o = NULL;
                for(int l = 0; l < len; l++){
                        o = NULL;
                        if(parse_bytes(full, l, &o) != TLD_FAIL){
                                fprintf(stderr, "  prefix of length %d parsed\n", l);
                                all_fail = 0;
                                tld_json_obj_free(o);
                        }
                }
                CHECK(all_fail);
                o = NULL;
                CHECK(parse_bytes(full, len, &o) == TLD_OK);
                tld_json_obj_free(o);
        }
        /* NULL input */
        {
                tld_json_obj* o = NULL;
                CHECK(tld_json_parse(NULL, &o) == TLD_FAIL);
        }
}

static void test_deep_nesting(void)
{
        int depth = 100000;
        char* s = malloc(depth * 2 + 16);
        tld_json_obj* o = NULL;
        int p = 0;

        /* deep arrays */
        for(int i = 0; i < depth; i++){
                s[p++] = '[';
        }
        for(int i = 0; i < depth; i++){
                s[p++] = ']';
        }
        s[p] = 0;
        CHECK(parse_cstr(s, &o) == TLD_FAIL);

        /* deep objects */
        p = 0;
        for(int i = 0; i < 20000; i++){
                memcpy(s + p, "{\"a\":", 5);
                p += 5;
        }
        s[p++] = '1';
        for(int i = 0; i < 20000; i++){
                s[p++] = '}';
        }
        s[p] = 0;
        CHECK(parse_cstr(s, &o) == TLD_FAIL);

        /* 512 levels are fine, 513 are not */
        p = 0;
        for(int i = 0; i < 512; i++){
                s[p++] = '[';
        }
        for(int i = 0; i < 512; i++){
                s[p++] = ']';
        }
        s[p] = 0;
        o = NULL;
        CHECK(parse_cstr(s, &o) == TLD_OK);
        tld_json_obj_free(o);
        o = NULL;

        p = 0;
        for(int i = 0; i < 513; i++){
                s[p++] = '[';
        }
        for(int i = 0; i < 513; i++){
                s[p++] = ']';
        }
        s[p] = 0;
        CHECK(parse_cstr(s, &o) == TLD_FAIL);
        free(s);
}

static void test_long_strings(void)
{
        int sizes[] = {15, 16, 17, 255, 256, 257, 4095, 4096, 4097, 6143, 6144, 6145, 100000};
        for(int k = 0; k < (int)(sizeof(sizes) / sizeof(sizes[0])); k++){
                int n = sizes[k];
                char* s = malloc(n + 1);
                tld_strbuf* b = NULL;
                tld_json_obj* o = NULL;
                tld_json_obj* p = NULL;
                const char* got = NULL;
                for(int i = 0; i < n; i++){
                        /* mix in characters that need escaping */
                        int m = i % 11;
                        s[i] = m == 3 ? '"' : m == 7 ? '\\' : m == 9 ? '\n' : (char)('a' + (i % 26));
                }
                s[n] = 0;
                tld_strbuf_alloc(&b, 64);
                o = TLD_JSON_OBJECT(TLD_JSTR("s", s), TLD_JSTR("t", "after"));
                CHECK(tld_json_dump(o, b, 0) == TLD_OK);
                CHECK(parse_cstr(TLD_STR(b), &p) == TLD_OK);
                CHECK(tld_json_get_str(p, "s", &got) == TLD_OK && strcmp(got, s) == 0);
                CHECK(tld_json_get_str(p, "t", &got) == TLD_OK && strcmp(got, "after") == 0);
                tld_json_obj_free(o);
                tld_json_obj_free(p);
                tld_strbuf_free(b);

                /* the same length of plain text, and escaped quotes at the
                   end of the old 4096 byte lexer buffer */
                {
                        char* raw = malloc(2 * n + 16);
                        int q = 0;
                        memcpy(raw, "{\"s\":\"", 6);
                        q = 6;
                        for(int i = 0; i < n; i++){
                                if(i % 2){
                                        raw[q++] = '\\';
                                        raw[q++] = '"';
                                }else{
                                        raw[q++] = 'x';
                                }
                        }
                        raw[q++] = '"';
                        raw[q++] = '}';
                        raw[q] = 0;
                        tld_strbuf_alloc(&b, q + 1);
                        tld_strbuf_append(b, raw);
                        free(raw);
                }
                p = NULL;
                CHECK(tld_json_parse(TLD_STR(b), &p) == TLD_OK);
                CHECK(tld_json_get_str(p, "s", &got) == TLD_OK && (int)strlen(got) == n);
                tld_json_obj_free(p);
                tld_strbuf_free(b);
                free(s);
        }
}

static void test_search_many(void)
{
        tld_json_obj* o = NULL;
        tld_json_obj* r = NULL;
        tld_strbuf* b = NULL;
        tld_strbuf_alloc(&b, 64);
        tld_strbuf_append(b, "{\"x\":[");
        for(int i = 0; i < 40; i++){
                char tmp[64];
                snprintf(tmp, sizeof(tmp), "%s{\"k\":%d,\"o\":{\"k\":\"s%d\"}}", i ? "," : "", i, i);
                tld_strbuf_append(b, tmp);
        }
        tld_strbuf_append(b, "]}");
        CHECK(tld_json_parse(TLD_STR(b), &o) == TLD_OK);
        CHECK(tld_json_search(o, "k", &r) == TLD_OK);
        CHECK(r != NULL && r->n == 80);
        tld_json_obj_free(r);
        tld_json_obj_free(o);
        tld_strbuf_free(b);
}

static void test_set_val(void)
{
        tld_json_obj* o = NULL;
        tld_json_val* v = NULL;
        const char* s = NULL;
        int64_t i = 0;
        tld_strbuf* b = NULL;
        tld_json_obj* p = NULL;

        CHECK(parse_cstr("{\"a\":\"string\",\"b\":{\"c\":[1,2,3]},\"d\":5,\"e\":[\"x\"]}", &o) == TLD_OK);

        tld_json_val_alloc(&v);
        v->type = TLD_JSON_INT;
        v->value.i_num = 7;
        CHECK(tld_json_set_val(o, "a", v) == TLD_OK);        /* STR -> INT */
        CHECK(tld_json_get_int(o, "a", &i) == TLD_OK && i == 7);
        CHECK(tld_json_set_val(o, "b", v) == TLD_OK);        /* OBJ -> INT */
        CHECK(tld_json_get_int(o, "b", &i) == TLD_OK && i == 7);
        tld_json_val_free(v);
        v = NULL;

        tld_json_val_alloc(&v);
        v->type = TLD_JSON_STR;
        tld_strbuf_alloc(&v->value.str, 16);
        tld_strbuf_append(v->value.str, "now a string");
        CHECK(tld_json_set_val(o, "d", v) == TLD_OK);        /* INT -> STR */
        CHECK(tld_json_get_str(o, "d", &s) == TLD_OK && strcmp(s, "now a string") == 0);
        CHECK(tld_json_set_val(o, "e", v) == TLD_OK);        /* ARR -> STR */
        CHECK(tld_json_get_str(o, "e", &s) == TLD_OK && strcmp(s, "now a string") == 0);
        tld_json_val_free(v);
        v = NULL;

        /* set an object value from a subtree of the same document */
        CHECK(parse_cstr("{\"x\":{\"y\":{\"z\":1}},\"w\":2}", &p) == TLD_OK);
        CHECK(tld_json_set_val(p, "x", get_val(get_val(p, "x")->value.obj, "y")) == TLD_OK);
        CHECK(tld_json_get_int(p, "x.z", &i) == TLD_OK && i == 1);
        tld_json_obj_free(p);
        p = NULL;

        tld_strbuf_alloc(&b, 64);
        CHECK(tld_json_dump(o, b, 0) == TLD_OK);
        CHECK(parse_cstr(TLD_STR(b), &p) == TLD_OK);
        CHECK(tld_json_get_str(p, "e", &s) == TLD_OK && strcmp(s, "now a string") == 0);
        tld_json_obj_free(p);
        tld_json_obj_free(o);
        tld_strbuf_free(b);
}

static void test_build_request(void)
{
        /* the shape the ai module sends to /api/chat */
        tld_strbuf* b = NULL;
        tld_json_obj* p = NULL;
        const char* s = NULL;
        double d = 0;
        int bo = -1;
        int64_t i = 0;
        const char* user = "Classify: \"my bill is wrong\"\n\tthanks \xF0\x9F\x99\x8F";
        tld_json_obj* o = TLD_JSON_OBJECT(
                TLD_JSTR("model", "llama3.2"),
                TLD_JARR("messages", TLD_JSON_ARRAY(
                           TLD_JOBJ(NULL, TLD_JSON_OBJECT(TLD_JSTR("role", "system"), TLD_JSTR("content", "Answer \"yes\" or \"no\"."))),
                           TLD_JOBJ(NULL, TLD_JSON_OBJECT(TLD_JSTR("role", "user"), TLD_JSTR("content", user)))
                           )),
                TLD_JBOOL("stream", 0),
                TLD_JOBJ("options", TLD_JSON_OBJECT(TLD_JNUM("temperature", 0.2), TLD_JINT("num_ctx", 8192), TLD_JINT("seed", 42))),
                TLD_JARR("stop", TLD_JSON_ARRAY(TLD_JSTR(NULL, "\n\n"), TLD_JSTR(NULL, "</s>"), TLD_JNUM(NULL, 1.5), TLD_JINT(NULL, 3), TLD_JBOOL(NULL, 1), TLD_JNULL(NULL)))
                );
        tld_strbuf_alloc(&b, 64);
        CHECK(tld_json_dump(o, b, 0) == TLD_OK);
        CHECK(parse_cstr(TLD_STR(b), &p) == TLD_OK);
        CHECK(tld_json_get_str(p, "messages[1].content", &s) == TLD_OK && strcmp(s, user) == 0);
        CHECK(tld_json_get_str(p, "messages[0].content", &s) == TLD_OK && strcmp(s, "Answer \"yes\" or \"no\".") == 0);
        CHECK(tld_json_get_bool(p, "stream", &bo) == TLD_OK && bo == 0);
        CHECK(tld_json_get_num(p, "options.temperature", &d) == TLD_OK && d == 0.2);
        CHECK(tld_json_get_int(p, "options.num_ctx", &i) == TLD_OK && i == 8192);
        CHECK(tld_json_get_str(p, "stop[0]", &s) == TLD_OK && strcmp(s, "\n\n") == 0);
        CHECK(tld_json_get_num(p, "stop[2]", &d) == TLD_OK && d == 1.5);
        CHECK(tld_json_get_int(p, "stop[3]", &i) == TLD_OK && i == 3);
        CHECK(tld_json_get_bool(p, "stop[4]", &bo) == TLD_OK && bo == 1);
        CHECK(tld_json_get_str(p, "stop[5]", &s) == TLD_FAIL);
        CHECK(strstr(TLD_STR(b), "\"num_ctx\": 8192") != NULL);
        tld_json_obj_free(p);
        tld_json_obj_free(o);
        tld_strbuf_free(b);
}

/* tld_json_search compared at most 256 bytes of the key: a 300-byte key matched a
   stored 256-byte key that is its prefix, and missed the real 300-byte key. */
static void test_long_key(void)
{
        char k256[257];
        char k300[301];
        tld_strbuf* b = NULL;
        tld_json_obj* o = NULL;
        tld_json_obj* r = NULL;
        const char* v = NULL;
        memset(k256, 'k', 256);
        k256[256] = 0;
        memset(k300, 'k', 300);
        k300[300] = 0;
        tld_strbuf_alloc(&b, 1024);
        tld_strbuf_append(b, "{\"");
        tld_strbuf_append(b, k256);
        tld_strbuf_append(b, "\":\"short\",\"");
        tld_strbuf_append(b, k300);
        tld_strbuf_append(b, "\":\"long\"}");
        CHECK(tld_json_parse(TLD_STR(b), &o) == TLD_OK);
        CHECK(tld_json_search(o, k300, &r) == TLD_OK);
        CHECK(r != NULL && r->n == 1);
        if(r && r->n == 1){
                CHECK(tld_json_get_str(r, k300, &v) == TLD_OK && strcmp(v, "long") == 0);
        }
        tld_json_obj_free(r);
        r = NULL;
        CHECK(tld_json_search(o, k256, &r) == TLD_OK);
        CHECK(r != NULL && r->n == 1);
        tld_json_obj_free(r);
        tld_json_obj_free(o);
        tld_strbuf_free(b);
}

/* tld_json_dump stopped indenting at 31 spaces: level 8 and deeper all sat at 31. */
static void test_deep_indent(void)
{
        tld_json_obj* o = NULL;
        tld_strbuf* b = NULL;
        char want[64];
        CHECK(parse_cstr("{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":1}}}}}}}}}}", &o) == TLD_OK);
        tld_strbuf_alloc(&b, 256);
        CHECK(tld_json_dump(o, b, 0) == TLD_OK);
        /* the innermost key is at level 10: 40 spaces */
        want[0] = '\n';
        memset(want + 1, ' ', 40);
        memcpy(want + 41, "\"a\": 1", 7);
        CHECK(strstr(TLD_STR(b), want) != NULL);
        if(strstr(TLD_STR(b), want) == NULL){
                fprintf(stderr, "%s\n", TLD_STR(b));
        }
        tld_json_obj_free(o);
        tld_strbuf_free(b);
}

/* A nested TLD_JSON_OBJECT / TLD_JSON_ARRAY that fails returns NULL; TLD_JOBJ/TLD_JARR used to skip a NULL
   value, so the outer build reported success without the nested part. */
static void test_null_entry(void)
{
        tld_json_obj* o = NULL;
        tld_json_arr* a = NULL;
        o = TLD_JSON_OBJECT(TLD_JSTR("a", "x"), TLD_JARR("v", NULL));
        CHECK(o == NULL);
        tld_json_obj_free(o);
        o = TLD_JSON_OBJECT(TLD_JSTR("a", "x"), TLD_JOBJ("v", NULL), TLD_JARR("w", TLD_JSON_ARRAY(TLD_JINT(NULL, 1))));
        CHECK(o == NULL);                       /* and the TLD_JSON_ARRAY after it is freed */
        tld_json_obj_free(o);
        a = TLD_JSON_ARRAY(TLD_JINT(NULL, 1), TLD_JOBJ(NULL, NULL));
        CHECK(a == NULL);
        tld_json_arr_free(a);
        /* a NULL string is still skipped */
        o = TLD_JSON_OBJECT(TLD_JSTR("a", NULL), TLD_JAUTO("b", NULL), TLD_JINT("n", 3));
        CHECK(o != NULL && o->n == 1);
        tld_json_obj_free(o);
}

/* With a caller-supplied container the back ends returned that same container on
   failure, so failure looked like success. They now return NULL and leave the
   container to the caller, holding the entries added so far. */
static void test_caller_container(void)
{
        tld_json_obj* o = TLD_JSON_OBJECT(TLD_JINT("n", 1));
        tld_json_obj* r = NULL;
        tld_json_arr* a = TLD_JSON_ARRAY(TLD_JINT(NULL, 1));
        tld_json_arr* ra = NULL;
        CHECK(o != NULL && a != NULL);
        if(o == NULL || a == NULL){
                return;
        }
        r = tld__json_obj_build(o, (tld_json_decoration[]){TLD_JINT("m", 2), TLD_JARR("bad", NULL),
                                                             TLD_JARR("later", TLD_JSON_ARRAY(TLD_JINT(NULL, 3)))}, 3);
        CHECK(r == NULL);
        CHECK(o->n == 2);                       /* n and m */
        ra = tld__json_arr_build(a, (tld_json_decoration[]){TLD_JOBJ(NULL, NULL)}, 1);
        CHECK(ra == NULL);
        CHECK(a->n == 1);
        r = tld__json_obj_build(o, (tld_json_decoration[]){TLD_JINT("k", 4)}, 1);
        CHECK(r == o && o->n == 3);
        tld_json_obj_free(o);
        tld_json_arr_free(a);
}

/* The checks, in the order a plain run does them; arguments select by name. */
/* tld_json_set_val takes a getter path and sets exactly that one value: nested keys,
 * array elements, appending, adding a missing key, refusing a missing parent, and no
 * longer touching same-named keys elsewhere in the tree. */
static void test_set_path(void)
{
        tld_json_obj* o = NULL;
        tld_json_obj* t = NULL;
        tld_json_val* v = NULL;
        int64_t i = 0;
        const char* s = NULL;
        tld_json_arr* a = NULL;

        CHECK(parse_cstr("{\"id\":1,\"a\":{\"id\":2,\"b\":[{\"id\":3},{\"id\":4}]},\"c\":{\"id\":5}}", &o) == TLD_OK);
        tld_json_val_alloc(&v);
        v->type = TLD_JSON_INT;
        v->value.i_num = 99;

        CHECK(tld_json_set_val(o, "a.b[1].id", v) == TLD_OK);       /* one nested value */
        CHECK(tld_json_get_int(o, "a.b[1].id", &i) == TLD_OK && i == 99);
        CHECK(tld_json_get_int(o, "a.b[0].id", &i) == TLD_OK && i == 3);
        CHECK(tld_json_get_int(o, "a.id", &i) == TLD_OK && i == 2);
        CHECK(tld_json_get_int(o, "c.id", &i) == TLD_OK && i == 5);
        CHECK(tld_json_get_int(o, "id", &i) == TLD_OK && i == 1);

        CHECK(tld_json_set_val(o, "id", v) == TLD_OK);              /* top level only */
        CHECK(tld_json_get_int(o, "id", &i) == TLD_OK && i == 99);
        CHECK(tld_json_get_int(o, "a.id", &i) == TLD_OK && i == 2);
        CHECK(tld_json_get_int(o, "c.id", &i) == TLD_OK && i == 5);

        CHECK(tld_json_set_val(o, "c.new", v) == TLD_OK);           /* missing key is added */
        CHECK(tld_json_get_int(o, "c.new", &i) == TLD_OK && i == 99);
        CHECK(tld_json_set_val(o, "a.b[2]", v) == TLD_OK);          /* one past the end: append */
        CHECK(tld_json_get_arr(o, "a.b", &a) == TLD_OK && a->n == 3);
        CHECK(tld_json_get_int(o, "a.b[2]", &i) == TLD_OK && i == 99);

        CHECK(tld_json_set_val(o, "a.b[9]", v) == TLD_FAIL);        /* further past the end */
        CHECK(tld_json_set_val(o, "nope.x", v) == TLD_FAIL);        /* missing parent */
        CHECK(tld_json_set_val(o, "id.x", v) == TLD_FAIL);          /* parent is not an object */
        CHECK(tld_json_set_val(o, "a[0]", v) == TLD_FAIL);          /* parent is not an array */
        CHECK(tld_json_set_val(o, "a.", v) == TLD_FAIL);            /* empty key */
        tld_json_val_free(v);
        v = NULL;

        /* a parsed top-level array */
        CHECK(parse_cstr("[\"x\",\"y\"]", &t) == TLD_OK);
        tld_json_val_alloc(&v);
        v->type = TLD_JSON_STR;
        tld_strbuf_alloc(&v->value.str, 8);
        tld_strbuf_append(v->value.str, "z");
        CHECK(tld_json_set_val(t, "[1]", v) == TLD_OK);
        CHECK(tld_json_get_str(t, "[1]", &s) == TLD_OK && strcmp(s, "z") == 0);
        CHECK(tld_json_get_str(t, "[0]", &s) == TLD_OK && strcmp(s, "x") == 0);
        tld_json_val_free(v);
        tld_json_obj_free(t);
        tld_json_obj_free(o);
}

/* tld_json_parse on C text, tld_json_parse_n on a byte range. */
static void test_parse_text(void)
{
        tld_json_obj *o = NULL;
        const char *s = NULL;
        const char doc[] = "{\"a\":\"x\"}{\"b\":1}";
        CHECK(tld_json_parse("{\"a\": \"x\"}", &o) == TLD_OK);
        CHECK(o && tld_json_get_str(o, "a", &s) == TLD_OK && strcmp(s, "x") == 0);
        tld_json_obj_free(o);
        o = NULL;
        CHECK(tld_json_parse_n(doc, 9, &o) == TLD_OK);              /* the first object only */
        CHECK(o && tld_json_get_str(o, "a", &s) == TLD_OK && strcmp(s, "x") == 0);
        tld_json_obj_free(o);
        o = NULL;
        CHECK(tld_json_parse_n(doc, sizeof doc - 1, &o) == TLD_FAIL);    /* two objects */
        CHECK(tld_json_parse_n("{\"a\":1}\0", 8, &o) == TLD_FAIL);      /* NUL after it */
        CHECK(tld_json_parse_n("{}", 0, &o) == TLD_FAIL);                /* empty */
        CHECK(o == NULL);
}

/* TLD_JSON_COMPACT writes no whitespace outside strings and reads back the same. */
static void test_compact(void)
{
        tld_json_obj *o = NULL;
        tld_json_obj *p = NULL;
        tld_strbuf *a = NULL;
        tld_strbuf *b = NULL;
        CHECK(parse_cstr("{ \"k\" : [1, {\"s\": \"a b\\n\"}, [], {}], \"e\": {} }", &o) == TLD_OK);
        tld_strbuf_alloc(&a, 16);
        tld_strbuf_alloc(&b, 16);
        CHECK(tld_json_dump(o, a, TLD_JSON_COMPACT) == TLD_OK);
        CHECK(strcmp(TLD_STR(a), "{\"k\":[1,{\"s\":\"a b\\n\"},[],{}],\"e\":{}}") == 0);
        CHECK(parse_cstr(TLD_STR(a), &p) == TLD_OK);
        CHECK(tld_json_dump(p, b, TLD_JSON_COMPACT) == TLD_OK);
        CHECK(strcmp(TLD_STR(a), TLD_STR(b)) == 0);
        tld_strbuf_clear(a);
        tld_strbuf_clear(b);
        CHECK(tld_json_dump(o, a, 0) == TLD_OK);                    /* indented still the same tree */
        CHECK(tld_json_dump(p, b, 0) == TLD_OK);
        CHECK(strcmp(TLD_STR(a), TLD_STR(b)) == 0);
        tld_strbuf_free(a);
        tld_strbuf_free(b);
        tld_json_obj_free(o);
        tld_json_obj_free(p);
}

/* tld_json_obj_add / tld_json_arr_add build containers one entry at a time. */
static void test_add(void)
{
        tld_json_obj *o = NULL;
        tld_json_arr *a = NULL;
        tld_strbuf *t = NULL;
        int64_t i = 0;

        CHECK(tld_json_obj_add(&o, TLD_JSTR("skip", NULL)) == TLD_OK);  /* skipped: nothing made */
        CHECK(o == NULL);
        CHECK(tld_json_arr_add(&a, TLD_JINT(NULL, 1)) == TLD_OK);
        CHECK(tld_json_arr_add(&a, TLD_JSTR(NULL, "two")) == TLD_OK);
        CHECK(tld_json_obj_add(&o, TLD_JSTR("name", "x")) == TLD_OK);
        CHECK(tld_json_obj_add(&o, TLD_JARR("list", a)) == TLD_OK);     /* o owns a now */
        a = NULL;
        CHECK(tld_json_obj_add(&o, TLD_JBOOL("on", 1)) == TLD_OK);
        tld_strbuf_alloc(&t, 16);
        CHECK(tld_json_dump(o, t, TLD_JSON_COMPACT) == TLD_OK);
        CHECK(strcmp(TLD_STR(t), "{\"name\":\"x\",\"list\":[1,\"two\"],\"on\":true}") == 0);
        CHECK(tld_json_get_int(o, "list[0]", &i) == TLD_OK && i == 1);

        /* a NULL child fails; the caller's object keeps what it had */
        CHECK(tld_json_obj_add(&o, TLD_JOBJ("bad", NULL)) == TLD_FAIL);
        CHECK(o != NULL && o->n == 3);
        CHECK(tld_json_arr_add(&a, TLD_JOBJ(NULL, NULL)) == TLD_FAIL);  /* new one freed */
        CHECK(a == NULL);
        tld_strbuf_free(t);
        tld_json_obj_free(o);
}

/* RFC 8259 strings and numbers: raw control characters, malformed UTF-8 and numbers a
   double cannot hold are rejected; the writer always produces valid JSON. */
static void test_strict(void)
{
        static const struct { const char *text; int ok; } in[] = {
                {"{\"a\":\"x\ny\"}", 0},            /* raw newline */
                {"{\"a\":\"x\ty\"}", 0},            /* raw tab */
                {"{\"a\":\"x\x1fy\"}", 0},          /* raw 0x1f */
                {"{\"a\":\"x\x7fy\"}", 1},          /* DEL is allowed */
                {"{\"a\":\"\xe2\x82\xac\"}", 1},    /* U+20AC */
                {"{\"a\":\"\xf0\x9f\x98\x80\"}", 1},/* U+1F600 */
                {"{\"a\":\"\xff\"}", 0},             /* never valid */
                {"{\"a\":\"\xc3\"}", 0},             /* truncated */
                {"{\"a\":\"\xc0\x80\"}", 0},         /* overlong NUL */
                {"{\"a\":\"\xe0\x80\xaf\"}", 0},    /* overlong '/' */
                {"{\"a\":\"\xed\xa0\x80\"}", 0},    /* UTF-8 surrogate */
                {"{\"a\":\"\xf4\x90\x80\x80\"}", 0},/* above U+10FFFF */
                {"{\"\xff\":1}", 0},                 /* in a key */
                {"{\"a\":1e999}", 0},
                {"{\"a\":-1e999}", 0},
                {"{\"a\":1e-999}", 1},              /* underflow: 0 */
        };
        tld_json_obj *o = NULL;
        tld_json_obj *p = NULL;
        tld_strbuf *b = NULL;
        const char *str = NULL;
        double d = 1.0;
        for(size_t i = 0; i < sizeof in / sizeof in[0]; i++){
                int rc = tld_json_parse(in[i].text, &o);
                if((rc == TLD_OK) != in[i].ok){
                        fprintf(stderr, "CHECK failed: input %zu %s\n", i, in[i].ok ? "rejected" : "accepted");
                }
                CHECK((rc == TLD_OK) == in[i].ok);
                tld_json_obj_free(o);
                o = NULL;
        }
        CHECK(parse_cstr("{\"a\":1e-999}", &o) == TLD_OK && tld_json_get_num(o, "a", &d) == TLD_OK && d == 0.0);
        tld_json_obj_free(o);
        o = NULL;

        /* a lone surrogate escape becomes U+FFFD */
        CHECK(parse_cstr("{\"a\":\"\\ud800x\"}", &o) == TLD_OK);
        CHECK(o && tld_json_get_str(o, "a", &str) == TLD_OK && strcmp(str, "\xef\xbf\xbdx") == 0);
        tld_json_obj_free(o);
        o = NULL;

        /* invalid UTF-8 put in by hand is written as \ufffd and reads back */
        o = TLD_JSON_OBJECT(TLD_JSTR("latin1", "caf\xe9"), TLD_JSTR("ok", "\xe2\x82\xac"));
        CHECK(o != NULL);
        tld_strbuf_alloc(&b, 32);
        CHECK(tld_json_dump(o, b, TLD_JSON_COMPACT) == TLD_OK);
        CHECK(strcmp(TLD_STR(b), "{\"latin1\":\"caf\\ufffd\",\"ok\":\"\xe2\x82\xac\"}") == 0);
        CHECK(parse_cstr(TLD_STR(b), &p) == TLD_OK);
        CHECK(p && tld_json_get_str(p, "latin1", &str) == TLD_OK && strcmp(str, "caf\xef\xbf\xbd") == 0);
        tld_strbuf_free(b);
        tld_json_obj_free(o);
        tld_json_obj_free(p);
}

/* A parsed top-level array is written back as the array, also from a copy; once the
   wrapper holds anything else it is an ordinary object. A real object with the same
   key stays an object. */
static void test_top_level_roundtrip(void)
{
        tld_json_obj *o = NULL;
        tld_json_obj *c = NULL;
        tld_strbuf *b = NULL;
        tld_strbuf_alloc(&b, 32);
        CHECK(parse_cstr("[1, \"x\", null, {\"k\": []}]", &o) == TLD_OK);
        CHECK(tld_json_dump(o, b, TLD_JSON_COMPACT) == TLD_OK);
        CHECK(strcmp(TLD_STR(b), "[1,\"x\",null,{\"k\":[]}]") == 0);
        tld_strbuf_clear(b);
        CHECK(tld_json_dump(o, b, 0) == TLD_OK && TLD_STR(b)[0] == '[');
        tld_strbuf_clear(b);
        CHECK(tld_json_obj_copy(&c, o) == TLD_OK);
        CHECK(tld_json_dump(c, b, TLD_JSON_COMPACT) == TLD_OK && strcmp(TLD_STR(b), "[1,\"x\",null,{\"k\":[]}]") == 0);
        tld_strbuf_clear(b);
        CHECK(tld_json_obj_add(&c, TLD_JINT("n", 2)) == TLD_OK);
        CHECK(tld_json_dump(c, b, TLD_JSON_COMPACT) == TLD_OK);
        CHECK(strcmp(TLD_STR(b), "{\"Top Level Arr\":[1,\"x\",null,{\"k\":[]}],\"n\":2}") == 0);
        tld_json_obj_free(c);
        tld_json_obj_free(o);
        o = NULL;
        tld_strbuf_clear(b);
        CHECK(parse_cstr("{\"Top Level Arr\": [1]}", &o) == TLD_OK);
        CHECK(tld_json_dump(o, b, TLD_JSON_COMPACT) == TLD_OK && strcmp(TLD_STR(b), "{\"Top Level Arr\":[1]}") == 0);
        tld_json_obj_free(o);
        tld_strbuf_free(b);
}

static const struct {
        const char *name;
        void (*fn)(void);
        const char *about;
} checks[] = {
        {"roundtrip-prompts", test_roundtrip_prompts, "prompt-like strings survive dump/parse"},
        {"escapes", test_escapes, "string escapes and \\u sequences"},
        {"whitespace", test_whitespace, "whitespace between tokens"},
        {"quoted-typing", test_quoted_typing, "quoted values (\"123\", \"true\", \"null\") stay strings"},
        {"numbers", test_numbers, "number parsing"},
        {"writer-numbers", test_writer_numbers, "numbers written by the dumper"},
        {"ollama-chat", test_ollama_chat, "an Ollama /api/chat reply"},
        {"ollama-decision", test_ollama_decision, "an Ollama decision reply"},
        {"ollama-embed", test_ollama_embed, "an Ollama /api/embed reply (768-dim)"},
        {"ollama-lists", test_ollama_lists, "an Ollama /api/tags model list"},
        {"top-level-array", test_top_level_array, "a top-level array"},
        {"bad-paths", test_bad_paths, "lookups with malformed paths fail"},
        {"malformed", test_malformed, "malformed JSON is rejected"},
        {"deep-nesting", test_deep_nesting, "deeply nested input"},
        {"long-strings", test_long_strings, "long strings"},
        {"search-many", test_search_many, "lookups in a large object"},
        {"set-val", test_set_val, "setting values"},
        {"set-path", test_set_path, "tld_json_set_val with paths"},
        {"build-request", test_build_request, "building a request object"},
        {"long-key", test_long_key, "search with keys longer than 256 bytes"},
        {"deep-indent", test_deep_indent, "dump indents every level, also past 31 spaces"},
        {"null-entry", test_null_entry, "a TLD_JOBJ/TLD_JARR entry holding NULL fails the build"},
        {"caller-container", test_caller_container, "a failed add to the caller's container returns NULL"},
        {"parse-text", test_parse_text, "tld_json_parse on C text, tld_json_parse_n on a byte range"},
        {"compact", test_compact, "TLD_JSON_COMPACT writes no whitespace and reads back the same"},
        {"add", test_add, "tld_json_obj_add / tld_json_arr_add, one entry at a time"},
        {"strict", test_strict, "control characters, malformed UTF-8 and out-of-range numbers are rejected"},
        {"top-level-roundtrip", test_top_level_roundtrip, "a parsed top-level array dumps back as the array"},
};

int main(int argc, char *argv[])
{
        const int n_checks = (int) (sizeof checks / sizeof checks[0]);
        test_init(&argc, argv, "[CHECK ...]",
                  "Checks for the JSON fixes and additions.\n"
                  "\n"
                  "CHECK names (default: all, in this order):\n"
                  "  roundtrip-prompts  prompt-like strings survive dump/parse\n"
                  "  escapes            string escapes and \\u sequences\n"
                  "  whitespace         whitespace between tokens\n"
                  "  quoted-typing      quoted values stay strings\n"
                  "  numbers            number parsing\n"
                  "  writer-numbers     numbers written by the dumper\n"
                  "  ollama-chat        an Ollama /api/chat reply\n"
                  "  ollama-decision    an Ollama decision reply\n"
                  "  ollama-embed       an Ollama /api/embed reply (768-dim)\n"
                  "  ollama-lists       an Ollama /api/tags model list\n"
                  "  top-level-array    a top-level array\n"
                  "  bad-paths          lookups with malformed paths fail\n"
                  "  malformed          malformed JSON is rejected\n"
                  "  deep-nesting       deeply nested input\n"
                  "  long-strings       long strings\n"
                  "  search-many        lookups in a large object\n"
                  "  set-val            setting values\n"
                  "  set-path           tld_json_set_val with paths\n"
                  "  build-request      building a request object\n"
                  "  long-key           search with keys longer than 256 bytes\n"
                  "  deep-indent        dump indents every level, also past 31 spaces\n"
                  "  null-entry         a TLD_JOBJ/TLD_JARR entry holding NULL fails the build\n"
                  "  caller-container   a failed add to the caller's container returns NULL\n"
                  "  parse-text         tld_json_parse on C text, tld_json_parse_n on a byte range\n"
                  "  compact            TLD_JSON_COMPACT writes no whitespace and reads back the same\n"
                  "  add                tld_json_obj_add / tld_json_arr_add, one entry at a time\n"
                  "  strict             control characters, malformed UTF-8 and out-of-range numbers\n"
                  "  top-level-roundtrip  a parsed top-level array dumps back as the array\n"
                  "\n"
                  "Example: regress-json escapes malformed");
        for(int i = 1; i < argc; i++){
                int k = 0;
                while(k < n_checks && strcmp(argv[i], checks[k].name) != 0){
                        k++;
                }
                if(k == n_checks){
                        fprintf(stderr, "regress-json: no check named '%s' (see -h)\n", argv[i]);
                        return 2;
                }
        }
        for(int k = 0; k < n_checks; k++){
                int want = argc == 1;
                int c0 = n_check;
                int f0 = n_fail;
                for(int i = 1; i < argc; i++){
                        want |= strcmp(argv[i], checks[k].name) == 0;
                }
                if(!want){
                        continue;
                }
                tld_section("%s: %s", checks[k].name, checks[k].about);
                test_expect_errors();
                checks[k].fn();
                test_expect_errors_end();
                if(n_fail == f0){
                        tld_success("%s: %d checks passed", checks[k].name, n_check - c0);
                }
        }
        if(n_fail){
                fprintf(stderr, "regress-json: %d checks, %d failed\n", n_check, n_fail);
                return EXIT_FAILURE;
        }
        tld_kv("total", "%d checks, 0 failed", n_check);
        return EXIT_SUCCESS;
}
