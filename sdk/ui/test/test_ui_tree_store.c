// Host tests for the tree view's node store (sdk/ui, task 9.2.17a):
// ui_tree_store.c, pure. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_internal.h"

static ui_tree_node *add(ui_tree_store *s, ui_tree_node *parent, int index, const char *text)
{
    ui_tree_node *n = NULL;
    assert(ui__tree_insert(s, parent, index, text, 0, &n) == 0);
    assert(n != NULL && ui__tree_owned(s, n));
    return n;
}

// The visible rows' texts and depths, as "text/depth" joined by spaces.
static void check_rows(ui_tree_store *s, const char *want)
{
    char got[512] = "";
    int n = ui__tree_rows(s);
    assert(n >= 0);
    for (int i = 0; i < n; i++) {
        char one[64];
        snprintf(one, sizeof one, "%s%s/%d", i ? " " : "", s->rows[i]->text, s->depth[i]);
        strcat(got, one);
    }
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "rows: got \"%s\", want \"%s\"\n", got, want);
        abort();
    }
}

static void test_insert(void)
{
    ui_tree_store s, other;
    ui__tree_init(&s);
    ui__tree_init(&other);
    ui_tree_node *b = add(&s, NULL, 0, "b");
    add(&s, NULL, 0, "a");    // start
    add(&s, NULL, 2, "d");    // end
    add(&s, NULL, 2, "c");    // middle
    check_rows(&s, "a/0 b/0 c/0 d/0");
    ui_tree_node *b2 = add(&s, b, 0, "b2");
    add(&s, b, 0, "b1");
    assert(ui__tree_index(b2) == 1 && ui__tree_index(b) == 1);
    check_rows(&s, "a/0 b/0 c/0 d/0");   // b is collapsed
    ui__tree_set_expanded(&s, b, true);
    check_rows(&s, "a/0 b/0 b1/1 b2/1 c/0 d/0");

    ui_tree_node *x = NULL;
    assert(ui__tree_insert(&s, b, 3, "x", 0, &x) == EINVAL && x == NULL);   // past the count
    assert(ui__tree_insert(&s, b, -1, "x", 0, &x) == EINVAL);
    assert(ui__tree_insert(&s, NULL, 0, "\xff", 0, &x) == EINVAL);
    assert(ui__tree_insert(&s, NULL, 0, NULL, 0, &x) == EINVAL);
    ui_tree_node *o = add(&other, NULL, 0, "o");
    assert(ui__tree_insert(&s, o, 0, "x", 0, &x) == EINVAL);   // another store's node
    assert(!ui__tree_owned(&s, o) && !ui__tree_owned(&s, NULL));

    char text[] = "copy";
    ui_tree_node *c = add(&s, NULL, 0, text);
    text[0] = 'X';
    assert(strcmp(c->text, "copy") == 0 && c->icon == -1 && c->data == 0);
    assert(ui__tree_set_text(&s, c, "new") == 0 && strcmp(c->text, "new") == 0);
    assert(ui__tree_set_text(&s, c, "\xc3") == EINVAL && strcmp(c->text, "new") == 0);
    assert(ui__tree_set_text(&s, o, "z") == EINVAL);
    ui__tree_free(&s);
    ui__tree_free(&other);
}

static void test_rows(void)
{
    ui_tree_store s;
    ui__tree_init(&s);
    ui_tree_node *a = add(&s, NULL, 0, "a");
    ui_tree_node *a1 = add(&s, a, 0, "a1");
    ui_tree_node *a11 = add(&s, a1, 0, "a11");
    add(&s, NULL, 1, "b");
    // Expanding a deep node under a closed parent adds no rows.
    ui__tree_set_expanded(&s, a1, true);
    check_rows(&s, "a/0 b/0");
    assert(!ui__tree_visible(&s, a11) && ui__tree_row_of(&s, a11) == -1);
    ui__tree_set_expanded(&s, a, true);
    check_rows(&s, "a/0 a1/1 a11/2 b/0");
    assert(ui__tree_visible(&s, a11) && ui__tree_row_of(&s, a11) == 2);
    ui__tree_set_expanded(&s, a1, false);
    check_rows(&s, "a/0 a1/1 b/0");
    // An insert below a hidden node leaves the rows alone; a shown one adds a row.
    add(&s, a1, 1, "a12");
    check_rows(&s, "a/0 a1/1 b/0");
    add(&s, a, 1, "a2");
    check_rows(&s, "a/0 a1/1 a2/1 b/0");
    ui__tree_free(&s);
}

static void test_remove(void)
{
    ui_tree_store s;
    ui__tree_init(&s);
    ui_tree_node *a = add(&s, NULL, 0, "a");
    ui_tree_node *b = add(&s, NULL, 1, "b");
    ui_tree_node *b1 = add(&s, b, 0, "b1");
    add(&s, b1, 0, "b11");
    ui_tree_node *b2 = add(&s, b, 1, "b2");
    ui__tree_set_expanded(&s, b, true);
    ui__tree_set_expanded(&s, b1, true);
    check_rows(&s, "a/0 b/0 b1/1 b11/2 b2/1");
    assert(s.removals == 0);

    assert(ui__tree_remove(&s, b2) == 0);   // a leaf
    check_rows(&s, "a/0 b/0 b1/1 b11/2");
    assert(s.removals == 1);
    assert(ui__tree_remove(&s, b1) == 0);   // a branch
    check_rows(&s, "a/0 b/0");
    assert(b->nkids == 0 && !ui__tree_has_box(b));
    assert(ui__tree_remove(&s, b) == 0);    // the last top-level node
    check_rows(&s, "a/0");
    assert(s.removals == 3);
    assert(ui__tree_remove(&s, NULL) == EINVAL && ui__tree_remove(&s, &s.root) == EINVAL);

    add(&s, a, 0, "a1");
    add(&s, NULL, 1, "c");
    assert(ui__tree_remove_children(&s, a) == 0 && a->nkids == 0);
    assert(s.removals == 4);
    assert(ui__tree_remove_children(&s, a) == 0 && s.removals == 4);   // nothing to remove
    assert(ui__tree_remove_children(&s, NULL) == 0);
    check_rows(&s, "");
    assert(s.removals == 5 && s.root.nkids == 0);
    ui__tree_free(&s);
}

static void test_after_remove(void)
{
    ui_tree_store s;
    ui__tree_init(&s);
    ui_tree_node *only = add(&s, NULL, 0, "only");
    assert(ui__tree_after_remove(only) == NULL);
    ui_tree_node *k1 = add(&s, only, 0, "k1");
    assert(ui__tree_after_remove(k1) == only);   // only child -> parent
    ui_tree_node *k2 = add(&s, only, 1, "k2");
    ui_tree_node *k3 = add(&s, only, 2, "k3");
    assert(ui__tree_after_remove(k2) == k3);     // middle -> next
    assert(ui__tree_after_remove(k3) == k2);     // last -> previous
    assert(ui__tree_after_remove(k1) == k2);
    ui_tree_node *top2 = add(&s, NULL, 1, "top2");
    assert(ui__tree_after_remove(top2) == only);
    ui__tree_free(&s);
}

static void test_queries(void)
{
    ui_tree_store s;
    ui__tree_init(&s);
    ui_tree_node *a = add(&s, NULL, 0, "a");
    ui_tree_node *a1 = add(&s, a, 0, "a1");
    ui_tree_node *b = add(&s, NULL, 1, "b");
    assert(!ui__tree_has_box(a1) && !ui__tree_has_box(b));
    b->expandable = true;
    assert(ui__tree_has_box(b) && ui__tree_has_box(a));
    assert(ui__tree_contains(a, a) && ui__tree_contains(a, a1));
    assert(!ui__tree_contains(a1, a) && !ui__tree_contains(b, a1));
    assert(ui__tree_index(a) == 0 && ui__tree_index(b) == 1 && ui__tree_index(a1) == 0);
    assert(ui__tree_row_of(&s, a1) == -1 && ui__tree_row_of(&s, b) == 1);
    ui__tree_free(&s);
}

// Every node in the subtree below n, n not counted.
static int count(const ui_tree_node *n)
{
    int c = 0;
    for (int i = 0; i < n->nkids; i++)
        c += 1 + count(n->kids[i]);
    return c;
}

// 1,000 nodes in 10 levels: a chain of 10 with 99 leaves under each level
// plus the chain's next node.
static void test_big(void)
{
    ui_tree_store s;
    ui__tree_init(&s);
    ui_tree_node *p = NULL;
    for (int level = 0; level < 10; level++) {
        for (int i = 0; i < 99; i++) {
            char t[16];
            snprintf(t, sizeof t, "%d.%d", level, i);
            ui_tree_node *n = NULL;
            assert(ui__tree_insert(&s, p, i, t, i, &n) == 0);
        }
        ui_tree_node *next = add(&s, p, 0, "chain");
        if (p != NULL)
            ui__tree_set_expanded(&s, p, true);
        p = next;
    }
    assert(count(&s.root) == 1000);
    assert(ui__tree_rows(&s) == 1000);
    // Depth first: each chain node's subtree comes before its 99 leaf siblings.
    for (int r = 0; r < 10; r++)
        assert(s.depth[r] == r && strcmp(s.rows[r]->text, "chain") == 0);
    assert(s.depth[999] == 0 && strcmp(s.rows[999]->text, "0.98") == 0);
    ui__tree_set_expanded(&s, s.root.kids[0], false);
    assert(ui__tree_rows(&s) == 100);
    ui__tree_free(&s);
    // No sanitizer runs on the host (ASan/LSan fail on this aarch64 kernel); checked once
    // with mallinfo2 and GLIBC_TUNABLES=glibc.malloc.tcache_count=0: nothing leaked.
}

int main(void)
{
    test_insert();
    test_rows();
    test_remove();
    test_after_remove();
    test_queries();
    test_big();
    puts("test_ui_tree_store: ok");
    return 0;
}
