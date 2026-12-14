// Host test for help_tree.c: small texts, then doc/README.md itself.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "help_tree.h"

// Set by the Makefile: the doc/ folder, relative to kernel/ (where tests run).
#ifndef DOC_DIR
#define DOC_DIR "../doc"
#endif

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static void put(char *out, size_t cap, const char *s)
{
    strncat(out, s, cap - strlen(out) - 1);
}

// Writes the tree as "text>page(child child)", siblings separated by a space.
static void dump(const help_node *n, char *out, size_t cap)
{
    for (int first = 1; n != NULL; n = n->next, first = 0) {
        if (!first)
            put(out, cap, " ");
        put(out, cap, n->text);
        put(out, cap, ">");
        put(out, cap, n->page);
        if (n->child != NULL) {
            put(out, cap, "(");
            dump(n->child, out, cap);
            put(out, cap, ")");
        }
    }
}

// Parses text and compares the tree with want; "" for a NULL result, which
// must come with errno EINVAL.
static void check_tree(const char *name, const char *text, const char *want)
{
    char got[1024] = "";
    errno = 0;
    help_node *root = help_tree_parse(text, strlen(text));
    if (root == NULL) {
        int ok = strcmp(want, "NULL") == 0 && errno == EINVAL;
        if (!ok)
            printf("FAIL %s: got NULL (errno %d), want %s\n", name, errno, want);
        failed += !ok;
        return;
    }
    dump(root, got, sizeof got);
    if (strcmp(got, want) != 0)
        printf("FAIL %s: got \"%s\", want \"%s\"\n", name, got, want);
    failed += strcmp(got, want) != 0;
    help_tree_free(root);
}

static void test_small(void)
{
    check_tree("flat", "- [One](one.md)\n- [Two](two.md)\n", "One>one.md Two>two.md");
    check_tree("nested three deep",
               "- [A](a.md)\n  - [B](b.md)\n    - [C](c.md)\n",
               "A>a.md(B>b.md(C>c.md))");
    check_tree("three links in one item",
               "- [X](x.md), [Y](y.md), [Z](z.md)\n  - [W](w.md)\n",
               "X>x.md Y>y.md Z>z.md(W>w.md)");
    check_tree("item without a link moves its children up",
               "- plain\n  - [K](k.md)\n- [L](l.md)\n",
               "K>k.md L>l.md");
    check_tree("code span in link text", "- [`posix`](posix.md)\n", "posix>posix.md");
    check_tree("emphasis dropped from link text", "- [a *b* c](x.md)\n", "a b c>x.md");
    check_tree("anchor target kept", "- [Sec](#sec)\n", "Sec>#sec");
    check_tree("link outside the list ignored",
               "Read [this](t.md) first.\n\n- [A](a.md)\n", "A>a.md");
    check_tree("second top-level list ignored",
               "- [A](a.md)\n\ntext\n\n- [B](b.md)\n", "A>a.md");
    check_tree("no list", "# Title\n\nSome text [link](x.md).\n", "NULL");
    check_tree("empty text", "", "NULL");
}

static help_node *parse_file(const char *path, char **text_out)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    char *text = malloc(size + 1);
    size_t got = text != NULL ? fread(text, 1, size, f) : 0;
    fclose(f);
    if (text == NULL || got != (size_t)size) {
        free(text);
        return NULL;
    }
    help_node *root = help_tree_parse(text, got);
    *text_out = text;
    return root;
}

// Every page of the tree must exist under doc/ (the part after # dropped).
static int count_missing(const help_node *n)
{
    int missing = 0;
    for (; n != NULL; n = n->next) {
        char path[512];
        size_t len = strcspn(n->page, "#");
        snprintf(path, sizeof path, "%s/%.*s", DOC_DIR, (int)len, n->page);
        struct stat st;
        if (stat(path, &st) != 0) {
            printf("FAIL missing page: %s (node \"%s\")\n", path, n->text);
            missing++;
        }
        missing += count_missing(n->child);
    }
    return missing;
}

static void test_readme(void)
{
    char *text = NULL;
    help_node *root = parse_file(DOC_DIR "/README.md", &text);
    CHECK(root != NULL);
    if (root == NULL) {
        printf("FAIL: could not parse %s/README.md\n", DOC_DIR);
        free(text);
        return;
    }

    // The four top-level items, in order.
    const help_node *top = root;
    CHECK(top != NULL && strcmp(top->text, "User documentation") == 0);
    CHECK(top != NULL && top->next != NULL
          && strcmp(top->next->text, "Developer documentation") == 0);
    CHECK(top != NULL && top->next != NULL && top->next->next != NULL
          && strcmp(top->next->next->text, "Game development") == 0);
    CHECK(top != NULL && top->next != NULL && top->next->next != NULL && top->next->next->next != NULL
          && strcmp(top->next->next->next->text, "Internals") == 0);
    CHECK(top != NULL && top->next != NULL && top->next->next != NULL && top->next->next->next != NULL
          && top->next->next->next->next != NULL
          && strcmp(top->next->next->next->next->text, "Credits") == 0);
    CHECK(top != NULL && top->next != NULL && top->next->next != NULL && top->next->next->next != NULL
          && top->next->next->next->next != NULL && top->next->next->next->next->next == NULL);

    const help_node *sh = help_tree_find(root, "user/apps/shell/sh.md");
    CHECK(sh != NULL && strcmp(sh->text, "sh") == 0);

    const help_node *shell = help_tree_find(root, "user/apps/shell/README.md");
    CHECK(shell != NULL && strcmp(shell->text, "Shell applications") == 0);
    CHECK(shell != NULL && help_tree_find(shell->child, "user/apps/shell/sh.md") != NULL);

    const help_node *ui = help_tree_find(root, "developer/lua/lua-ui.md");
    CHECK(ui != NULL && strcmp(ui->text, "ui") == 0);

    CHECK(help_tree_find(root, "no/such/page.md") == NULL);
    CHECK(count_missing(root) == 0);

    help_tree_free(root);
    free(text);
}

int main(void)
{
    test_small();
    test_readme();
    if (failed) {
        printf("test_help_tree: %d failed\n", failed);
        return 1;
    }
    printf("test_help_tree: all passed\n");
    return 0;
}
