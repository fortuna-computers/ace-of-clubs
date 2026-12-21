// Host unit tests for sh's parser, word expansion and prompt. Run with
// `make test` in kernel/.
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

static void check_redir(const sh_cmd_t *c, int k, int fd, sh_redir_kind_t kind, const char *file,
                        int src)
{
    assert(k < c->nredirs);
    const sh_redir_t *r = &c->redirs[k];
    assert(r->fd == fd && r->kind == kind);
    if (file != NULL)
        assert(strcmp(r->file, file) == 0);
    assert(r->src == src);
}

static void test_pipes_and_redirections(void)
{
    parse_ok("count 3|upper > out.txt");
    sh_pipeline_t *p = &line.pipelines[0];
    assert(p->count == 2);
    assert(strcmp(p->cmds[0].words[0], "count") == 0 && p->cmds[0].nredirs == 0);
    assert(strcmp(p->cmds[1].words[0], "upper") == 0);
    assert(p->cmds[1].nredirs == 1);
    check_redir(&p->cmds[1], 0, 1, SH_REDIR_WRITE, "out.txt", -1);
    parse_ok("upper <in.txt >>log");
    sh_cmd_t *c = &line.pipelines[0].cmds[0];
    assert(c->count == 1 && c->nredirs == 2);
    check_redir(c, 0, 0, SH_REDIR_READ, "in.txt", -1);
    check_redir(c, 1, 1, SH_REDIR_APPEND, "log", -1);
    parse_ok("> a upper > b");   // both are kept, applied in order
    c = &line.pipelines[0].cmds[0];
    assert(c->count == 1 && c->nredirs == 2);
    check_redir(c, 1, 1, SH_REDIR_WRITE, "b", -1);
}

static void test_fd_redirections(void)
{
    parse_ok("a 2>e");
    sh_cmd_t *c = &line.pipelines[0].cmds[0];
    assert(c->count == 1 && c->nredirs == 1);
    check_redir(c, 0, 2, SH_REDIR_WRITE, "e", -1);
    parse_ok("a 2>>e");
    check_redir(&line.pipelines[0].cmds[0], 0, 2, SH_REDIR_APPEND, "e", -1);
    parse_ok("a 1>o 0<i");
    c = &line.pipelines[0].cmds[0];
    check_redir(c, 0, 1, SH_REDIR_WRITE, "o", -1);
    check_redir(c, 1, 0, SH_REDIR_READ, "i", -1);
    parse_ok("a >o 2>&1");
    c = &line.pipelines[0].cmds[0];
    assert(c->nredirs == 2);
    check_redir(c, 0, 1, SH_REDIR_WRITE, "o", -1);
    check_redir(c, 1, 2, SH_REDIR_DUP, NULL, 1);
    parse_ok("a 2>&1 >o");
    c = &line.pipelines[0].cmds[0];
    check_redir(c, 0, 2, SH_REDIR_DUP, NULL, 1);
    check_redir(c, 1, 1, SH_REDIR_WRITE, "o", -1);
    parse_ok("a >&2 | b 0<&1");
    check_redir(&line.pipelines[0].cmds[0], 0, 1, SH_REDIR_DUP, NULL, 2);
    check_redir(&line.pipelines[0].cmds[1], 0, 0, SH_REDIR_DUP, NULL, 1);
    parse_ok("a 2>&1&");   // the digit ends the redirection
    assert(line.pipelines[0].background);
    // Only a lone unquoted digit right before the operator is an fd.
    parse_ok("echo 2 >f");
    c = &line.pipelines[0].cmds[0];
    assert(c->count == 2 && strcmp(c->words[1], "2") == 0);
    check_redir(c, 0, 1, SH_REDIR_WRITE, "f", -1);
    parse_ok("echo a2>f");
    c = &line.pipelines[0].cmds[0];
    assert(c->count == 2 && strcmp(c->words[1], "a2") == 0);
    check_redir(c, 0, 1, SH_REDIR_WRITE, "f", -1);
    parse_ok("echo \"2\">f");
    c = &line.pipelines[0].cmds[0];
    assert(c->count == 2 && strcmp(c->words[1], "\"2\"") == 0);
    check_redir(c, 0, 1, SH_REDIR_WRITE, "f", -1);
}

static void test_fd_redirection_errors(void)
{
    parse_fails("a 3>f", "3>: only 0, 1 and 2 can be redirected");
    parse_fails("a 5<f", "5<: only 0, 1 and 2 can be redirected");
    parse_fails("a 4>>f", "4>>: only 0, 1 and 2 can be redirected");
    parse_fails("a 2>&3", "syntax error: >& needs 0, 1 or 2");
    parse_fails("a >&-", "syntax error: >& needs 0, 1 or 2");
    parse_fails("a >&f", "syntax error: >& needs 0, 1 or 2");
    parse_fails("a 0<&x", "syntax error: <& needs 0, 1 or 2");
    parse_fails("a 2>", "syntax error: > needs a file name");
    parse_fails("a >a >b >c >d >e >f >g >h >i", "too many redirections in one command");
    parse_ok("a >a >b >c >d >e >f >g >h");   // eight fit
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

static char *args[] = { "one", "two words", "", "4", "5", "6", "7", "8", "9", "ten" };
static sh_vars_t vars = { .lookup = lookup, .name = "sh", .args = args, .count = 0 };

// Expand raw and compare with the expected words, given as one string
// with each word in <>: "<a><b c>" is two words, "" none.
static void expands_to(const char *raw, const char *expected)
{
    char *words[8];
    int n = sh_expand(raw, &vars, words, 8);
    char got[256] = "";
    if (n < 0)
        snprintf(got, sizeof got, "(error %d)", n);
    for (int i = 0; i < n; i++) {
        strcat(got, "<");
        strcat(got, words[i]);
        strcat(got, ">");
        free(words[i]);
    }
    if (strcmp(got, expected) != 0) {
        fprintf(stderr, "expand [%s] with %d args: expected %s, got %s\n", raw, vars.count, expected, got);
        assert(0);
    }
}

static void expands(const char *raw, const char *expected, bool drop_expected)
{
    char want[128] = "";
    if (!drop_expected)
        snprintf(want, sizeof want, "<%s>", expected);
    expands_to(raw, want);
}

static void test_expand(void)
{
    vars.count = 0;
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
    expands("x$1", "x", false);           // no $1
    expands("${}", "${}", false);
    expands("${HOME", "${HOME", false);
    expands("pre\"mid\"'end'", "premidend", false);
}

static void test_positional(void)
{
    vars.count = 3;   // one, "two words", ""
    expands_to("$0", "<sh>");
    expands_to("$#", "<3>");
    expands_to("$1-$2", "<one-two words>");
    expands_to("$3", "");                     // empty, unquoted: dropped
    expands_to("\"$3\"", "<>");
    expands_to("$4", "");                     // past $#
    expands_to("'$1'", "<$1>");
    expands_to("\\$1", "<$1>");
    expands_to("$@", "<one><two words>");     // the empty one is dropped
    expands_to("\"$@\"", "<one><two words><>");
    expands_to("x\"$@\"y", "<xone><two words><y>");
    expands_to("${@}", "<one><two words>");
    expands_to("$*", "<one><two words>");
    expands_to("\"$*\"", "<one two words >");
    expands_to("\"${*}\"", "<one two words >");

    vars.count = 10;
    expands_to("$10", "<one0>");              // $1, then 0
    expands_to("${10}", "<ten>");
    expands_to("${9}${11}", "<9>");
    expands_to("$#", "<10>");

    vars.count = 0;
    expands_to("$@", "");
    expands_to("\"$@\"", "");                 // no parameters: no word at all
    expands_to("\"$@\"\"\"", "<>");
    expands_to("\"x$@\"", "<x>");
    expands_to("\"$*\"", "<>");               // one empty word, as in POSIX
    expands_to("$#", "<0>");

    // Too many words for out: an error, nothing left to free.
    vars.count = 10;
    char *words[2];
    assert(sh_expand("\"$@\"", &vars, words, 2) == SH_EXPAND_TOO_MANY);
    assert(sh_expand("a", &vars, words, 0) == SH_EXPAND_TOO_MANY);
    assert(sh_expand("$UNSET", &vars, words, 0) == 0);   // dropped: fits

    // One string, as in NAME=value: the words joined, nothing dropped.
    vars.count = 3;
    char *joined = sh_expand_string("<$@>", &vars);
    assert(strcmp(joined, "<one two words >") == 0);
    free(joined);
    joined = sh_expand_string("$UNSET", &vars);
    assert(strcmp(joined, "") == 0);
    free(joined);
    vars.count = 0;
}

static void test_assignment(void)
{
    assert(sh_assignment("PATH=/sys") == 4);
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
    test_fd_redirections();
    test_fd_redirection_errors();
    test_lists_and_background();
    test_syntax_errors();
    test_limits();
    test_expand();
    test_positional();
    test_assignment();
    test_prompt();
    printf("sh: all tests passed\n");
    return 0;
}
