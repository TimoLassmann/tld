#include "tld.h"
#include "test.h"
#include <stdio.h>
#include <string.h>

/* A key and its text as tld_kv lines; a text longer than 87 bytes continues on the next
 * lines (broken at a space, which is dropped), so no line passes column 100. */
static void show(const char *key, const char *text)
{
        const int width = 87;
        int len;
        if(*text == 0){
                text = "(empty)";
        }
        len = (int)strlen(text);
        do{
                int n = len;
                if(n > width){
                        n = width;
                        while(n > 0 && text[n] != ' '){
                                n--;
                        }
                        if(n == 0){
                                n = width;
                        }
                }
                tld_kv(key, "%.*s", n, text);
                text += n;
                len -= n;
                if(*text == ' '){
                        text++;
                        len--;
                }
                key = "";
        }while(len > 0);
}

int test_new_template(void);
int test_get_vars_template(void);

/* unit-template TEMPLATE [key=value ...]: apply the template to the values. */
static int demo(int argc, char **argv)
{
        tld_hash *h = NULL;
        tld_hash *vars = NULL;
        tld_strbuf *t = NULL;
        const char *key = NULL;
        const char *value = NULL;
        TEST_RUN(tld_strbuf_alloc(&t, 64));
        TEST_RUN(tld_strbuf_append(t, argv[1]));
        TEST_RUN(tld_hash_alloc(&h, 16));
        tld_section("template");
        tld_kv("template", "%s", argv[1]);
        for(int i = 2; i < argc; i++){
                char *eq = strchr(argv[i], '=');
                TEST_ASSERT(eq != NULL && eq != argv[i], "expected key=value, got %s", argv[i]);
                *eq = 0;
                TEST_RUN(tld_hash_add(&h, argv[i], eq + 1));
                tld_kv(argv[i], "%s", eq + 1);
        }
        if(tld_template_vars(t, &vars) == TLD_OK){
                TEST_RUN(tld_hash_iter_init(vars));
                while(tld_hash_iter_next(vars, &key, &value) == TLD_OK){
                        tld_debug("template uses variable %s", key);
                }
        }
        TEST_RUN(tld_template_apply(t, h));
        fprintf(stdout, "%s\n", TLD_STR(t));
        tld_success("applied");
        tld_hash_free(vars);
        tld_hash_free(h);
        tld_strbuf_free(t);
        return TLD_OK;
ERROR:
        tld_hash_free(vars);
        tld_hash_free(h);
        tld_strbuf_free(t);
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[TEMPLATE [KEY=VALUE ...]]",
                  "With no arguments: applies 19 templates (some malformed on purpose) to a\n"
                  "fixed set of values, then extracts the variables of each template.\n"
                  "With TEMPLATE: replaces {{KEY}} with VALUE, keeps {{IF KEY}}...{{ELSE}}...\n"
                  "{{ENDIF}} branches by whether KEY is given, and prints the result (-vv also\n"
                  "lists the variables the template uses). A malformed template fails.\n"
                  "Example: unit-template '{{IF name}}Hi {{name}}!{{ELSE}}Hi stranger{{ENDIF}}' name=Ada");
        if(argc > 1){
                TEST_RUN(demo(argc, argv));
                return EXIT_SUCCESS;
        }
        tld_section("tld_template_apply");
        TEST_RUN(test_new_template());
        tld_success("templates applied");
        tld_section("tld_template_vars");
        TEST_RUN(test_get_vars_template());
        tld_success("variables extracted");
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}

int test_get_vars_template(void)
{
        char* test_templates[] = {
                // Basic template with variable substitution
                "Hello, {{name}}!",
                // IF block without a variable
                "{{IF age}}You are 12 years old.{{ENDIF}}",

                // IF block with a variable
                "{{IF age}}You are {{age}} years old.{{ENDIF}}",

                // IF-ELSE block with variable substitution
                "{{IF age}}You are {{age}} years old.{{ELSE}}Your age is unknown.{{ENDIF}}",

                // Nested IF statements with variable substitution
                "{{IF is_student}}You are a student.{{IF has_major}}Your major is {{major}}.{{ENDIF}}{{ENDIF}}",

                // Empty variables
                "Hello, {{empty_var}}!",

                // Unused variables (variables in the map but not in the template)
                "Hello, {{name}}! Today is {{day}}.",

                // IF block with no ELSE, and variable doesn't exist
                "{{IF is_employed}}You are employed.{{ENDIF}}",

                // Nested IF-ELSE blocks with conditionally missing variables
                "{{IF is_student}}Welcome, student! {{IF major}}Your major is {{major}}.{{ELSE}}Major unknown.{{ENDIF}}{{ELSE}}Welcome, guest!{{ENDIF}}",

                // Multiple variables in sequence
                "{{name}} is {{age}} years old and studying {{major}}.",

                // IF block with multiple variables
                "{{IF age}}Hello {{name}}, you are {{age}} years old.{{ENDIF}}",

                // ELSE without IF (should trigger an error in a well-formed parser)
                "{{ELSE}}This should not appear.{{ENDIF}}",

                // Mismatched IF and ENDIF (should trigger an error)
                "{{IF name}}Hello {{name}}.",

                // Properly nested IF blocks
                "{{IF name}}Hello {{name}}! {{IF age}}You are {{age}} years old.{{ENDIF}}{{ENDIF}}",

                // Mixed variables and plain text
                "Your name is {{name}}. You are {{age}}. {{IF is_student}}You are a student.{{ENDIF}} Enjoy your day.",

                // No variables, just plain text
                "This is a simple template with no variables.",

                // Edge case: Variables inside conditionals, but without valid map entries
                "{{IF missing_var}}This variable is missing: {{missing_var}}{{ELSE}}No variable found.{{ENDIF}}",

                // Multiple conditional branches
                "{{IF age}}Age: {{age}}{{ELSE}}No age provided.{{ENDIF}} {{IF name}}Name: {{name}}{{ELSE}}No name provided.{{ENDIF}}",

                // Long template with multiple variables and conditionals
                "Hello {{name}}! {{IF age}}You are {{age}} years old.{{ELSE}}Your age is unknown.{{ENDIF}} {{IF is_student}}You are a student studying {{major}}.{{ENDIF}}"
        };

        // Size of the array
        int num_test_templates = sizeof(test_templates) / sizeof(test_templates[0]);

        tld_hash* h = NULL;
        tld_strbuf* template = NULL;
        tld_strbuf* vars = NULL;
        TEST_RUN(tld_strbuf_alloc(&template, 64));
        TEST_RUN(tld_strbuf_alloc(&vars, 64));

        for (int i = 0; i < num_test_templates; i++) {
                tld_strbuf_clear(template);
                TEST_RUN(tld_strbuf_append(template, test_templates[i]));
                show("template", TLD_STR(template));
                int rc;
                test_expect_errors();
                rc = tld_template_vars(template, &h);
                test_expect_errors_end();
                if(rc == TLD_OK){
                        TEST_RUN(tld_hash_iter_init(h));
                        const char* key = NULL;
                        const char* value = NULL;
                        tld_strbuf_clear(vars);
                        while(tld_hash_iter_next(h, &key, &value) == TLD_OK){
                                if(TLD_STRLEN(vars)){
                                        TEST_RUN(tld_strbuf_append(vars, ", "));
                                }
                                TEST_RUN(tld_strbuf_append(vars, key));
                        }
                        show("vars", TLD_STRLEN(vars) ? TLD_STR(vars) : "(none)");
                        tld_hash_free(h);

                        h = NULL;
                }

        }
        tld_strbuf_free(template);
        tld_strbuf_free(vars);

        return TLD_OK;
ERROR:
        return TLD_FAIL;

}

int test_new_template(void)
{
        // Array of test templates
        char* test_templates[] = {
                // Basic template with variable substitution
                "Hello, {{name}}!",
                // IF block without a variable
                "{{IF age}}You are 12 years old.{{ENDIF}}",

                // IF block with a variable
                "{{IF age}}You are {{age}} years old.{{ENDIF}}",

                // IF-ELSE block with variable substitution
                "{{IF age}}You are {{age}} years old.{{ELSE}}Your age is unknown.{{ENDIF}}",

                // Nested IF statements with variable substitution
                "{{IF is_student}}You are a student.{{IF has_major}}Your major is {{major}}.{{ENDIF}}{{ENDIF}}",

                // Empty variables
                "Hello, {{empty_var}}!",

                // Unused variables (variables in the map but not in the template)
                "Hello, {{name}}! Today is {{day}}.",

                // IF block with no ELSE, and variable doesn't exist
                "{{IF is_employed}}You are employed.{{ENDIF}}",

                // Nested IF-ELSE blocks with conditionally missing variables
                "{{IF is_student}}Welcome, student! {{IF major}}Your major is {{major}}.{{ELSE}}Major unknown.{{ENDIF}}{{ELSE}}Welcome, guest!{{ENDIF}}",

                // Multiple variables in sequence
                "{{name}} is {{age}} years old and studying {{major}}.",

                // IF block with multiple variables
                "{{IF age}}Hello {{name}}, you are {{age}} years old.{{ENDIF}}",

                // ELSE without IF (should trigger an error in a well-formed parser)
                "{{ELSE}}This should not appear.{{ENDIF}}",

                // Mismatched IF and ENDIF (should trigger an error)
                "{{IF name}}Hello {{name}}.",

                // Properly nested IF blocks
                "{{IF name}}Hello {{name}}! {{IF age}}You are {{age}} years old.{{ENDIF}}{{ENDIF}}",

                // Mixed variables and plain text
                "Your name is {{name}}. You are {{age}}. {{IF is_student}}You are a student.{{ENDIF}} Enjoy your day.",

                // No variables, just plain text
                "This is a simple template with no variables.",

                // Edge case: Variables inside conditionals, but without valid map entries
                "{{IF missing_var}}This variable is missing: {{missing_var}}{{ELSE}}No variable found.{{ENDIF}}",

                // Multiple conditional branches
                "{{IF age}}Age: {{age}}{{ELSE}}No age provided.{{ENDIF}} {{IF name}}Name: {{name}}{{ELSE}}No name provided.{{ENDIF}}",

                // Long template with multiple variables and conditionals
                "Hello {{name}}! {{IF age}}You are {{age}} years old.{{ELSE}}Your age is unknown.{{ENDIF}} {{IF is_student}}You are a student studying {{major}}.{{ENDIF}}"
        };

        // Size of the array
        int num_test_templates = sizeof(test_templates) / sizeof(test_templates[0]);

        tld_hash* h = NULL;
        tld_strbuf* template = NULL;
        TEST_RUN(tld_strbuf_alloc(&template, 64));
        TEST_RUN(tld_hash_add(&h, "name", "Alica"));
        TEST_RUN(tld_hash_add(&h, "age", "101"));
        TEST_RUN(tld_hash_add(&h, "is_student", "yes"));
        TEST_RUN(tld_hash_add(&h, "major", "Computer Science"));

        for (int i = 0; i < num_test_templates; i++) {
                tld_strbuf_clear(template);
                TEST_RUN(tld_strbuf_append(template, test_templates[i]));
                show("template", TLD_STR(template));
                test_expect_errors();
                if(tld_template_apply(template, h) != TLD_OK){
                        tld_debug("template %d rejected (some test templates are malformed on purpose)", i);
                }
                test_expect_errors_end();
                show("result", TLD_STR(template));
        }
        tld_strbuf_free(template);
        tld_hash_free(h);

        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

