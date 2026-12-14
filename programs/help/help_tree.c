// help_tree.c: see help_tree.h. md4c walks the text; a stack of open list items
// collects each item's links and the items nested under it.
#include "help_tree.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "md4c.h"

// A list of nodes, linked through next.
typedef struct {
    help_node *head, *tail;
} list;

// A list item that is open (its end not seen yet).
typedef struct item {
    struct item *up;    // the item this one is nested in; NULL at the top
    list links;         // the links of this item, one node each
    list kids;         // the nodes of the items nested in this one
} item;

// A growable string, always NUL-terminated once it has text.
typedef struct {
    char *s;
    size_t len, cap;
} buf;

typedef struct {
    list top;           // the nodes of the first top-level list
    item *cur;          // the innermost open item; NULL outside items
    int seen_list;      // the first top-level list has started
    int list_depth;     // open UL/OL blocks of the first list
    int ignored;        // open blocks of a later top-level list (skipped)
    int in_link;        // inside a link whose text is being read
    buf text;           // the text of the link being read
    buf href;           // the target of the link being read
    int err;            // errno of the failure that stopped the parse
} parser;

static void list_append(list *l, help_node *n)
{
    n->next = NULL;
    if (l->tail != NULL)
        l->tail->next = n;
    else
        l->head = n;
    l->tail = n;
}

static void list_join(list *dst, list *src)
{
    if (src->head == NULL)
        return;
    if (dst->tail != NULL)
        dst->tail->next = src->head;
    else
        dst->head = src->head;
    dst->tail = src->tail;
}

static int buf_add(buf *b, const char *p, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 64;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *s = realloc(b->s, cap);
        if (s == NULL)
            return 0;
        b->s = s;
        b->cap = cap;
    }
    if (n)
        memcpy(b->s + b->len, p, n);
    b->len += n;
    b->s[b->len] = '\0';
    return 1;
}

static char *copy_str(const char *s, size_t n)
{
    char *d = malloc(n + 1);
    if (d != NULL) {
        if (n)
            memcpy(d, s, n);
        d[n] = '\0';
    }
    return d;
}

static void free_list(list *l)
{
    help_tree_free(l->head);
    l->head = l->tail = NULL;
}

// Frees everything the parser holds, after a failed parse.
static void discard(parser *p)
{
    free_list(&p->top);
    while (p->cur != NULL) {
        item *it = p->cur;
        p->cur = it->up;
        free_list(&it->links);
        free_list(&it->kids);
        free(it);
    }
}

static int fail(parser *p, int err)
{
    p->err = err;
    return -1;   // md4c stops the parse when a callback returns non-zero
}

static int enter_block(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    (void)detail;
    parser *p = userdata;
    if (p->ignored) {
        p->ignored++;
        return 0;
    }
    if (type == MD_BLOCK_UL || type == MD_BLOCK_OL) {
        if (p->list_depth == 0) {
            if (p->seen_list) {     // a later top-level list: skipped
                p->ignored = 1;
                return 0;
            }
            p->seen_list = 1;
        }
        p->list_depth++;
    } else if (type == MD_BLOCK_LI) {
        item *it = calloc(1, sizeof *it);
        if (it == NULL)
            return fail(p, ENOMEM);
        it->up = p->cur;
        p->cur = it;
    }
    return 0;
}

// Emits a closed item: each link is a node of the list the item sits in; the
// items nested under it hang under its last link, or move up when it has none.
static void close_item(parser *p)
{
    item *it = p->cur;
    p->cur = it->up;
    list *dst = p->cur != NULL ? &p->cur->kids : &p->top;
    if (it->links.head == NULL) {
        list_join(dst, &it->kids);
    } else {
        help_node *link = it->links.head;
        while (link != NULL) {
            help_node *nx = link->next;
            if (nx == NULL)
                link->child = it->kids.head;
            list_append(dst, link);
            link = nx;
        }
    }
    free(it);
}

static int leave_block(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    (void)detail;
    parser *p = userdata;
    if (p->ignored) {
        p->ignored--;
        return 0;
    }
    if (type == MD_BLOCK_UL || type == MD_BLOCK_OL) {
        p->list_depth--;
    } else if (type == MD_BLOCK_LI) {
        close_item(p);
    }
    return 0;
}

static int enter_span(MD_SPANTYPE type, void *detail, void *userdata)
{
    parser *p = userdata;
    if (p->ignored || p->cur == NULL || type != MD_SPAN_A)
        return 0;
    const MD_SPAN_A_DETAIL *a = detail;
    p->in_link = 1;
    p->text.len = 0;
    p->href.len = 0;
    if (!buf_add(&p->href, a->href.text, a->href.size))
        return fail(p, ENOMEM);
    return 0;
}

static int leave_span(MD_SPANTYPE type, void *detail, void *userdata)
{
    (void)detail;
    parser *p = userdata;
    if (p->ignored || !p->in_link || type != MD_SPAN_A)
        return 0;
    p->in_link = 0;
    help_node *n = calloc(1, sizeof *n);
    if (n == NULL)
        return fail(p, ENOMEM);
    const char *text = p->text.s != NULL ? p->text.s : "";
    n->text = copy_str(text, p->text.len);
    n->page = copy_str(p->href.s, p->href.len);
    if (n->text == NULL || n->page == NULL) {
        free(n->text);
        free(n->page);
        free(n);
        return fail(p, ENOMEM);
    }
    list_append(&p->cur->links, n);
    return 0;
}

static int text_cb(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *userdata)
{
    parser *p = userdata;
    if (p->ignored || !p->in_link)
        return 0;
    // Markup (emphasis, code spans' marks) is dropped; a line break is a space.
    if (type == MD_TEXT_NORMAL || type == MD_TEXT_CODE || type == MD_TEXT_ENTITY) {
        if (!buf_add(&p->text, text, size))
            return fail(p, ENOMEM);
    } else if (type == MD_TEXT_SOFTBR || type == MD_TEXT_BR) {
        if (!buf_add(&p->text, " ", 1))
            return fail(p, ENOMEM);
    }
    return 0;
}

help_node *help_tree_parse(const char *md, size_t len)
{
    if (len > (size_t)UINT_MAX) {     // MD_SIZE is unsigned
        errno = EINVAL;
        return NULL;
    }
    parser p = { 0 };
    MD_PARSER hooks = {
        .abi_version = 0,
        .flags = MD_DIALECT_GITHUB | MD_FLAG_NOHTML,
        .enter_block = enter_block,
        .leave_block = leave_block,
        .enter_span = enter_span,
        .leave_span = leave_span,
        .text = text_cb,
    };
    int rc = md_parse(md, (MD_SIZE)len, &hooks, &p);
    free(p.text.s);
    free(p.href.s);
    if (rc != 0 || p.err != 0) {
        int err = p.err != 0 ? p.err : EINVAL;
        discard(&p);
        errno = err;
        return NULL;
    }
    if (p.top.head == NULL) {         // no list of links in the text
        errno = EINVAL;
        return NULL;
    }
    return p.top.head;
}

void help_tree_free(help_node *n)
{
    while (n != NULL) {
        help_node *next = n->next;
        help_tree_free(n->child);
        free(n->text);
        free(n->page);
        free(n);
        n = next;
    }
}

const help_node *help_tree_find(const help_node *n, const char *page)
{
    for (; n != NULL; n = n->next) {
        if (strcmp(n->page, page) == 0)
            return n;
        const help_node *found = help_tree_find(n->child, page);
        if (found != NULL)
            return found;
    }
    return NULL;
}
