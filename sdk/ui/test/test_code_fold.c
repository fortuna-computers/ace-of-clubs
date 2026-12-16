// Host tests of the code editor's folding (9.2.19d): the regions found per
// language (code_regions.c) and the folded set with its line <-> row mapping
// (code_fold.c). Pure, no widget.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_fold.h"

static int failures;

// The regions of text under a language, as "s-e s-e".
static void regions(const char *lang, const char *text, const char *want)
{
    code_buf *b = code_buf_new();
    assert(b != NULL && code_buf_set(b, text, strlen(text), NULL) == 0);
    code_syn *syn = code_syn_new();
    code_syn_set_lang(syn, code_lang_find(lang));
    code_range *r;
    int n = code_fold_scan(syn, b, &r);
    char got[400] = "";
    for (int i = 0; i < n; i++) {
        char t[24];
        snprintf(t, sizeof t, "%s%d-%d", i ? " " : "", r[i].start, r[i].end);
        strcat(got, t);
    }
    if (strcmp(got, want) != 0) {
        printf("FAIL %s regions of:\n%s\n   got  \"%s\"\n   want \"%s\"\n", lang, text, got, want);
        failures++;
    }
    free(r);
    code_syn_free(syn);
    code_buf_free(b);
}

static void test_teal(void)
{
    regions("teal", "local record Point\n  x: number\n  y: number\nend\n", "0-3");
    regions("teal", "local enum Color\n  \"red\"\n  \"green\"\nend\n", "0-3");
    regions("teal", "local interface Shape\n  area: function(): number\nend\n", "0-2");
    // nested in a function; the function and the record both fold
    regions("teal",
            "local function f()\n"          // 0
            "  local type R = record\n"     // 1
            "    a: number\n"
            "  end\n"                       // 3
            "  if x then\n"
            "    g()\n"
            "  end\n"
            "end\n",                        // 7
            "0-7 1-3");
    // a field named record opens nothing; neither does a one-line record
    regions("teal", "local t = { record = 1 }\nfunction f()\n  t.enum = 2\nend\n", "1-3");
    regions("teal", "local type A = record x: number end\n", "");
    // the same text in Lua has no record regions
    regions("lua", "local record Point\n  x: number\nend\n", "");
}

static void test_lua(void)
{
    regions("lua", "local function f()\n  return 1\nend\n", "0-2");
    regions("lua", "function a.b:c()\n  x()\nend", "0-2");
    // nested functions, an if/while/for/repeat inside (depth right, no region)
    regions("lua",
            "function f()\n"            // 0
            "  if x then\n"             // 1
            "    y()\n"
            "  elseif z then\n"         // 3
            "    w()\n"
            "  else\n"
            "    for i = 1, 3 do\n"     // 6
            "      repeat\n"
            "        k()\n"
            "      until done\n"
            "    end\n"                 // 10
            "  end\n"                   // 11
            "  local g = function()\n"  // 12
            "    return 2\n"
            "  end\n"                   // 14
            "end\n",                    // 15
            "0-15 12-14");
    // a one-line function is no region; a keyword in a string or comment is ignored
    regions("lua", "local f = function() return 1 end\nlocal s = \"function\" -- end\n", "");
    regions("lua", "function f()\n  local s = \"end\"\n  -- end\nend\n", "0-3");
    // long comments
    regions("lua", "--[[ one\ntwo ]]\nx = 1\n", "0-1");
    regions("lua", "--[==[ one\n]] still\nend ]==]\n", "0-2");
    regions("lua", "--[[ one line ]]\n-- two\n-- lines\n", "");
    regions("lua", "-- [[ not long\nfunction f()\n  g()\nend\n", "1-3");
    // an unterminated comment runs to the end
    regions("lua", "x = 1\n--[[ never\nclosed\n", "1-3");
    // a level over 15 is no long comment (as for the highlighter), and must not
    // overflow the closing bracket's buffer (review §6.1)
    regions("lua", "--[====================[ x\n]====================]\n", "");
}

static void test_c(void)
{
    regions("c", "int main(void)\n{\n    return 0;\n}\n", "0-3");   // Allman: from the line above
    regions("c", "int f(void) {\n    if (x) {\n        y();\n    }\n}\n", "0-4");
    regions("c", "void f(void) { g(); }\n", "");                   // one line
    regions("c", "void f(void)\n{\n    char *s = \"}\"; /* } */\n    c = '{';\n}\nint x;\n", "0-4");
    regions("c", "/* one\n * two\n */\nint x;\n", "0-2");
    regions("c", "/* one */\n// two\n// three\n", "");
    regions("c", "/*\n * header\n */\nvoid f() {\n  g();\n}\n", "0-2 3-5");
    // a struct at depth 0 folds like a function (accepted)
    regions("c", "struct s {\n  int a;\n};\n", "0-2");
    // a directive's braces don't count
    regions("c", "#define X {\nint f() {\n  g();\n}\n", "1-3");
}

static void test_md(void)
{
    regions("markdown", "# A\ntext\n## B\nmore\n# C\nlast\n", "0-3 2-3 4-6");
    regions("markdown", "# A\n## B\n### C\nx\n## D\ny\n", "0-6 1-3 2-3 4-6");
    // a heading inside a fenced block is no heading; a heading alone has no region
    regions("markdown", "# A\n```\n# not\n```\nx\n", "0-5");
    regions("markdown", "# A\n# B", "");
    regions("markdown", "Title\n=====\ntext\n", "");
}

// ---- The folded set and the mapping ----

static code_fold *mk(const code_range *r, int n)
{
    code_fold *f = code_fold_new();
    assert(f != NULL && code_fold_set_regions(f, r, n) == 0);
    return f;
}

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void test_mapping(void)
{
    // 0-9 holds 2-4 and 6-8
    code_range r[] = { { 0, 9 }, { 2, 4 }, { 6, 8 } };
    code_fold *f = mk(r, 3);
    CHECK(code_fold_rows(f, 12) == 12 && code_fold_row_of(f, 7) == 7 && code_fold_line_of(f, 7) == 7);
    CHECK(code_fold_set(f, 2, true) == 0 && code_fold_is_folded(f, 2));
    CHECK(code_fold_rows(f, 12) == 10);
    CHECK(code_fold_hidden(f, 3) && code_fold_hidden(f, 4) && !code_fold_hidden(f, 2) && !code_fold_hidden(f, 5));
    CHECK(code_fold_visible(f, 4) == 2 && code_fold_visible(f, 5) == 5);
    CHECK(code_fold_row_of(f, 5) == 3 && code_fold_row_of(f, 3) == 2 && code_fold_row_of(f, 11) == 9);
    CHECK(code_fold_line_of(f, 2) == 2 && code_fold_line_of(f, 3) == 5 && code_fold_line_of(f, 9) == 11);
    // a nested fold inside a folded one; unfolding the outer keeps the inner folded
    CHECK(code_fold_set(f, 6, true) == 0 && code_fold_rows(f, 12) == 8);
    CHECK(code_fold_set(f, 0, true) == 0);
    CHECK(code_fold_rows(f, 12) == 3 && code_fold_row_of(f, 11) == 2 && code_fold_line_of(f, 1) == 10 && code_fold_line_of(f, 2) == 11);
    CHECK(code_fold_set(f, 0, false) == 0);
    CHECK(code_fold_rows(f, 12) == 8 && code_fold_is_folded(f, 2) && code_fold_is_folded(f, 6));
    // a region that doesn't exist
    CHECK(code_fold_set(f, 1, true) == -1 && errno == ENOENT);
    // opening the folds that hide a line
    CHECK(code_fold_open_line(f, 7) == 1 && !code_fold_is_folded(f, 6) && code_fold_is_folded(f, 2));
    CHECK(code_fold_open_line(f, 2) == 0);
    // round trip row <-> line over every visible line
    for (int row = 0; row < code_fold_rows(f, 12); row++)
        CHECK(code_fold_row_of(f, code_fold_line_of(f, row)) == row);
    // fold all / unfold all
    CHECK(code_fold_all(f, true) == 0 && code_fold_count(f) == 3 && code_fold_rows(f, 12) == 3);
    CHECK(code_fold_all(f, false) == 0 && code_fold_rows(f, 12) == 12);
    CHECK(code_fold_region_around(f, 3, false)->start == 2 && code_fold_region_around(f, 5, false)->start == 0);
    code_fold_set(f, 2, true);
    CHECK(code_fold_region_around(f, 3, true)->start == 2 && code_fold_region_around(f, 5, true) == NULL);
    CHECK(code_fold_region_around(f, 3, false)->start == 0);
    code_fold_free(f);
}

static void test_changes(void)
{
    code_range r[] = { { 2, 6 }, { 10, 14 } };
    code_fold *f = mk(r, 2);
    code_fold_set(f, 2, true);
    code_fold_set(f, 10, true);
    // lines inserted above both: they shift
    code_fold_changed(f, 0, 1, 3);
    CHECK(!code_fold_stale(f) == false);
    code_range s[] = { { 4, 8 }, { 12, 16 } };
    CHECK(code_fold_set_regions(f, s, 2) == 0 && code_fold_is_folded(f, 4) && code_fold_is_folded(f, 12));
    // typing on a fold's first line keeps it
    code_fold_changed(f, 4, 1, 1);
    CHECK(code_fold_set_regions(f, s, 2) == 0 && code_fold_is_folded(f, 4));
    // an edit that adds a line to its first line (Enter) drops it
    code_fold_changed(f, 4, 1, 2);
    CHECK(!code_fold_is_folded(f, 4) && code_fold_is_folded(f, 13));
    // after the regions are rescanned, a fold whose region ended differently goes
    code_range t[] = { { 13, 18 } };
    CHECK(code_fold_set_regions(f, t, 1) == 0 && !code_fold_is_folded(f, 13));
    // an edit below the fold leaves it alone; one in its hidden lines drops it
    code_range u[] = { { 1, 5 }, { 8, 12 } };
    code_fold *g = mk(u, 2);
    code_fold_set(g, 1, true);
    code_fold_set(g, 8, true);
    code_fold_changed(g, 13, 1, 1);
    CHECK(code_fold_is_folded(g, 1) && code_fold_is_folded(g, 8));
    code_fold_changed(g, 3, 1, 1);
    CHECK(!code_fold_is_folded(g, 1) && code_fold_is_folded(g, 8));
    // deleting lines above shifts up
    code_fold_changed(g, 2, 3, 1);
    CHECK(code_fold_is_folded(g, 6));
    code_fold_free(g);
    code_fold_free(f);
}

int main(void)
{
    test_lua();
    test_teal();
    test_c();
    test_md();
    test_mapping();
    test_changes();
    if (failures > 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("test_code_fold: ok\n");
    return 0;
}
