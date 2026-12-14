// Host unit tests for sh's alias table and expansion. Run with `make test`
// in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh.h"
#include "sh_alias.h"

static sh_aliases_t aliases;

static void expands_to(const char *line, const char *expected)
{
    char out[SH_LINE_MAX];
    const char *err = sh_alias_expand(&aliases, line, out, sizeof out);
    if (err != NULL || strcmp(out, expected) != 0) {
        printf("\"%s\": expected \"%s\", got \"%s\" (%s)\n", line, expected, out,
               err ? err : "ok");
        assert(0);
    }
}

static void define(const char *name, const char *value)
{
    assert(sh_alias_set(&aliases, name, value) == NULL);
}

static void test_table(void)
{
    sh_alias_clear(&aliases);
    assert(sh_alias_get(&aliases, "ll") == NULL);
    define("ll", "ls -l");
    assert(strcmp(sh_alias_get(&aliases, "ll"), "ls -l") == 0);
    define("ll", "ls -la");   // replaced, not added
    assert(strcmp(sh_alias_get(&aliases, "ll"), "ls -la") == 0);
    assert(sh_alias_unset(&aliases, "ll"));
    assert(!sh_alias_unset(&aliases, "ll"));
    assert(sh_alias_get(&aliases, "ll") == NULL);
    define("empty", "");
    assert(strcmp(sh_alias_get(&aliases, "empty"), "") == 0);
}

static void test_names(void)
{
    assert(sh_alias_name_ok("ll"));
    assert(sh_alias_name_ok("git-st.2_x"));
    assert(!sh_alias_name_ok(""));
    assert(!sh_alias_name_ok("a b"));
    assert(!sh_alias_name_ok("a/b"));
    assert(!sh_alias_name_ok("$x"));
    assert(!sh_alias_name_ok("'q'"));
    char longname[SH_ALIAS_NAME_MAX + 1];
    memset(longname, 'a', SH_ALIAS_NAME_MAX);
    longname[SH_ALIAS_NAME_MAX] = '\0';
    assert(!sh_alias_name_ok(longname));
    assert(sh_alias_set(&aliases, "a b", "x") != NULL);
}

static void test_full_table(void)
{
    sh_alias_clear(&aliases);
    char name[8];
    for (int i = 0; i < SH_ALIAS_MAX; i++) {
        snprintf(name, sizeof name, "a%d", i);
        define(name, "x");
    }
    assert(strcmp(sh_alias_set(&aliases, "one-more", "x"), "too many aliases") == 0);
    define("a0", "y");   // replacing still works when full
    assert(sh_alias_unset(&aliases, "a3"));
    define("one-more", "x");
    sh_alias_clear(&aliases);
    assert(sh_alias_get(&aliases, "a0") == NULL);
}

static void test_expand(void)
{
    sh_alias_clear(&aliases);
    define("ll", "ls -l");
    define("p", "count 3 | upper");
    define("ls", "ls -F");       // refers to itself: expanded once
    define("a", "b x");          // a -> b -> a stops at a
    define("b", "a y");
    define("semi", "pwd;");      // ends where a command name may follow
    define("e", "");

    expands_to("", "");
    expands_to("ll", "ls -F -l");          // nested: ll -> ls -> ls -F
    expands_to("ll /sd\n", "ls -F -l /sd\n");
    expands_to("  ll  x", "  ls -F -l  x");
    expands_to("echo ll", "echo ll");       // only command names
    expands_to("ll|ll;ll&ll", "ls -F -l|ls -F -l;ls -F -l&ls -F -l");
    expands_to("p > out", "count 3 | upper > out");
    expands_to("ls", "ls -F");
    expands_to("a", "a y x");
    expands_to("b", "b x y");
    expands_to("semi ll", "pwd; ls -F -l");
    expands_to("e ll", " ls -F -l");        // empty alias: the next word is the command
    expands_to("'ll'", "'ll'");             // quoted: not an alias
    expands_to("\"ll\"", "\"ll\"");
    expands_to("\\ll", "\\ll");
    expands_to("ll'x'", "ll'x'");           // a different word
    expands_to("echo 'a; ll'", "echo 'a; ll'");
    expands_to("echo \"a\\\"; ll\"", "echo \"a\\\"; ll\"");
    expands_to("echo x # ; ll", "echo x # ; ll");   // comment
    expands_to("# ll", "# ll");
    expands_to("echo x>ll", "echo x>ll");   // a redirection target
    expands_to("echo 'open; ll", "echo 'open; ll");   // the parser reports it
    expands_to("lll", "lll");
}

static void test_expand_overflow(void)
{
    sh_alias_clear(&aliases);
    char big[SH_LINE_MAX];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    define("big", big);
    char out[SH_LINE_MAX];
    assert(sh_alias_expand(&aliases, "big", out, sizeof out) == NULL);
    assert(sh_alias_expand(&aliases, "big x", out, sizeof out) != NULL);
    assert(out[0] == '\0');
    char small[4];
    assert(sh_alias_expand(&aliases, "abc", small, sizeof small) == NULL);
    assert(sh_alias_expand(&aliases, "abcd", small, sizeof small) != NULL);
}

static void test_print(void)
{
    char *text = NULL;
    size_t size = 0;
    FILE *f = open_memstream(&text, &size);
    sh_alias_print(f, "q", "echo 'hi'");
    fclose(f);
    assert(strcmp(text, "alias q='echo '\\''hi'\\'''\n") == 0);
    free(text);
}

int main(void)
{
    test_table();
    test_names();
    test_full_table();
    test_expand();
    test_expand_overflow();
    test_print();
    sh_alias_clear(&aliases);
    printf("test_alias: all passed\n");
    return 0;
}
