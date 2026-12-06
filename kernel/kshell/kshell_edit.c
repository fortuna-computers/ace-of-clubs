// kshell's `edit`: a small full-screen text editor, nano-like. The text
// lives in a kshell_edbuf_t (kshell_edbuf.c); this file reads the keys and
// draws the screen with ANSI sequences: the text above, a status line below.
#include "kshell_edit.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "kshell_con.h"
#include "kshell_edbuf.h"
#include "kshell_files.h"
#include "path.h"
#include "utf8.h"

#define EDIT_MAX   (64 * 1024)   // the longest file edit takes
#define MIN_ROWS   3
#define MIN_COLS   20
#define LINE_BYTES 1024          // one screen line, drawn

#define ESC        0x1b
#define CTRL_Q     0x11
#define CTRL_S     0x13

enum {
    KEY_NONE = 0x100,   // a sequence edit doesn't use
    KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN, KEY_DELETE,
};

typedef struct {
    kshell_edbuf_t buf;
    const char *path;
    unsigned rows, cols;      // the terminal's size
    size_t top;               // line number of the first line shown
    size_t left;              // first column shown
    char message[80];         // shown in the status line until the next key
} editor_t;

// ---- Keys ----

// The rest of an escape sequence (its bytes are already read ahead, see
// kshell_con.c) as a key.
static int escape_key(void)
{
    int c = kshell_getc_timeout(0);
    if (c != '[' && c != 'O')
        return c < 0 ? ESC : KEY_NONE;
    int number = 0;
    for (;;) {
        int d = kshell_getc_timeout(0);
        if (d >= '0' && d <= '9') {
            number = number * 10 + (d - '0');
            continue;
        }
        switch (d) {
        case 'A': return KEY_UP;
        case 'B': return KEY_DOWN;
        case 'C': return KEY_RIGHT;
        case 'D': return KEY_LEFT;
        case 'H': return KEY_HOME;
        case 'F': return KEY_END;
        case '~':
            switch (number) {
            case 1: case 7: return KEY_HOME;
            case 4: case 8: return KEY_END;
            case 3: return KEY_DELETE;
            case 5: return KEY_PGUP;
            case 6: return KEY_PGDN;
            }
            return KEY_NONE;
        case ';':
            number = 0;   // modifiers (ESC [1;5C): keep the key
            continue;
        default:
            return KEY_NONE;
        }
    }
}

static int read_key(void)
{
    int c = kshell_getc();
    return c == ESC ? escape_key() : c;
}

// ---- Drawing ----

static void out(const char *text)
{
    kshell_write(text, strlen(text));
}

static void move_to(unsigned row, unsigned col)
{
    kshell_print("\033[%u;%uH", row + 1, col + 1);
}

static size_t text_rows(const editor_t *ed)
{
    return ed->rows - 1;
}

// Draw screen row `row` with the line starting at offset start (or blank,
// past the end: has_line false).
static void draw_row(const editor_t *ed, unsigned row, size_t start, bool has_line)
{
    static char line[LINE_BYTES * 4 + 1];   // static: keeps kshell's stack small
    move_to(row, 0);
    if (has_line) {
        size_t width = ed->cols < LINE_BYTES ? ed->cols : LINE_BYTES;
        size_t n = kshell_edbuf_render(&ed->buf, start, ed->left, width, line);
        kshell_write(line, n);
    }
    out("\033[K");
}

// The offset where line number `line` starts.
static size_t line_offset(const editor_t *ed, size_t line)
{
    size_t start = 0;
    for (size_t i = 0; i < line && kshell_edbuf_next_line(&ed->buf, start, &start); i++)
        ;
    return start;
}

// Draw the text rows from row `from` down.
static void draw_text(const editor_t *ed, unsigned from)
{
    size_t start = line_offset(ed, ed->top + from);
    bool has_line = ed->top + from < kshell_edbuf_lines(&ed->buf);
    for (unsigned row = from; row < text_rows(ed); row++) {
        draw_row(ed, row, start, has_line);
        if (has_line)
            has_line = kshell_edbuf_next_line(&ed->buf, start, &start);
    }
}

static void draw_status(const editor_t *ed)
{
    char text[160];
    if (ed->message[0] != '\0') {
        snprintf(text, sizeof text, " %s", ed->message);
    } else {
        snprintf(text, sizeof text, " %s%s   line %u/%u, col %u   ^S save  ^Q quit", ed->path,
                 ed->buf.changed ? " (changed)" : "",
                 (unsigned)kshell_edbuf_line_of(&ed->buf, ed->buf.cursor) + 1,
                 (unsigned)kshell_edbuf_lines(&ed->buf),
                 (unsigned)kshell_edbuf_column(&ed->buf, ed->buf.cursor) + 1);
    }
    size_t len = strlen(text);
    if (len > ed->cols)
        len = ed->cols;
    move_to(ed->rows - 1, 0);
    out("\033[7m");   // reverse video
    kshell_write(text, len);
    for (size_t i = len; i < ed->cols; i++)
        kshell_write(" ", 1);
    out("\033[0m");
}

static void place_cursor(const editor_t *ed)
{
    size_t line = kshell_edbuf_line_of(&ed->buf, ed->buf.cursor);
    size_t col = kshell_edbuf_column(&ed->buf, ed->buf.cursor);
    move_to((unsigned)(line - ed->top), (unsigned)(col - ed->left));
}

// Scroll so the cursor is on screen. Returns whether the view moved.
static bool scroll_to_cursor(editor_t *ed)
{
    size_t line = kshell_edbuf_line_of(&ed->buf, ed->buf.cursor);
    size_t col = kshell_edbuf_column(&ed->buf, ed->buf.cursor);
    size_t top = ed->top, left = ed->left;
    if (line < ed->top)
        ed->top = line;
    else if (line >= ed->top + text_rows(ed))
        ed->top = line - text_rows(ed) + 1;
    // Sideways by half a screen, so typing along a long line rarely redraws.
    if (col < ed->left || col >= ed->left + ed->cols - 1)
        ed->left = col < ed->cols / 2 ? 0 : col - ed->cols / 2;
    return ed->top != top || ed->left != left;
}

// ---- Files ----

static void save(editor_t *ed)
{
    FILE *f = fopen(ed->path, "wb");
    if (f == NULL) {
        snprintf(ed->message, sizeof ed->message, "Not saved: %s", strerror(errno));
        return;
    }
    bool ok = fwrite(ed->buf.text, 1, ed->buf.len, f) == ed->buf.len;
    int write_errno = errno;
    if (fclose(f) != 0 && ok) {
        ok = false;
        write_errno = errno;
    }
    if (!ok) {
        snprintf(ed->message, sizeof ed->message, "Not saved: %s", strerror(write_errno));
        return;
    }
    ed->buf.changed = false;
    snprintf(ed->message, sizeof ed->message, "Saved %u bytes", (unsigned)ed->buf.len);
}

// Read path into storage (EDIT_MAX bytes); *len gets its size. A file that
// doesn't exist yet is empty. False, after saying why, if it can't be read.
static bool load(const char *path, char *storage, size_t *len, bool *is_new)
{
    struct stat st;
    *len = 0;
    *is_new = false;
    if (stat(path, &st) != 0) {
        if (errno != ENOENT) {
            kshell_print("edit: %s: %s\n", path, strerror(errno));
            return false;
        }
        *is_new = true;
        return true;
    }
    if (S_ISDIR(st.st_mode)) {
        kshell_print("edit: %s: is a directory\n", path);
        return false;
    }
    if (st.st_size > EDIT_MAX) {
        kshell_print("edit: %s: too big (%ld bytes; at most %d)\n", path, (long)st.st_size,
                     EDIT_MAX);
        return false;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        kshell_print("edit: %s: %s\n", path, strerror(errno));
        return false;
    }
    *len = fread(storage, 1, EDIT_MAX, f);
    bool ok = !ferror(f);
    if (!ok)
        kshell_print("edit: %s: read error: %s\n", path, strerror(errno));
    fclose(f);
    return ok;
}

// ---- The editing loop ----

// Ask a yes/no question on the status line; y is yes.
static bool ask(editor_t *ed, const char *question)
{
    snprintf(ed->message, sizeof ed->message, "%s (y/N)", question);
    draw_status(ed);
    int c = read_key();
    ed->message[0] = '\0';
    return c == 'y' || c == 'Y';
}

// Apply one key. Returns false when the editor should close.
static bool handle_key(editor_t *ed, int key, utf8_decoder_t *utf8, bool *after_cr)
{
    kshell_edbuf_t *b = &ed->buf;
    size_t page = text_rows(ed) > 1 ? text_rows(ed) - 1 : 1;
    bool was_cr = *after_cr;
    *after_cr = key == '\r';
    switch (key) {
    case CTRL_Q:
        // Close unless the text changed and the user wants to stay.
        return b->changed && !ask(ed, "The text changed. Quit without saving?");
    case CTRL_S:      save(ed); break;
    case KEY_UP:      kshell_edbuf_up(b, 1); break;
    case KEY_DOWN:    kshell_edbuf_down(b, 1); break;
    case KEY_LEFT:    kshell_edbuf_left(b); break;
    case KEY_RIGHT:   kshell_edbuf_right(b); break;
    case KEY_HOME:    kshell_edbuf_home(b); break;
    case KEY_END:     kshell_edbuf_end(b); break;
    case KEY_PGUP:    kshell_edbuf_up(b, page); break;
    case KEY_PGDN:    kshell_edbuf_down(b, page); break;
    case KEY_DELETE:  kshell_edbuf_delete(b); break;
    case 0x7f:
    case '\b':        kshell_edbuf_backspace(b); break;
    case '\n':
        if (was_cr)
            break;   // CR LF terminals: one Enter
        /* fall through */
    case '\r':
        if (!kshell_edbuf_insert(b, "\n", 1))
            snprintf(ed->message, sizeof ed->message, "Full (%d bytes)", EDIT_MAX);
        break;
    default:
        if (key >= KEY_NONE || (key < ' ' && key != '\t'))
            break;   // keys edit doesn't use
        size_t n = utf8_feed(utf8, (char)key);
        if (n > 0 && !kshell_edbuf_insert(b, utf8->buf, n))
            snprintf(ed->message, sizeof ed->message, "Full (%d bytes)", EDIT_MAX);
    }
    return true;
}

static void edit_loop(editor_t *ed)
{
    utf8_decoder_t utf8;
    utf8_reset(&utf8);
    bool after_cr = false;
    bool full = true;   // redraw the whole screen
    for (;;) {
        unsigned rows, cols;
        kshell_con_size(&rows, &cols);
        if (rows != ed->rows || cols != ed->cols) {
            ed->rows = rows;
            ed->cols = cols;
            full = true;
        }
        if (scroll_to_cursor(ed))
            full = true;
        if (full)
            draw_text(ed, 0);
        draw_status(ed);
        place_cursor(ed);
        ed->message[0] = '\0';

        size_t lines = kshell_edbuf_lines(&ed->buf);
        size_t len = ed->buf.len;
        size_t line = kshell_edbuf_line_of(&ed->buf, ed->buf.cursor);
        if (!handle_key(ed, read_key(), &utf8, &after_cr))
            return;
        // A new or joined line moves every line below; other edits change
        // only the line the cursor was on.
        full = false;
        if (kshell_edbuf_lines(&ed->buf) != lines) {
            size_t from = line < ed->top ? 0 : line - ed->top;
            if (from < text_rows(ed))
                draw_text(ed, (unsigned)from);
        } else if (ed->buf.len != len && line >= ed->top && line - ed->top < text_rows(ed)) {
            draw_row(ed, (unsigned)(line - ed->top),
                     kshell_edbuf_line_start(&ed->buf, ed->buf.cursor), true);
        }
    }
}

void kshell_cmd_edit(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: edit FILE\n");
        return;
    }
    char path[PATH_SIZE];
    if (!path_resolve(kshell_cwd(), argv[1], path, sizeof path)) {
        kshell_print("edit: path too long (at most %d characters)\n", PATH_SIZE - 1);
        return;
    }
    unsigned rows, cols;
    kshell_con_size(&rows, &cols);
    if (rows < MIN_ROWS || cols < MIN_COLS) {
        kshell_print("edit: the terminal is too small (%ux%u; at least %ux%u)\n", rows, cols,
                     MIN_ROWS, MIN_COLS);
        return;
    }
    // malloc is safe while frozen: the heap's lock is a spinlock, never
    // held by a frozen task.
    char *storage = malloc(EDIT_MAX);
    if (storage == NULL) {
        kshell_print("edit: no memory for a %d-byte buffer\n", EDIT_MAX);
        return;
    }
    size_t len;
    bool is_new;
    if (!load(path, storage, &len, &is_new)) {
        free(storage);
        return;
    }

    editor_t ed = { .path = path, .rows = rows, .cols = cols };
    kshell_edbuf_init(&ed.buf, storage, EDIT_MAX, len);
    if (is_new)
        snprintf(ed.message, sizeof ed.message, "New file");
    out("\033[2J");
    edit_loop(&ed);
    out("\033[2J\033[H");
    free(storage);
}
