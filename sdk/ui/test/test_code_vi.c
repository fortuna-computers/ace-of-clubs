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
    printf("test_code_vi: ok\n");
    return 0;
}
