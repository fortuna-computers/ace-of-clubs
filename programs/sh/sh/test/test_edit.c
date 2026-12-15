// Host unit tests for sh's line editor and Tab completion. Run with
// `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sh_complete.h"
#include "sh_edit.h"

static char screen[8192];
static size_t screen_len;

static void out(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    memcpy(screen + screen_len, text, len);
    screen_len += len;
    screen[screen_len] = '\0';
}

static void clear_screen_log(void)
{
    screen_len = 0;
    screen[0] = '\0';
}

static sh_edit_t ed;

static sh_edit_result_t type(const char *keys)
{
    sh_edit_result_t r = EDIT_MORE;
    for (; *keys != '\0'; keys++)
        r = sh_edit_key(&ed, (unsigned char)*keys);
    return r;
}

static void fresh(void)
{
    sh_edit_init(&ed, out, NULL);
    clear_screen_log();
    sh_edit_begin(&ed, "$ ");
}

static void check_line(const char *expected)
{
    if (strcmp(ed.line, expected) != 0) {
        printf("line: expected \"%s\", got \"%s\"\n", expected, ed.line);
        assert(0);
    }
}

static void check_screen_has(const char *text)
{
    if (strstr(screen, text) == NULL) {
        printf("screen lacks \"%s\"; it is \"%s\"\n", text, screen);
        assert(0);
    }
}

static void test_typing_and_enter(void)
{
    fresh();
    assert(type("ls -l") == EDIT_MORE);
    check_line("ls -l");
    assert(type("\r") == EDIT_LINE);
    check_line("ls -l");
}

static void test_cursor_and_delete(void)
{
    fresh();
    type("helo");
    type("\033[D");        // left: before 'o'
    type("l");
    check_line("hello");
    type("\033[3~");       // Delete: the 'o'
    check_line("hell");
    type("\177");          // Backspace
    check_line("hel");
    type("\001X");         // Ctrl-A, insert at start
    check_line("Xhel");
    type("\005!");         // Ctrl-E
    check_line("Xhel!");
    type("\001\013");      // Ctrl-A, Ctrl-K: kill to end
    check_line("");
    type("abc\033[D\025"); // Ctrl-U kills before the cursor
    check_line("c");
}

static void test_utf8_cursor(void)
{
    fresh();
    type("caf\xc3\xa9");
    type("\033[D");   // one left: before the whole é
    type("X");
    check_line("cafX\xc3\xa9");
    type("\033[C\177");   // right, then Backspace erases the whole é
    check_line("cafX");
}

static void test_history(void)
{
    fresh();
    type("one\r");
    sh_edit_begin(&ed, "$ ");
    type("two\r");
    sh_edit_begin(&ed, "$ ");
    type("two\r");   // same as the last: not added twice
    sh_edit_begin(&ed, "$ ");
    type("\r");      // blank: not added
    sh_edit_begin(&ed, "$ ");
    type("dra");
    type("\033[A");
    check_line("two");
    type("\033[A");
    check_line("one");
    type("\033[A");   // at the oldest: stays
    check_line("one");
    type("\033[B");
    check_line("two");
    type("\033[B");
    check_line("dra");   // back to what was being typed
    type("\033[B");
    check_line("dra");
}

static void test_history_drops_oldest(void)
{
    fresh();
    for (int i = 0; i < SH_HISTORY + 5; i++) {
        char text[16];
        snprintf(text, sizeof text, "cmd%d\r", i);
        type(text);
        sh_edit_begin(&ed, "$ ");
    }
    for (int i = 0; i < SH_HISTORY + 3; i++)
        type("\033[A");
    check_line("cmd5");
}

static void test_ctrl_keys(void)
{
    fresh();
    type("abc");
    assert(type("\004") == EDIT_MORE);   // Ctrl-D with text: delete under cursor (none at end)
    check_line("abc");
    type("\003");                         // Ctrl-C: line dropped
    check_line("");
    check_screen_has("^C\n");
    assert(type("\004") == EDIT_EOF);     // Ctrl-D on an empty line
}

static void test_ctrl_l(void)
{
    fresh();
    type("ls");
    clear_screen_log();
    type("\014");
    check_screen_has("\033[H\033[2J");
    check_screen_has("$ ls");   // prompt and line drawn again, on the cleared screen
    check_line("ls");
}

static void test_line_full(void)
{
    fresh();
    for (int i = 0; i < SH_LINE_MAX + 10; i++)
        type("a");
    assert(strlen(ed.line) == SH_LINE_MAX - 2);
}

// --- Completion, in a scratch directory ---------------------------------------

static void touch(const char *path)
{
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fclose(f);
}

static void test_completion(void)
{
    char dir[] = "/tmp/sh_edit_test_XXXXXX";
    assert(mkdtemp(dir) != NULL);
    assert(chdir(dir) == 0);
    mkdir("docs", 0777);
    mkdir("data", 0777);
    touch("docs/readme.txt");
    touch("docs/notes.txt");
    touch("a file");
    touch("prog");
    chmod("prog", 0755);   // commands complete only if executable (16.7)
    touch("zdata");        // not executable: files complete it, commands do not
    touch(".hidden");
    setenv("PATH", "/nonexistent", 1);

    // A unique file name completes, with a space after it.
    fresh();
    type("cat zd\t");
    check_line("cat zdata ");

    // A directory completes with '/' and no space.
    fresh();
    type("ls docs\t");
    check_line("ls docs/");

    // Several matches: the common prefix, then a bell, then the list on a second Tab.
    fresh();
    type("ls d\t");
    check_line("ls d");
    check_screen_has("\a");
    clear_screen_log();
    type("\t");
    check_screen_has("data/");
    check_screen_has("docs/");
    fresh();
    type("cat docs/\t\t");   // a list shows names, not whole paths
    check_screen_has("notes.txt");
    assert(strstr(screen, "\n docs/") == NULL && strstr(screen, "docs/notes.txt  ") == NULL);
    fresh();
    type("ls d\t\t");
    check_line("ls d");
    type("a\t");
    check_line("ls data/");

    // Every built-in completes as a command name (shift was missing, 16.23).
    fresh();
    type("shi\t");
    check_line("shift ");

    // Into a directory.
    fresh();
    type("cat docs/n\t");
    check_line("cat docs/notes.txt ");

    // Names with spaces are escaped.
    fresh();
    type("cat a\t");
    check_line("cat a\\ file ");

    // Hidden files only when asked for.
    fresh();
    type("cat .h\t");
    check_line("cat .hidden ");
    fresh();
    type("cat \t\t");
    assert(strstr(screen, ".hidden") == NULL);

    // The first word is a command: built-ins and programs, not directories.
    fresh();
    type("pw\t");
    check_line("pwd ");
    fresh();
    type("pro\t");
    check_line("prog ");
    fresh();
    type("zd\t");
    check_line("zd");   // `zdata` is not executable: not a command
    fresh();
    type("da\t");
    check_line("da");   // `data` is a directory: not a command

    // After | and ; the next word is a command again; after > a file.
    fresh();
    type("cat x | pr\t");
    check_line("cat x | prog ");
    fresh();
    type("echo > pr\t");
    check_line("echo > prog ");

    // Nothing matches: bell, line untouched. Quoted words are left alone.
    fresh();
    type("cat zzz\t");
    check_line("cat zzz");
    check_screen_has("\a");
    fresh();
    type("cat 'pr\t");
    check_line("cat 'pr");

    // Completion in the middle of a line works on the word before the cursor.
    fresh();
    type("cat pr world\033[D\033[D\033[D\033[D\033[D\033[D\t");
    check_line("cat prog  world");

    // PATH directories supply commands.
    setenv("PATH", dir, 1);
    assert(chdir("/") == 0);
    fresh();
    type("pro\t");
    check_line("prog ");

    assert(system("/bin/rm -rf /tmp/sh_edit_test_*") == 0);
}

int main(void)
{
    test_typing_and_enter();
    test_cursor_and_delete();
    test_utf8_cursor();
    test_history();
    test_history_drops_oldest();
    test_ctrl_keys();
    test_ctrl_l();
    test_line_full();
    test_completion();
    printf("sh editor: all tests passed\n");
    return 0;
}
