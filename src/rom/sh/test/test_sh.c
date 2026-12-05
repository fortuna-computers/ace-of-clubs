// Host unit tests for sh's parser, word expansion and prompt. Run with
// `make test` in src/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh.h"

static sh_line_t line;

static void parse_ok(const char *text)
{
    const char *err = sh_parse(text, &line);
    if (err != NULL) {
        printf("unexpected error for \"%s\": %s\n", text, err);
        assert(0);
    }
}

static void parse_fails(const char *text, const char *expected)
{
    const char *err = sh_parse(text, &line);
    if (err == NULL || strcmp(err, expected) != 0) {
        printf("\"%s\": expected \"%s\", got \"%s\"\n", text, expected, err ? err : "(ok)");
        assert(0);
    }
}

static void test_empty_lines(void)
{
    parse_ok("");
    assert(line.count == 0);
    parse_ok("   \t\n");
    assert(line.count == 0);
    parse_ok("# just a comment");
    assert(line.count == 0);
}

static void test_words(void)
{
    parse_ok("lua -e \"print(1)\"  x\n");
    assert(line.count == 1 && line.pipelines[0].count == 1);
    sh_cmd_t *c = &line.pipelines[0].cmds[0];
    assert(c->count == 4);
    assert(strcmp(c->words[0], "lua") == 0);
    assert(strcmp(c->words[1], "-e") == 0);
    assert(strcmp(c->words[2], "\"print(1)\"") == 0);   // raw: quotes kept
    assert(strcmp(c->words[3], "x") == 0 && c->words[4] == NULL);
    assert(!line.pipelines[0].background);
}

static void test_quotes_hold_operators_and_spaces(void)
{
    parse_ok("a 'x | y' \"p;q\" b\\ c d#e # comment");
    sh_cmd_t *c = &line.pipelines[0].cmds[0];
    assert(c->count == 5);
    assert(strcmp(c->words[1], "'x | y'") == 0);
    assert(strcmp(c->words[2], "\"p;q\"") == 0);
    assert(strcmp(c->words[3], "b\\ c") == 0);
    assert(strcmp(c->words[4], "d#e") == 0);   // # starts a comment only at a word's start
    parse_ok("a \"say \\\"hi\\\" | x\"");
    assert(line.pipelines[0].cmds[0].count == 2);
}

static void test_pipes_and_redirections(void)
{
    parse_ok("count 3|upper > out.txt");
    sh_pipeline_t *p = &line.pipelines[0];
    assert(p->count == 2);
    assert(strcmp(p->cmds[0].words[0], "count") == 0 && p->cmds[0].out == NULL);
    assert(strcmp(p->cmds[1].words[0], "upper") == 0);
    assert(strcmp(p->cmds[1].out, "out.txt") == 0 && !p->cmds[1].append);
    parse_ok("upper <in.txt >>log");
    sh_cmd_t *c = &line.pipelines[0].cmds[0];
    assert(c->count == 1 && strcmp(c->in, "in.txt") == 0);
    assert(strcmp(c->out, "log") == 0 && c->append);
    parse_ok("> a upper > b");   // the last one counts, as in other shells
    c = &line.pipelines[0].cmds[0];
    assert(c->count == 1 && strcmp(c->out, "b") == 0);
}

static void test_lists_and_background(void)
{
    parse_ok("count 9 & hello; upper &");
    assert(line.count == 3);
    assert(line.pipelines[0].background);
    assert(!line.pipelines[1].background);
    assert(line.pipelines[2].background);
    assert(strcmp(line.pipelines[1].cmds[0].words[0], "hello") == 0);
    parse_ok("hello;");
    assert(line.count == 1);
}

static void test_syntax_errors(void)
{
    parse_fails("| upper", "syntax error near |");
    parse_fails("hello |", "syntax error: | at the end");
    parse_fails("hello | | upper", "syntax error near |");
    parse_fails("; hello", "syntax error near ;");
    parse_fails("&", "syntax error near &");
    parse_fails("hello >", "syntax error: > needs a file name");
    parse_fails("hello < | x", "syntax error: < needs a file name");
    parse_fails("> out", "missing command before a redirection");
    parse_fails("echo 'open", "unterminated '");
    parse_fails("echo \"open", "unterminated \"");
    parse_fails("a && b", "&& is not supported yet");
    parse_fails("a || b", "|| is not supported yet");
}

static void test_limits(void)
{
    char text[SH_LINE_MAX + 10];
    memset(text, 'a', sizeof text - 1);
    text[sizeof text - 1] = '\0';
    parse_fails(text, "line too long");
    parse_ok("a|b|c|d|e|f|g|h");
    parse_fails("a|b|c|d|e|f|g|h|i", "too many commands in one pipeline");
    parse_fails("a;b;c;d;e;f;g;h;i", "too many commands on one line");
    char many[200] = "x";
    for (int i = 0; i < SH_WORDS_MAX; i++)
        strcat(many, " w");
    parse_fails(many, "too many words in one command");
}

// Variables for the expansion tests.
static const char *lookup(const char *name, void *ctx)
{
    (void)ctx;
    if (strcmp(name, "?") == 0)
        return "130";
    if (strcmp(name, "HOME") == 0)
        return "/sd";
    if (strcmp(name, "SP") == 0)
        return "a b";
    return NULL;
}

static void expands(const char *raw, const char *expected, bool drop_expected)
{
    bool drop = !drop_expected;
    char *got = sh_expand(raw, lookup, NULL, &drop);
    if (got == NULL || strcmp(got, expected) != 0 || drop != drop_expected) {
        printf("expand <%s>: expected <%s>%s, got <%s>%s\n", raw, expected,
               drop_expected ? " dropped" : "", got ? got : "(null)", drop ? " dropped" : "");
        assert(0);
    }
    free(got);
}

static void test_expand(void)
{
    expands("plain", "plain", false);
    expands("$HOME/x", "/sd/x", false);
    expands("${HOME}x", "/sdx", false);
    expands("$HOMEx", "", true);          // HOMEx is unset: no argument
    expands("\"$HOMEx\"", "", false);     // quoted: an empty argument
    expands("''", "", false);
    expands("$?", "130", false);
    expands("$SP", "a b", false);         // no splitting into more words
    expands("'$HOME'", "$HOME", false);
    expands("\"$HOME is \\\"home\\\"\"", "/sd is \"home\"", false);
    expands("\"a\\b\"", "a\\b", false);   // other backslashes stay inside "..."
    expands("a\\ b\\$HOME", "a b$HOME", false);
    expands("$", "$", false);
    expands("x$1", "x$1", false);
    expands("${}", "${}", false);
    expands("${HOME", "${HOME", false);
    expands("pre\"mid\"'end'", "premidend", false);
}

static void test_assignment(void)
{
    assert(sh_assignment("PATH=/rom") == 4);
    assert(sh_assignment("_x1=") == 3);
    assert(sh_assignment("=x") == 0);
    assert(sh_assignment("1X=2") == 0);
    assert(sh_assignment("hello") == 0);
    assert(sh_assignment("'A'=1") == 0);   // a quoted name is no assignment
}

static void test_prompt(void)
{
    char out[32];
    sh_prompt("\\w$ ", "/sd/docs", out, sizeof out);
    assert(strcmp(out, "/sd/docs$ ") == 0);
    sh_prompt("[\\w] \\$\\\\ \\x", "/", out, sizeof out);
    assert(strcmp(out, "[/] $\\ \\x") == 0);
    sh_prompt("trailing\\", "/", out, sizeof out);
    assert(strcmp(out, "trailing\\") == 0);
    char small[6];
    sh_prompt("\\w> ", "/sd/very/long", small, sizeof small);
    assert(strcmp(small, "/sd/v") == 0);
}

int main(void)
{
    test_empty_lines();
    test_words();
    test_quotes_hold_operators_and_spaces();
    test_pipes_and_redirections();
    test_lists_and_background();
    test_syntax_errors();
    test_limits();
    test_expand();
    test_assignment();
    test_prompt();
    printf("sh: all tests passed\n");
    return 0;
}
