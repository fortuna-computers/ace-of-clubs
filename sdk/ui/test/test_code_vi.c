// Host tests of the code editor's vi engine (sdk/ui/code/code_vi.c, 9.2.19c1).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code/code_vi.h"
#include "ui.h"

static ui_code_pos P(int l, int c)
{
    return (ui_code_pos){l, c};
}

// Host hooks: the last yank and the last ':' command.
static char yanked[256], command[256];
static bool yanked_lw;
static char *clip;   // what paste() hands over (NULL: the register)

static void on_yank(void *u, const char *t, bool lw)
{
    (void)u;
    snprintf(yanked, sizeof yanked, "%s", t);
    yanked_lw = lw;
}

static char *on_paste(void *u, bool *lw)
{
    (void)u;
    if (clip == NULL)
        return NULL;
    *lw = false;
    return strdup(clip);
}

static void on_command(void *u, const char *c)
{
    (void)u;
    snprintf(command, sizeof command, "%s", c);
}

// A skip hook for the tests (u is the buffer): inside double quotes on the line.
static bool skip_quote(void *u, ui_code_pos p)
{
    size_t len;
    const char *s = code_buf_line(u, p.line, &len);
    int quotes = 0;
    for (int i = 0; i < p.col && (size_t)i < len; i++)
        quotes += s[i] == '"';
    return quotes % 2 == 1;
}

static code_vi *mk(const char *text)
{
    static code_vi v;
    static code_buf *b;
    if (b != NULL) {
        code_vi_free(&v);
        code_buf_free(b);
    }
    b = code_buf_new();
    assert(code_buf_set(b, text, strlen(text), NULL) == 0);
    code_vi_init(&v);
    v.buf = b;
    v.page_rows = 10;
    v.yank = on_yank;
    v.paste = on_paste;
    v.command = on_command;
    yanked[0] = command[0] = '\0';
    clip = NULL;
    return &v;
}

static const struct {
    const char *name;
    int hid;
    unsigned mods;
} specials[] = {
    {"esc", 0x29, 0},    {"cr", 0x28, 0},     {"bs", 0x2A, 0},    {"del", 0x4C, 0},
    {"tab", 0x2B, 0},    {"left", 0x50, 0},   {"right", 0x4F, 0}, {"up", 0x52, 0},
    {"down", 0x51, 0},   {"home", 0x4A, 0},   {"end", 0x4D, 0},   {"pgdn", 0x4E, 0},
    {"c-r", 0x15, UI_MOD_CTRL}, {"c-d", 0x07, UI_MOD_CTRL}, {"c-u", 0x18, UI_MOD_CTRL},
    {"c-f", 0x09, UI_MOD_CTRL}, {"c-b", 0x05, UI_MOD_CTRL}, {"c-z", 0x1D, UI_MOD_CTRL},
    {"c-y", 0x1C, UI_MOD_CTRL}, {"c-tab", 0x2B, UI_MOD_CTRL},
};

// Types keys: characters as UTF-8, special keys as <name>. Returns the last
// key's result.
static int keys(code_vi *v, const char *k)
{
    int r = 1;
    while (*k) {
        if (*k == '<' && k[1] != '\0' && strchr(k, '>') != NULL && k[1] != '>') {
            const char *e = strchr(k, '>');
            size_t n = (size_t)(e - k - 1);
            size_t i;
            for (i = 0; i < sizeof specials / sizeof specials[0]; i++)
                if (strlen(specials[i].name) == n && strncmp(specials[i].name, k + 1, n) == 0)
                    break;
            if (i < sizeof specials / sizeof specials[0]) {
                r = code_vi_key(v, specials[i].hid, specials[i].mods, 0);
                k = e + 1;
                continue;
            }
        }
        unsigned char c = (unsigned char)*k;
        uint32_t ch;
        int len;
        if (c < 0x80) {
            ch = c;
            len = 1;
        } else if (c < 0xE0) {
            ch = (uint32_t)(c & 0x1F) << 6 | ((unsigned char)k[1] & 0x3F);
            len = 2;
        } else {
            ch = (uint32_t)(c & 0x0F) << 12 | (uint32_t)((unsigned char)k[1] & 0x3F) << 6
                 | ((unsigned char)k[2] & 0x3F);
            len = 3;
        }
        r = code_vi_key(v, 0, 0, ch);
        k += len;
    }
    return r;
}

static void expect_text(code_vi *v, const char *want)
{
    char *t = code_buf_text(v->buf, NULL);
    if (strcmp(t, want) != 0) {
        fprintf(stderr, "text: got \"%s\", want \"%s\"\n", t, want);
        abort();
    }
    free(t);
}

static void expect_cur(code_vi *v, int l, int c)
{
    if (v->cursor.line != l || v->cursor.col != c) {
        fprintf(stderr, "cursor: got %d:%d, want %d:%d\n", v->cursor.line, v->cursor.col, l, c);
        abort();
    }
}

// The plan's helper: text, keys, then the expected text and cursor.
static void run(const char *text, ui_code_pos at, const char *k, const char *want, int l, int c)
{
    code_vi *v = mk(text);
    v->cursor = at;
    keys(v, k);
    expect_text(v, want);
    expect_cur(v, l, c);
}

static void move(const char *text, ui_code_pos at, const char *k, int l, int c)
{
    run(text, at, k, text, l, c);
}

static void test_hjkl(void)
{
    move("hello", P(0, 0), "l", 0, 1);
    move("hello", P(0, 0), "3l", 0, 3);
    move("hello", P(0, 0), "9l", 0, 4);   // stops on the last character
    move("hello", P(0, 4), "2h", 0, 2);
    move("hello", P(0, 1), "5h", 0, 0);
    move("ab\ncd\nef", P(0, 1), "j", 1, 1);
    move("ab\ncd\nef", P(0, 1), "2j", 2, 1);
    move("ab\ncd\nef", P(2, 0), "2k", 0, 0);
    move("ab\ncd\nef", P(0, 0), "<down><right><up><left>", 0, 0);
    move("abcdef\nab\nabcdef", P(0, 4), "jj", 2, 4);   // goal column survives a short line
    move("abcdef\nab\nabcdefgh", P(0, 1), "$jj", 2, 7);   // $ keeps the end of line
    move("a\tb\nabcdefgh", P(0, 2), "j", 1, 4);   // goal in cells: the tab is 3 wide
}

static void test_words(void)
{
    move("foo bar baz", P(0, 0), "w", 0, 4);
    move("foo bar baz", P(0, 0), "2w", 0, 8);
    move("foo.bar baz", P(0, 0), "w", 0, 3);   // punctuation is its own word
    move("foo.bar baz", P(0, 0), "W", 0, 8);
    move("foo\n  bar", P(0, 0), "w", 1, 2);   // across the line end
    move("foo\n\nbar", P(0, 0), "w", 1, 0);   // an empty line is a word
    move("foo bar", P(0, 4), "w", 0, 6);   // last word: to the last character
    move("foo bar baz", P(0, 9), "b", 0, 8);
    move("foo bar baz", P(0, 8), "2b", 0, 0);
    move("foo\n  bar", P(1, 2), "b", 0, 0);
    move("foo.bar baz", P(0, 8), "B", 0, 0);
    move("foo bar", P(0, 0), "e", 0, 2);
    move("foo bar", P(0, 2), "e", 0, 6);   // at a word's end: the next word's end
    move("foo.bar x", P(0, 0), "E", 0, 6);
    move("foo bar", P(0, 0), "3e", 0, 6);
}

static void test_line_moves(void)
{
    move("  foo bar", P(0, 5), "0", 0, 0);
    move("  foo bar", P(0, 0), "^", 0, 2);
    move("  foo bar", P(0, 0), "$", 0, 8);
    move("ab\ncdef\ngh", P(0, 0), "2$", 1, 3);
    move("a\nb\n  c\nd", P(0, 0), "G", 3, 0);
    move("a\nb\n  c\nd", P(0, 0), "3G", 2, 2);
    move("a\nb\n  c\nd", P(3, 0), "gg", 0, 0);
    move("a\nb\n  c\nd", P(3, 0), "2gg", 1, 0);
    move("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl", P(0, 0), "<c-d>", 5, 0);   // half of 10 rows
    move("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl", P(11, 0), "<c-u>", 6, 0);
    move("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl", P(0, 0), "<c-f>", 8, 0);   // 10 - 2
    move("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl", P(11, 0), "<c-b>", 3, 0);
    move("a\nb\nc", P(0, 0), "<cr>", 1, 0);
    move("a\n  b\nc", P(2, 0), "-", 1, 2);
}

static void test_delete(void)
{
    run("foo bar baz", P(0, 0), "dw", "bar baz", 0, 0);
    run("foo bar baz", P(0, 0), "d2w", "baz", 0, 0);
    run("foo bar baz", P(0, 0), "2dw", "baz", 0, 0);
    run("foo bar\nbaz", P(0, 4), "dw", "foo \nbaz", 0, 3);   // last word: no join
    run("foo\nbar", P(0, 0), "2dw", "", 0, 0);
    run("foo bar", P(0, 0), "de", " bar", 0, 0);
    run("foo bar", P(0, 4), "db", "bar", 0, 0);
    run("foo bar", P(0, 4), "d$", "foo ", 0, 3);
    run("foo bar", P(0, 4), "D", "foo ", 0, 3);
    run("foo bar", P(0, 4), "d0", "bar", 0, 0);
    run("a\nb\nc", P(1, 0), "dd", "a\nc", 1, 0);
    run("a\nb\nc", P(2, 0), "dd", "a\nb", 1, 0);   // the last line
    run("a\nb\nc", P(1, 0), "3dd", "a", 0, 0);     // past the end: what exists
    run("a", P(0, 0), "dd", "", 0, 0);
    run("a\nb\nc\nd", P(1, 0), "dj", "a\nd", 1, 0);
    run("a\nb\nc\nd", P(2, 0), "dk", "a\nd", 1, 0);
    run("a\nb\nc\nd", P(1, 0), "dG", "a", 0, 0);
    run("a\nb\nc\nd", P(1, 0), "dgg", "c\nd", 0, 0);
    run("a\nb", P(1, 0), "dj", "a\nb", 1, 0);   // fails at the last line
    run("hello", P(0, 1), "x", "hllo", 0, 1);
    run("hello", P(0, 3), "5x", "hel", 0, 2);   // count past the line end
    run("hello", P(0, 4), "x", "hell", 0, 3);
    run("", P(0, 0), "x", "", 0, 0);
    run("hello", P(0, 3), "2X", "hlo", 0, 1);
    run("hello", P(0, 0), "X", "hello", 0, 0);
    run("héllo", P(0, 0), "lx", "hllo", 0, 1);   // multibyte
    run("héllo", P(0, 1), "lx", "hélo", 0, 3);
    code_vi *v = mk("foo bar");
    keys(v, "dw");
    assert(strcmp(yanked, "foo ") == 0 && !yanked_lw);
    keys(v, "dd");
    assert(strcmp(yanked, "bar\n") == 0 && yanked_lw);
}

static void test_change(void)
{
    run("foo bar", P(0, 0), "cwxy<esc>", "xy bar", 0, 1);   // cw is ce
    run("foo bar", P(0, 2), "cwX<esc>", "foX bar", 0, 2);   // on a word's end: one character
    run("foo  bar", P(0, 3), "cwX<esc>", "fooXbar", 0, 3);  // on blanks: as dw
    run("foo bar", P(0, 0), "c2wX<esc>", "X", 0, 0);
    run("foo bar", P(0, 4), "CX<esc>", "foo X", 0, 4);
    run("  foo\nbar", P(0, 3), "ccX<esc>", "  X\nbar", 0, 2);   // keeps the indent
    run("  foo\nbar", P(0, 3), "SX<esc>", "  X\nbar", 0, 2);
    run("foo", P(0, 1), "sX<esc>", "fXo", 0, 1);
    run("foo", P(0, 1), "3sX<esc>", "fX", 0, 1);
    run("", P(0, 0), "sX<esc>", "X", 0, 0);
}

static void test_insert(void)
{
    run("foo", P(0, 1), "iXY<esc>", "fXYoo", 0, 2);
    run("foo", P(0, 1), "aX<esc>", "foXo", 0, 2);
    run("  foo", P(0, 4), "IX<esc>", "  Xfoo", 0, 2);
    run("foo", P(0, 0), "AX<esc>", "fooX", 0, 3);
    run("", P(0, 0), "aX<esc>", "X", 0, 0);
    run("  foo", P(0, 0), "obar<esc>", "  foo\n  bar", 1, 4);   // copies the indent
    run("  foo", P(0, 0), "Obar<esc>", "  bar\n  foo", 0, 4);
    run("foo", P(0, 3), "a<bs><bs>X<esc>", "fX", 0, 1);
    run("ab\ncd", P(1, 0), "i<bs><esc>", "abcd", 0, 1);   // Backspace joins lines
    run("  ab", P(0, 3), "a<cr>X<esc>", "  ab\n  X", 1, 2);   // Enter keeps the indent
    run("ab", P(0, 0), "i<tab><esc>", "    ab", 0, 3);
    code_vi *v = mk("ab");
    v->spaces = false;
    keys(v, "i<tab><esc>");
    expect_text(v, "\tab");
    v = mk("ab");
    assert(keys(v, "i") == 1 && v->mode == CODE_VI_INSERT);
    assert(keys(v, "<left>") == 0 && keys(v, "<home>") == 0 && keys(v, "<pgdn>") == 0);   // the host's
    assert(keys(v, "<c-tab>") == 0);
    keys(v, "<esc>");
    assert(v->mode == CODE_VI_NORMAL);
}

static void test_put(void)
{
    run("a\nb", P(0, 0), "yyp", "a\na\nb", 1, 0);
    run("a\nb", P(1, 0), "yyP", "a\nb\nb", 1, 0);
    run("a\nb", P(0, 0), "yy2p", "a\na\na\nb", 1, 0);
    run("  a\nb", P(1, 0), "kyyjp", "  a\nb\n  a", 2, 2);
    run("foo bar", P(0, 0), "ywP", "foo foo bar", 0, 3);
    run("foo bar", P(0, 0), "yw$p", "foo barfoo ", 0, 10);
    run("foo bar", P(0, 0), "dwp", "bfoo ar", 0, 4);
    run("ab", P(0, 0), "xp", "ba", 0, 1);
    run("ab\ncd", P(0, 0), "vjyGp", "ab\ncab\ncd", 1, 1);   // multi-line charwise: cursor at the start
    code_vi *v = mk("ab");
    clip = "XY";   // the host's clipboard wins
    keys(v, "yyp");
    expect_text(v, "aXYb");
    expect_cur(v, 0, 2);
    v = mk("ab");
    keys(v, "p");
    assert(strcmp(v->message, "Nothing to put") == 0);
}

static void test_join(void)
{
    run("foo\n   bar", P(0, 0), "J", "foo bar", 0, 3);
    run("foo\nbar\nbaz", P(0, 0), "3J", "foo bar baz", 0, 7);
    run("foo \nbar", P(0, 0), "J", "foo bar", 0, 4);
    run("foo\n   ", P(0, 0), "J", "foo", 0, 2);
    run("foo\n)", P(0, 0), "J", "foo)", 0, 3);
    run("foo", P(0, 0), "J", "foo", 0, 0);
}

static void test_r(void)
{
    run("abcd", P(0, 1), "rx", "axcd", 0, 1);
    run("abcd", P(0, 1), "3rx", "axxx", 0, 3);
    run("abcd", P(0, 1), "4rx", "abcd", 0, 1);   // not enough characters: nothing
    run("abcd", P(0, 1), "ré", "aécd", 0, 1);
    run("abcd", P(0, 0), "2ré", "éécd", 0, 2);
    run("aéb", P(0, 1), "rx", "axb", 0, 1);
    run("abcd", P(0, 1), "r<cr>", "a\ncd", 1, 0);
    run("abcd", P(0, 1), "r<esc>", "abcd", 0, 1);
}

static void test_shift(void)
{
    run("foo\nbar", P(0, 0), ">>", "    foo\nbar", 0, 4);
    run("foo\nbar", P(0, 0), "2>>", "    foo\n    bar", 0, 4);
    run("foo\n\nbar", P(0, 0), ">G", "    foo\n\n    bar", 0, 4);   // empty lines stay empty
    run("      foo", P(0, 0), "<<", "  foo", 0, 2);
    run("  foo", P(0, 0), "<<", "foo", 0, 0);
    code_vi *v = mk("foo\n  bar");
    v->spaces = false;
    keys(v, ">j");
    expect_text(v, "\tfoo\n\t  bar");
    keys(v, ">>");
    expect_text(v, "\t\tfoo\n\t  bar");
    keys(v, "j<<");
    expect_text(v, "\t\tfoo\n  bar");
}

static void test_visual(void)
{
    code_vi *v = mk("abc\ndef");
    keys(v, "vj");
    assert(v->mode == CODE_VI_VISUAL);
    assert(v->anchor.line == 0 && v->anchor.col == 0);
    expect_cur(v, 1, 0);
    keys(v, "d");
    expect_text(v, "ef");
    assert(v->mode == CODE_VI_NORMAL);
    run("abc\ndef\nghi", P(0, 1), "vjld", "a\nghi", 0, 0);
    run("abc\ndef\nghi", P(1, 1), "Vd", "abc\nghi", 1, 0);
    run("abc\ndef\nghi", P(0, 1), "Vj>", "    abc\n    def\nghi", 0, 4);
    run("abc def", P(0, 0), "vey$p", "abc defabc", 0, 9);
    run("abcdef", P(0, 4), "vhhx", "abf", 0, 2);
    run("abcdef", P(0, 1), "vllohd", "ef", 0, 0);   // o swaps the ends
    run("abcdef", P(0, 1), "vlcX<esc>", "aXdef", 0, 1);
    run("abcdef", P(0, 0), "vl/e<cr>d", "f", 0, 0);   // '/' extends the selection
    v = mk("abc");
    keys(v, "vl<esc>");
    assert(v->mode == CODE_VI_NORMAL);
    expect_cur(v, 0, 1);
    keys(v, "vV");
    assert(v->mode == CODE_VI_VISUAL_LINE);
    keys(v, "V");
    assert(v->mode == CODE_VI_NORMAL);
}

static void test_replace_mode(void)
{
    run("abcd", P(0, 1), "Rxy<esc>", "axyd", 0, 2);
    run("ab", P(0, 1), "Rxyz<esc>", "axyz", 0, 3);   // past the end it appends
    run("abcd", P(0, 1), "Rxyz<bs><bs><esc>", "axcd", 0, 1);   // Backspace restores
    run("ab", P(0, 1), "Rxyz<bs><bs><bs><esc>", "ab", 0, 0);
    run("abcd", P(0, 2), "R<bs>x<esc>", "axcd", 0, 1);   // before the session: only moves
    code_vi *v = mk("abcd");
    v->cursor = P(0, 1);
    keys(v, "Rxyz<esc>");
    expect_text(v, "axyz");
    keys(v, "u");
    expect_text(v, "abcd");   // one undo step for the whole session
}

static void test_undo(void)
{
    code_vi *v = mk("foo");
    keys(v, "iab cd ef<esc>");
    expect_text(v, "ab cd effoo");
    keys(v, "u");
    expect_text(v, "foo");   // the whole session
    expect_cur(v, 0, 0);
    keys(v, "<c-r>");
    expect_text(v, "ab cd effoo");
    keys(v, "0xxu");
    expect_text(v, "b cd effoo");   // each command is one step
    keys(v, "<c-z>");
    expect_text(v, "ab cd effoo");
    keys(v, "<c-y>");
    expect_text(v, "b cd effoo");
    v = mk("a\nb\nc");
    keys(v, "dd2u");
    expect_text(v, "a\nb\nc");
    assert(strcmp(v->message, "") == 0);
    keys(v, "u");
    assert(strcmp(v->message, "Already at oldest change") == 0);
    keys(v, "<c-r><c-r>");
    assert(strcmp(v->message, "Already at newest change") == 0);
    v = mk("ab");
    keys(v, "ixy<c-z>");   // Ctrl+Z in insert mode
    expect_text(v, "ab");
    assert(v->mode == CODE_VI_INSERT);
    keys(v, "q<esc>u");
    expect_text(v, "ab");
    v = mk("foo bar");
    keys(v, "cwxyz<esc>u");
    expect_text(v, "foo bar");   // c and its typing: one step
    assert(v->changed);
}

static void test_search(void)
{
    code_vi *v = mk("foo bar\nbaz foo\nfoo");
    keys(v, "/foo<cr>");
    expect_cur(v, 1, 4);
    assert(v->mode == CODE_VI_NORMAL && v->cmdline[0] == '\0');
    keys(v, "n");
    expect_cur(v, 2, 0);
    keys(v, "n");
    expect_cur(v, 0, 0);
    assert(strcmp(v->message, "search hit BOTTOM, continuing at TOP") == 0);
    keys(v, "N");
    expect_cur(v, 2, 0);
    assert(strcmp(v->message, "search hit TOP, continuing at BOTTOM") == 0);
    keys(v, "N");
    expect_cur(v, 1, 4);
    assert(v->message[0] == '\0');
    keys(v, "?bar<cr>");
    expect_cur(v, 0, 4);
    keys(v, "n");   // n keeps ? backward
    expect_cur(v, 0, 4);
    assert(strstr(v->message, "search hit TOP") != NULL);
    keys(v, "gg2/foo<cr>");
    expect_cur(v, 2, 0);
    keys(v, "/nope<cr>");
    expect_cur(v, 2, 0);
    assert(strcmp(v->message, "Pattern not found: nope") == 0);
    keys(v, "gg/<cr>");   // empty: the last pattern
    assert(strcmp(v->message, "Pattern not found: nope") == 0);
    run("foo bar baz", P(0, 0), "d/baz<cr>", "baz", 0, 0);
    v = mk("x");
    keys(v, "n");
    assert(strcmp(v->message, "No previous search pattern") == 0);
    move("a\n\nb", P(0, 0), "/^$<cr>", 1, 0);   // an empty line (review §6.4)
    move("a\n\nb", P(2, 0), "?^$<cr>", 1, 0);
    // counts multiplied past 32 bits are capped, not wrapped (review §6.5)
    run("a\nb\nc", P(0, 0), "99999d99999d", "", 0, 0);
}

static void test_cmdline(void)
{
    code_vi *v = mk("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\n  l\nm");
    keys(v, ":12<cr>");
    expect_cur(v, 11, 2);
    keys(v, ":1<cr>:$<cr>");
    expect_cur(v, 12, 0);
    keys(v, ":99<cr>");
    expect_cur(v, 12, 0);
    keys(v, ":w<cr>");
    assert(strcmp(command, "w") == 0);
    keys(v, ":wq");
    assert(v->mode == CODE_VI_CMDLINE && strcmp(v->cmdline, ":wq") == 0 && v->cmd_cursor == 3);
    keys(v, "<left><left>x");   // edits at the cursor
    assert(strcmp(v->cmdline, ":xwq") == 0 && v->cmd_cursor == 2);
    keys(v, "<bs>");
    assert(strcmp(v->cmdline, ":wq") == 0 && v->cmd_cursor == 1);
    keys(v, "<end><bs><bs>");
    assert(v->mode == CODE_VI_CMDLINE && strcmp(v->cmdline, ":") == 0);
    keys(v, "<bs>");   // Backspace on an empty line leaves it
    assert(v->mode == CODE_VI_NORMAL && v->cmdline[0] == '\0');
    command[0] = '\0';
    keys(v, ":q<esc>");
    assert(v->mode == CODE_VI_NORMAL && command[0] == '\0');
    keys(v, ":é<cr>");
    assert(strcmp(command, "é") == 0);
}

static void test_modes_and_keys(void)
{
    code_vi *v = mk("abc");
    assert(keys(v, "<esc>") == 1);   // consumed, no bell
    assert(v->mode == CODE_VI_NORMAL);
    keys(v, "2d");
    assert(v->mode == CODE_VI_PENDING);
    keys(v, "<esc>");
    assert(v->mode == CODE_VI_NORMAL);
    keys(v, "dq");   // an operator and no motion: cancelled
    expect_text(v, "abc");
    assert(v->mode == CODE_VI_NORMAL);
    assert(keys(v, "<c-tab>") == 0);
    assert(code_vi_key(v, 0x3C, 0, 0) == 0);   // F3: the host's
    assert(keys(v, "l") == 1 && !v->changed);
    keys(v, "x");
    assert(v->changed);
    // The host moves the cursor between keys: the engine clamps it.
    v->cursor = P(0, 9);
    keys(v, "x");
    expect_text(v, "a");
    expect_cur(v, 0, 0);
}

static void test_find(void)
{
    move("a,b,c,d", P(0, 0), "f,", 0, 1);
    move("a,b,c,d", P(0, 0), "2f,", 0, 3);
    move("a,b,c,d", P(0, 0), "9f,", 0, 0);   // no such occurrence: stays
    move("a,b,c,d", P(0, 0), "t,", 0, 0);   // next to the cursor: stays
    move("ab,c", P(0, 0), "t,", 0, 1);
    move("a,b,c,d", P(0, 6), "F,", 0, 5);
    move("a,b,c,d", P(0, 6), "2F,", 0, 3);
    move("ab,cd", P(0, 4), "T,", 0, 3);
    move("a,b,c,d", P(0, 0), "f,;", 0, 3);
    move("a,b,c,d", P(0, 0), "f,;,", 0, 1);
    move("a,b,c,d", P(0, 0), "f,2;", 0, 5);
    move("a,b,c,d", P(0, 0), "t,;", 0, 2);   // ; after t skips the match next to the cursor
    move("a,b,c,d", P(0, 0), "t,;;", 0, 4);
    move("a,b,c,d", P(0, 0), "t,;,", 0, 2);   // , is T: the match next to the cursor is skipped, none before
    move("aéb,c", P(0, 0), "fb", 0, 3);
    move("aéb,c", P(0, 0), "fé", 0, 1);
    move("a b", P(0, 0), "fz", 0, 0);
    run("f(a, b)", P(0, 0), "dt)", ")", 0, 0);
    run("f(a, b)", P(0, 0), "df)", "", 0, 0);
    run("f(a, b)", P(0, 6), "dF(", "f)", 0, 1);
    run("f(a, b)", P(0, 6), "dT(", "f()", 0, 2);
    run("a,b,c", P(0, 0), "d2f,", "c", 0, 0);
    run("ab", P(0, 0), "dtb", "b", 0, 0);   // vim: t stays put and the cursor's character goes
}

static void test_percent(void)
{
    move("(a(b)c)", P(0, 0), "%", 0, 6);
    move("(a(b)c)", P(0, 6), "%", 0, 0);
    move("(a(b)c)", P(0, 2), "%", 0, 4);
    move("(a(b)c)", P(0, 1), "%", 0, 4);   // not on a bracket: the next one on the line
    move("ab", P(0, 0), "%", 0, 0);   // none
    move("(a", P(0, 0), "%", 0, 0);   // no match
    move("{\n  x[1]\n}", P(0, 0), "%", 2, 0);
    move("{\n  x[1]\n}", P(1, 2), "%", 1, 5);
    run("(abc)", P(0, 0), "d%", "", 0, 0);
    run("(abc)", P(0, 4), "d%", "", 0, 0);
    run("f(a) g", P(0, 1), "d%", "f g", 0, 1);
    run("x(a)y", P(0, 0), "d%", "y", 0, 0);
    run("a(b)c", P(0, 0), "c%x<esc>", "xc", 0, 0);
    code_vi *v = mk("(\")\")");   // the ')' inside the quotes is skipped
    v->skip = skip_quote;
    v->skip_user = v->buf;
    v->cursor = P(0, 0);
    keys(v, "%");
    expect_cur(v, 0, 4);
}

static void test_textobj(void)
{
    run("foo bar baz", P(0, 4), "diw", "foo  baz", 0, 4);
    run("foo bar baz", P(0, 4), "daw", "foo baz", 0, 4);
    run("foo bar baz", P(0, 5), "ciwXY<esc>", "foo XY baz", 0, 5);
    run("foo   bar", P(0, 4), "diw", "foobar", 0, 3);   // on blanks: the blanks
    run("foo   bar", P(0, 4), "daw", "foo", 0, 2);   // blanks and the word after
    run("foo bar", P(0, 5), "daw", "foo", 0, 2);   // no blank after: the blank before
    run("foo bar", P(0, 0), "daw", "bar", 0, 0);
    run("foo bar baz", P(0, 0), "d2aw", "baz", 0, 0);
    run("foo bar baz", P(0, 0), "d2iw", "bar baz", 0, 0);
    run("foo.bar baz", P(0, 0), "diw", ".bar baz", 0, 0);
    run("foo.bar baz", P(0, 0), "diW", " baz", 0, 0);
    run("foo.bar baz", P(0, 0), "daW", "baz", 0, 0);
    run("foo bar", P(0, 4), "yiwP", "foo barbar", 0, 6);
    run("f(a, (b), c)", P(0, 3), "di(", "f()", 0, 2);
    run("f(a, (b), c)", P(0, 3), "da(", "f", 0, 0);
    run("f(a, (b), c)", P(0, 7), "di(", "f(a, (), c)", 0, 6);
    run("f(a, (b), c)", P(0, 7), "2di(", "f()", 0, 2);
    run("f(a, (b), c)", P(0, 1), "dib", "f()", 0, 2);   // on the opener
    run("f(a, (b), c)", P(0, 11), "dab", "f", 0, 0);   // on the closer
    run("f()", P(0, 1), "ci(x<esc>", "f(x)", 0, 2);   // empty: nothing deleted, insert mode
    run("f()", P(0, 1), "di(", "f()", 0, 1);
    run("a[1] b", P(0, 2), "di[", "a[] b", 0, 2);
    run("a<1> b", P(0, 2), "da<", "a b", 0, 1);
    run("if (x) {\n  a;\n  b;\n}", P(1, 2), "di{", "if (x) {\n}", 1, 0);
    run("if (x) {\n  a;\n  b;\n}", P(1, 2), "diB", "if (x) {\n}", 1, 0);
    run("if (x) {\n  a;\n  b;\n}", P(1, 2), "ci{z<esc>", "if (x) {\nz\n}", 1, 0);
    run("if (x) {\n  a;\n}", P(1, 2), "da{", "if (x) ", 0, 6);
    run("{\n  a;\n}\nz", P(1, 2), "da{", "z", 0, 0);   // from the indent to a line end: linewise
    run("{ {a} {b} }", P(0, 3), "da{", "{  {b} }", 0, 2);   // the pair under the cursor
    run("{ {a} {b} }", P(0, 3), "2da{", "", 0, 0);
    run("f(a)", P(0, 3), "yi(P", "f(aa)", 0, 2);
    run("x = \"a b\" + c", P(0, 5), "di\"", "x = \"\" + c", 0, 5);
    run("x = \"a b\" + c", P(0, 5), "da\"", "x = + c", 0, 4);
    run("x = \"a b\"", P(0, 5), "da\"", "x =", 0, 2);   // no blank after: the one before
    run("x = \"a b\" + c", P(0, 0), "ci\"z<esc>", "x = \"z\" + c", 0, 5);   // before the pair: the next pair
    run("x = \"a b\" + c", P(0, 9), "di\"", "x = \"a b\" + c", 0, 9);   // after the last pair: nothing
    run("\"a\" \"b\"", P(0, 5), "di\"", "\"a\" \"\"", 0, 5);
    run("\"a\\\"b\" c", P(0, 1), "di\"", "\"\" c", 0, 1);   // an escaped quote does not end it
    run("say 'hi'", P(0, 5), "di'", "say ''", 0, 5);
    run("say `hi`", P(0, 5), "da`", "say", 0, 2);
    run("a\n\"x\"", P(0, 0), "di\"", "a\n\"x\"", 0, 0);   // quotes: the current line only
    code_vi *v = mk("f(\"(\", x)");   // the '(' inside the quotes is skipped
    v->skip = skip_quote;
    v->skip_user = v->buf;
    v->cursor = P(0, 7);
    keys(v, "di(");
    expect_text(v, "f()");
    run("x = \"a b\"", P(0, 5), "vi\"d", "x = \"\"", 0, 5);   // visual
    run("f(a, b)", P(0, 3), "vi(d", "f()", 0, 2);
    run("foo bar", P(0, 4), "vawd", "foo", 0, 2);
    run("foo bar baz", P(0, 0), "viwy$p", "foo bar bazfoo", 0, 13);
}

static void test_repeat(void)
{
    run("a b c d e", P(0, 0), "dw..", "d e", 0, 0);
    run("a b c d e f g", P(0, 0), "dw3.", "e f g", 0, 0);
    run("a b c d e f g", P(0, 0), "d2w.", "e f g", 0, 0);
    run("a b c d e f g h i j", P(0, 0), "d2w3.", "f g h i j", 0, 0);
    run("a b c d e f g h i j", P(0, 0), "d2w3..", "i j", 0, 0);   // the new count sticks
    run("foo bar", P(0, 0), "ciwxy<esc>w.", "xy xy", 0, 4);
    run("a\nb\nc", P(0, 0), "A;<esc>j.", "a;\nb;\nc", 1, 1);
    run("a\nb\nc\nd", P(0, 0), "A;<esc>j.j.", "a;\nb;\nc;\nd", 2, 1);
    run("a\nb\nc", P(0, 0), "I> <esc>j.", "> a\n> b\nc", 1, 1);
    run("a\nb", P(0, 0), "ox<esc>.", "a\nx\nx\nb", 2, 0);
    run("a\nb", P(0, 0), "Ox<esc>j.", "x\nx\na\nb", 1, 0);
    run("ab", P(0, 0), "ix<esc>.", "xxab", 0, 0);
    run("ab", P(0, 0), "ax<esc>.", "axxb", 0, 2);
    run("abcdef", P(0, 0), "Rxy<esc>l.", "xyxyef", 0, 3);   // R repeats its typed text
    run("a\n  b", P(0, 0), "A<cr>x<esc>.", "a\nx\nx\n  b", 2, 0);
    run("a\n\t b", P(1, 2), "A<cr>x<esc>.", "a\n\t b\n\t x\n\t x", 3, 2);   // Enter keeps the indent on replay
    run("abc def", P(0, 0), "x.", "c def", 0, 0);
    run("abcdef", P(0, 0), "2x.", "ef", 0, 0);
    run("abcdef", P(0, 0), "2x3.", "f", 0, 0);
    run("abcdef", P(0, 5), "X.", "abcf", 0, 3);
    run("a b\nc d", P(0, 0), "D+.", "\n", 1, 0);
    run("a b\nc d", P(0, 0), "wCx<esc>j0w.", "a x\nc x", 1, 2);
    run("a\nb\nc\nd", P(0, 0), "dd.", "c\nd", 0, 0);
    run("a\nb\nc\nd\ne", P(0, 0), "2dd.", "e", 0, 0);
    run("a\nb\nc\nd\ne", P(0, 0), "2dd1.", "d\ne", 0, 0);
    run("a\nb\nc", P(0, 0), "ccx<esc>j.", "x\nx\nc", 1, 0);
    run("a\nb\nc", P(0, 0), ">>j.", "    a\n    b\nc", 1, 4);
    run("a\nb\nc", P(0, 0), ">>.", "        a\nb\nc", 0, 8);
    run("a\nb\nc", P(0, 0), ">j.", "        a\n        b\nc", 0, 8);
    run("a\nb", P(0, 0), "J.", "a b", 0, 1);   // the second J finds no next line
    run("a\nb\nc\nd", P(0, 0), "J.", "a b c\nd", 0, 3);
    run("ab\ncd", P(0, 0), "xp", "ba\ncd", 0, 1);
    run("abc", P(0, 0), "yl3p.", "aaaaaaabc", 0, 6);   // . repeats p with its count
    run("abcdef", P(0, 0), "rx.", "xbcdef", 0, 0);
    run("abcdef", P(0, 0), "rxl.", "xxcdef", 0, 1);
    run("abcdef", P(0, 0), "2rxll.", "xxcxxf", 0, 4);
    run("abcdef", P(0, 0), "3rxl4.", "xxxdef", 0, 3);   // 4 characters do not fit from column 3: nothing
    run("a,b,c,d", P(0, 0), "df,.", "c,d", 0, 0);   // find motions repeat with their character
    run("a,b,c,d", P(0, 0), "dt,.", ",c,d", 0, 0);
    run("a(b) c(d)", P(0, 2), "ci(x<esc>f(l.", "a(x) c(x)", 0, 7);   // text objects repeat
    run("a b c d e", P(0, 0), "dwu.", "b c d e", 0, 0);   // . after u repeats the change, not the undo
    run("a b c d e", P(0, 0), "dwdwu.", "c d e", 0, 0);
    run("ab", P(0, 0), "yl.", "ab", 0, 0);   // a yank is no change: nothing to repeat
    run("a b c d e", P(0, 0), "dw.u", "b c d e", 0, 0);   // a repeat is one undo step
    run("a\nb\nc", P(0, 0), "A;<esc>j.u", "a;\nb\nc", 1, 0);
    run("a b", P(0, 0), ".", "a b", 0, 0);   // nothing yet
    run("a\nb\nc\nd\ne", P(0, 0), "Vjd.", "e", 0, 0);   // visual: the same size from the cursor
    run("a\nb\nc\nd\ne\nf", P(0, 0), "Vjd..", "", 0, 0);
    run("abcdef", P(0, 0), "vld.", "ef", 0, 0);
    run("abcdefgh", P(0, 1), "vlld.", "ah", 0, 1);
    run("ab\ncd\nef", P(0, 1), "vjd.", "", 0, 0);   // two lines: ends on the same character count
    run("a\nb\nc\nd", P(0, 0), "Vj>jj.", "    a\n    b\n    c\n    d", 2, 4);
    run("ab\nab", P(0, 0), "vlcx<esc>j0.", "x\nx", 1, 0);
}

static void test_regex(void)
{
    move("a fooo b", P(0, 0), "/fo+<cr>", 0, 2);
    move("xx b a", P(0, 0), "/a|b<cr>", 0, 3);
    move("this is", P(0, 0), "/\\<is\\><cr>", 0, 5);
    move("this is", P(0, 1), "/\\<is\\><cr>", 0, 5);   // not in the middle of "this"
    move("ax\nbx\nx", P(0, 0), "/^x<cr>", 2, 0);
    move("x ax\nx", P(0, 1), "/^x<cr>", 1, 0);
    move("xa\nbx", P(0, 0), "/x$<cr>", 1, 1);
    move("a éb é.", P(0, 0), "/é.<cr>", 0, 2);
    code_vi *v = mk("abc");
    keys(v, "/(<cr>");
    assert(strncmp(v->message, "Invalid pattern", 15) == 0);
    expect_cur(v, 0, 0);
    v = mk("ab\nab\nab");
    v->cursor = P(1, 0);
    keys(v, "?ab<cr>");
    expect_cur(v, 0, 0);
    keys(v, "?ab<cr>");
    expect_cur(v, 2, 0);
    assert(strstr(v->message, "search hit TOP") != NULL);
    keys(v, "n");
    expect_cur(v, 1, 0);
    keys(v, "NN");
    expect_cur(v, 0, 0);
    assert(strstr(v->message, "search hit BOTTOM") != NULL);
    v = mk("foo foobar foo\nxfoo foo");
    keys(v, "*");
    expect_cur(v, 0, 11);
    keys(v, "*");
    expect_cur(v, 1, 5);
    keys(v, "#");
    expect_cur(v, 0, 11);
    keys(v, "#");
    expect_cur(v, 0, 0);
    keys(v, "w");
    keys(v, "*");   // foobar: alone
    expect_cur(v, 0, 4);
    assert(strstr(v->message, "search hit BOTTOM") != NULL);
    v = mk("  +  ");
    keys(v, "*");
    assert(strcmp(v->message, "No string under cursor") == 0);
    run("foo b foo", P(0, 0), "d*", "foo", 0, 0);
}

static void test_substitute(void)
{
    run("aaa a\nabab", P(0, 0), ":s/a/b/<cr>", "baa a\nabab", 0, 0);
    run("aaa a\nabab", P(0, 0), ":s/a/b/g<cr>", "bbb b\nabab", 0, 0);
    run("Aaa a", P(0, 0), ":s/a/b/gi<cr>", "bbb b", 0, 0);
    run("Aaa a", P(0, 0), ":s/a/b/g<cr>", "Abb b", 0, 0);
    run("k=1\n  n=2 z", P(0, 0), ":%s/([a-z]+)=/\\1 = /g<cr>", "k = 1\n  n = 2 z", 1, 2);
    run("k=1", P(0, 0), ":s/[a-z]=/<&&>/<cr>", "<k=k=>1", 0, 0);
    run("a&b", P(0, 0), ":s/&/\\&\\\\/<cr>", "a&\\b", 0, 0);
    run("a/b", P(0, 0), ":s#a/b#c/d#<cr>", "c/d", 0, 0);
    run("a/b", P(0, 0), ":s/a\\/b/x\\/y/<cr>", "x/y", 0, 0);
    run("hello", P(0, 0), ":s/l+//<cr>", "heo", 0, 0);
    run("é x é", P(0, 0), ":s/é/e/g<cr>", "e x e", 0, 0);
    run("aa aa", P(0, 0), ":s/\\<a/X/g<cr>", "Xa Xa", 0, 0);
    code_vi *v = mk("abc abc\nabc");
    keys(v, ":s/x/y/<cr>");
    assert(strcmp(v->message, "Pattern not found: x") == 0);
    keys(v, "/b<cr>:s//Z/<cr>");   // empty: the last pattern
    expect_text(v, "aZc abc\nabc");
    assert(strcmp(v->message, "1 substitution on 1 line") == 0);
    keys(v, ":%s/b/Y/g<cr>");
    assert(strcmp(v->message, "2 substitutions on 2 lines") == 0);
    expect_text(v, "aZc aYc\naYc");
    expect_cur(v, 1, 0);
    keys(v, "u");   // one undo step for the whole :%s
    expect_text(v, "aZc abc\nabc");
    keys(v, ":s/(/x/<cr>");
    assert(strncmp(v->message, "Invalid pattern", 15) == 0);
    keys(v, ":s/a/b/q<cr>");
    assert(strncmp(v->message, "Trailing characters", 19) == 0);
    command[0] = '\0';
    keys(v, ":set x<cr>");   // not a :s: the host gets it
    assert(strcmp(command, "set x") == 0);
    v = mk("a a a");
    keys(v, ":s/a/b/<cr>.");   // . does not repeat :s
    expect_text(v, "b a a");
    run("x\nx", P(0, 0), ":s/x/y/<cr>jn", "y\nx", 1, 0);   // n finds the :s pattern
    // an empty match at the end of a line (an empty line): ^ and $ (review §6.4)
    v = mk("a\n\nb");
    keys(v, ":%s/^/# /<cr>");
    expect_text(v, "# a\n# \n# b");
    v = mk("ab\n");
    keys(v, ":%s/$/;/g<cr>");
    expect_text(v, "ab;\n;");
}

int main(void)
{
    test_hjkl();
    test_words();
    test_line_moves();
    test_delete();
    test_change();
    test_insert();
    test_put();
    test_join();
    test_r();
    test_shift();
    test_visual();
    test_replace_mode();
    test_undo();
    test_search();
    test_cmdline();
    test_modes_and_keys();
    test_find();
    test_percent();
    test_textobj();
    test_repeat();
    test_regex();
    test_substitute();
    printf("test_code_vi: ok\n");
    return 0;
}
