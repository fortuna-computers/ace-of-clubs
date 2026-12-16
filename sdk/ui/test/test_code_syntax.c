// Host tests of the code editor's scanners and highlight cache (9.2.19b):
// pure, no widget.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_syntax.h"

// Letters for the classes in a result string (by ui_code_class; numbers are 1).
static char letter(int cls)
{
    static const char l[] = { 'n', 'k', 'b', 's', '1', 'c', 'o', 'h', 'e', 'x', 'l', 't' };
    return l[cls];
}

// "k:local x:..." style: each span as <letter>[text], gaps left out.
static void show(const code_lang *lang, const char *line, uint16_t in, uint16_t *out, char *res)
{
    code_span sp[64];
    int n = 0;
    *out = lang->scan(line, strlen(line), in, sp, &n, 64);
    res[0] = '\0';
    for (int i = 0; i < n; i++) {
        char t[200];
        snprintf(t, sizeof t, "%s%c[%.*s]", i ? " " : "", letter(sp[i].cls), sp[i].len,
                 line + sp[i].col);
        strcat(res, t);
    }
}

static int failures;

static void expect(const code_lang *lang, const char *line, uint16_t in, const char *want,
                   uint16_t want_out)
{
    char res[2000];
    uint16_t out;
    show(lang, line, in, &out, res);
    if (strcmp(res, want) != 0 || out != want_out) {
        printf("FAIL %s: \"%s\" in=%u\n   got  %s (out %u)\n   want %s (out %u)\n", lang->name,
               line, in, res, out, want, want_out);
        failures++;
    }
}

// Lua states: kind << 4 | level.
#define LC(l) (uint16_t)(1 << 4 | (l))
#define LS(l) (uint16_t)(2 << 4 | (l))
#define LSQ (uint16_t)(3 << 4)
#define LDQ (uint16_t)(4 << 4)

static void test_lua(void)
{
    const code_lang *L = &code_lang_lua;
    expect(L, "local x = 1", 0, "k[local] o[=] 1[1]", 0);
    expect(L, "print(\"hi\") -- note", 0, "b[print] o[(] s[\"hi\"] o[)] c[-- note]", 0);
    expect(L, "x = foo", 0, "o[=]", 0);
    // long comments
    expect(L, "--[==[ x ]] y ]==] z", 0, "c[--[==[ x ]] y ]==]]", 0);
    expect(L, "--[==[ x ]] y", 0, "c[--[==[ x ]] y]", LC(2));
    expect(L, "still ]] in", LC(2), "c[still ]] in]", LC(2));
    expect(L, "end ]==] after", LC(2), "c[end ]==]]", 0);
    expect(L, "--[ not long", 0, "c[--[ not long]", 0);
    expect(L, "--[[ a ]] x", 0, "c[--[[ a ]]]", 0);
    // long strings
    expect(L, "x = [[a", 0, "o[=] s[[[a]", LS(0));
    expect(L, "b]] y", LS(0), "s[b]]]", 0);
    expect(L, "a[b[1]] = 2", 0, "o[[] o[[] 1[1] o[]]] o[=] 1[2]", 0);   // not long strings; ]] merge
    // '[[' inside a string is not a long string
    expect(L, "\"[[\" x", 0, "s[\"[[\"]", 0);
    // quotes and escapes
    expect(L, "\"a\\\"b\"", 0, "s[\"a\\\"b\"]", 0);
    expect(L, "'it''s'", 0, "s['it''s']", 0);
    expect(L, "\"abc", 0, "s[\"abc]", 0);
    expect(L, "\"abc\\", 0, "s[\"abc\\]", LDQ);
    expect(L, "def\"", LDQ, "s[def\"]", 0);
    expect(L, "\"a\\z  ", 0, "s[\"a\\z  ]", LDQ);
    expect(L, "'a\\n'", 0, "s['a\\n']", 0);
    // numbers
    expect(L, "0x1p4 1e-3 3.", 0, "1[0x1p4] 1[1e-3] 1[3.]", 0);
    expect(L, "1..2", 0, "1[1] o[..] 1[2]", 0);
    expect(L, "a..b", 0, "o[..]", 0);
    expect(L, ".5", 0, "1[.5]", 0);
    expect(L, "0xFF", 0, "1[0xFF]", 0);
    expect(L, "1e", 0, "1[1e]", 0);
    // attributes
    expect(L, "local x <const> = 1", 0, "k[local] k[<const>] o[=] 1[1]", 0);
    expect(L, "local f <close> = g", 0, "k[local] k[<close>] o[=]", 0);
    expect(L, "a < b", 0, "o[<]", 0);
    expect(L, "if x then return end", 0, "k[if] k[then] k[return] k[end]", 0);
    expect(L, "x.require", 0, "o[.] b[require]", 0);
    expect(L, "", 0, "", 0);
    expect(L, "", LS(3), "", LS(3));
}

#define CB 1
#define CD 2

static void test_teal(void)
{
    const code_lang *T = &code_lang_teal;
    // annotations: types are class t, but `string.` is the library
    expect(T, "local x: number = 1", 0, "k[local] o[:] t[number] o[=] 1[1]", 0);
    expect(T, "local function f(a: string, b: {integer}): boolean", 0,
           "k[local] k[function] o[(] o[:] t[string] o[,] o[:] o[{] t[integer] o[}):] t[boolean]", 0);
    expect(T, "x = string.format(\"a\")", 0, "o[=] b[string] o[.] o[(] s[\"a\"] o[)]", 0);
    expect(T, "local s: string", 0, "k[local] o[:] t[string]", 0);
    // records, enums, generics, `as`, `is`
    expect(T, "local record Point", 0, "k[local] k[record]", 0);
    expect(T, "global enum Color", 0, "k[global] k[enum]", 0);
    expect(T, "local type Pair = record<T>", 0, "k[local] k[type] o[=] k[record] o[<] o[>]", 0);
    expect(T, "x = y as number", 0, "o[=] k[as] t[number]", 0);
    expect(T, "if v is string then", 0, "k[if] k[is] t[string] k[then]", 0);
    // contextual words as names
    expect(T, "t.record = 1", 0, "o[.] o[=] 1[1]", 0);
    expect(T, "r:type()", 0, "o[:] o[()]", 0);
    expect(T, "x = { enum = 1, where = 2 }", 0, "o[=] o[{] o[=] 1[1] o[,] o[=] 1[2] o[}]", 0);
    expect(T, "if type(x) == \"a\" then", 0, "k[if] b[type] o[(] o[)] o[==] s[\"a\"] k[then]", 0);
    expect(T, "a.number = 1", 0, "o[.] o[=] 1[1]", 0);
    // a long string and a comment go on as in Lua
    expect(T, "x = [[a", 0, "o[=] s[[[a]", LS(0));
    expect(T, "-- record", 0, "c[-- record]", 0);
    expect(T, "local y = \"enum\"", 0, "k[local] o[=] s[\"enum\"]", 0);
}

static void test_c(void)
{
    const code_lang *C = &code_lang_c;
    expect(C, "int main(void) {", 0, "k[int] o[(] k[void] o[)] o[{]", 0);
    expect(C, "/* a */ b /* c", 0, "c[/* a */] c[/* c]", CB);
    expect(C, "still */ x", CB, "c[still */]", 0);
    expect(C, "no end", CB, "c[no end]", CB);
    expect(C, "\"/*\" x", 0, "s[\"/*\"]", 0);
    expect(C, "'\\'' + 1", 0, "s['\\''] o[+] 1[1]", 0);
    expect(C, "x = \"//\"; // c", 0, "o[=] s[\"//\"] o[;] c[// c]", 0);
    expect(C, "#define X \\", 0, "k[#define]", CD);
    expect(C, "  more(1) \\", CD, "o[(] 1[1] o[)]", CD);
    expect(C, "  last", CD, "", 0);
    expect(C, "#include <stdio.h>", 0, "k[#include] s[<stdio.h>]", 0);
    expect(C, "  # if X", 0, "k[# if]", 0);
    expect(C, "size_t n = 0x1fUL;", 0, "b[size_t] o[=] 1[0x1fUL] o[;]", 0);
    expect(C, "return NULL;", 0, "k[return] k[NULL] o[;]", 0);
    expect(C, "\"abc", 0, "s[\"abc]", 0);
    expect(C, "1.5f", 0, "1[1.5f]", 0);
    expect(C, "x/*c*/y", 0, "c[/*c*/]", 0);
}

#define MF(len) (uint16_t)(1 | (len) << 2)
#define MFT(len) (uint16_t)(1 | 2 | (len) << 2)

static void test_md(void)
{
    const code_lang *M = &code_lang_md;
    expect(M, "# Title", 0, "h[# Title]", 0);
    expect(M, "#x", 0, "", 0);
    expect(M, "####### seven", 0, "", 0);
    expect(M, "Title", 0, "", 0);
    expect(M, "=====", 0, "h[=====]", 0);
    expect(M, "---", 0, "h[---]", 0);
    expect(M, "- item", 0, "o[-]", 0);
    expect(M, "1. item", 0, "o[1.]", 0);
    expect(M, "> quote **b**", 0, "o[>] e[**b**]", 0);
    expect(M, "a **bold** and *it* and _u_", 0, "e[**bold**] e[*it*] e[_u_]", 0);
    expect(M, "a*b", 0, "", 0);
    expect(M, "2 * 3 * 4", 0, "", 0);
    expect(M, "snake_case_name", 0, "", 0);
    expect(M, "`code` x", 0, "x[`code`]", 0);
    expect(M, "``a`b`` x", 0, "x[``a`b``]", 0);
    expect(M, "`open", 0, "", 0);
    expect(M, "see [txt](http://x) and <http://y>", 0, "l[[txt](http://x)] l[<http://y>]", 0);
    expect(M, "[no link]", 0, "", 0);
    expect(M, "\\*not\\*", 0, "", 0);
    // fences
    expect(M, "```lua", 0, "x[```lua]", MF(3));
    expect(M, "# in fence", MF(3), "x[# in fence]", MF(3));
    expect(M, "~~~", MF(3), "x[~~~]", MF(3));    // does not close a ``` fence
    expect(M, "```", MF(3), "x[```]", 0);
    expect(M, "`````", MF(3), "x[`````]", 0);
    expect(M, "``", MF(3), "x[``]", MF(3));
    expect(M, "~~~", 0, "x[~~~]", MFT(3));
    expect(M, "```", MFT(3), "x[```]", MFT(3));
    expect(M, "~~~~", MFT(3), "x[~~~~]", 0);
    expect(M, "```` x", 0, "x[```` x]", MF(4));
    expect(M, "``` x", MF(4), "x[``` x]", MF(4));
    expect(M, "``` not `a fence", 0, "", 0);   // a backtick in the info string: no fence
}

// A cache over a real buffer: edits rescan only what changed.
static void test_cache(void)
{
    code_buf *b = code_buf_new();
    code_syn *c = code_syn_new();
    code_buf_on_change(b, (void (*)(void *, int, int, int))code_syn_changed, c);
    // 1000 lines of plain code, a comment block at 10-12
    char *text = malloc(1000 * 16);
    size_t at = 0;
    for (int i = 0; i < 1000; i++)
        at += (size_t)sprintf(text + at, "%sx = %d", i ? "\n" : "", i);
    code_buf_set(b, text, at, NULL);
    code_syn_set_lang(c, &code_lang_lua);
    const code_span *sp;
    code_syn_spans(c, b, 999, &sp);
    assert(code_syn_scanned(c) >= 999);
    // an edit in the middle without block comments: at most 2 lines rescanned
    unsigned long before = code_syn_scanned(c);
    code_buf_replace(b, (ui_code_pos){ 500, 0 }, (ui_code_pos){ 500, 0 }, "local ", 0, NULL);
    code_syn_spans(c, b, 999, &sp);
    assert(code_syn_scanned(c) - before <= 2);
    // opening a long comment at the top rescans to the end
    before = code_syn_scanned(c);
    code_buf_replace(b, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 0, 0 }, "--[[ ", 0, NULL);
    int n = code_syn_spans(c, b, 999, &sp);
    assert(code_syn_scanned(c) - before >= 990);
    assert(n == 1 && sp[0].cls == UI_CODE_COMMENT);
    // closing it again
    code_buf_replace(b, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 0, 5 }, "", 0, NULL);
    n = code_syn_spans(c, b, 999, &sp);
    assert(n >= 1 && sp[0].cls != UI_CODE_COMMENT);
    // inserted lines shift the cache
    code_buf_replace(b, (ui_code_pos){ 3, 0 }, (ui_code_pos){ 3, 0 }, "a\nb\n--[[\n", 0, NULL);
    assert(code_syn_class_at(c, b, (ui_code_pos){ 800, 0 }) == UI_CODE_COMMENT);
    code_buf_replace(b, (ui_code_pos){ 5, 0 }, (ui_code_pos){ 6, 0 }, "", 0, NULL);   // remove the "--[[" line
    assert(code_syn_class_at(c, b, (ui_code_pos){ 800, 0 }) != UI_CODE_COMMENT);
    // two edits before a rescan (a multi-record undo): the earlier one's range
    // still gets rescanned (review §6.2)
    assert(code_syn_class_at(c, b, (ui_code_pos){ 800, 0 }) != UI_CODE_COMMENT);
    code_buf_replace(b, (ui_code_pos){ 10, 0 }, (ui_code_pos){ 10, 0 }, "--[[ ", 0, NULL);
    code_buf_replace(b, (ui_code_pos){ 5, 0 }, (ui_code_pos){ 5, 0 }, "local ", 0, NULL);
    assert(code_syn_class_at(c, b, (ui_code_pos){ 800, 0 }) == UI_CODE_COMMENT);
    code_buf_replace(b, (ui_code_pos){ 10, 0 }, (ui_code_pos){ 10, 5 }, "", 0, NULL);
    code_buf_replace(b, (ui_code_pos){ 5, 0 }, (ui_code_pos){ 5, 6 }, "", 0, NULL);
    assert(code_syn_class_at(c, b, (ui_code_pos){ 800, 0 }) != UI_CODE_COMMENT);
    // no language: nothing
    code_syn_set_lang(c, NULL);
    assert(code_syn_spans(c, b, 10, &sp) == 0 && sp == NULL);
    assert(code_syn_class_at(c, b, (ui_code_pos){ 10, 0 }) == UI_CODE_NORMAL);
    code_syn_free(c);
    code_buf_free(b);
    free(text);
}

int main(void)
{
    test_lua();
    test_teal();
    test_c();
    test_md();
    test_cache();
    assert(code_lang_find("lua") == &code_lang_lua && code_lang_find("c") == &code_lang_c);
    assert(code_lang_find("markdown") == &code_lang_md && code_lang_find("cobol") == NULL);
    if (failures) {
        printf("%d scanner checks failed\n", failures);
        return 1;
    }
    printf("test_code_syntax: ok\n");
    return 0;
}
