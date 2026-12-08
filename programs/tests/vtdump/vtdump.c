// Test program for libvterm (sdk/vterm/, task 15.2): feed stdin through a
// terminal emulator of ROWS x COLS and print the screen it ends with.
//   vtdump [-a] [-m] ROWS COLS
// -a  also list the runs of cells with a non-default pen
// -m  also print "mem N": this process's PSRAM use (code included), taken
//     before the terminal is freed
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <ace/proc.h>
#include <vterm.h>

static void usage(void)
{
    fputs("usage: vtdump [-a] [-m] ROWS COLS   (ROWS 1..200, COLS 1..400; escape sequences on stdin)\n", stderr);
}

static int parse_int(const char *s, int lo, int hi)
{
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || *s == '\0' || *end != '\0' || v < lo || v > hi)
        return -1;
    return (int)v;
}

// Append the UTF-8 form of cp to out; returns the new end.
static char *put_utf8(char *out, uint32_t cp)
{
    if (cp < 0x80) {
        *out++ = (char)cp;
    } else if (cp < 0x800) {
        *out++ = (char)(0xC0 | (cp >> 6));
        *out++ = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        *out++ = (char)(0xE0 | (cp >> 12));
        *out++ = (char)(0x80 | ((cp >> 6) & 0x3F));
        *out++ = (char)(0x80 | (cp & 0x3F));
    } else {
        *out++ = (char)(0xF0 | (cp >> 18));
        *out++ = (char)(0x80 | ((cp >> 12) & 0x3F));
        *out++ = (char)(0x80 | ((cp >> 6) & 0x3F));
        *out++ = (char)(0x80 | (cp & 0x3F));
    }
    return out;
}

static void print_screen(VTermScreen *screen, int rows, int cols)
{
    // 6 characters of up to 4 bytes per cell.
    char *line = malloc((size_t)cols * VTERM_MAX_CHARS_PER_CELL * 4 + 1);
    if (line == NULL)
        return;
    for (int r = 0; r < rows; r++) {
        char *out = line;
        for (int c = 0; c < cols; c++) {
            VTermScreenCell cell;
            vterm_screen_get_cell(screen, (VTermPos){ r, c }, &cell);
            if (cell.chars[0] == (uint32_t)-1)
                continue;                 // second half of a wide character
            if (cell.chars[0] == 0) {
                *out++ = ' ';
                continue;
            }
            for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i] != 0; i++)
                out = put_utf8(out, cell.chars[i]);
        }
        while (out > line && out[-1] == ' ')
            out--;
        *out = '\0';
        puts(line);
    }
    free(line);
}

static int has_pen(const VTermScreenCell *c)
{
    return c->attrs.bold || c->attrs.underline || c->attrs.italic || c->attrs.reverse ||
           !VTERM_COLOR_IS_DEFAULT_FG(&c->fg) || !VTERM_COLOR_IS_DEFAULT_BG(&c->bg);
}

static int same_pen(const VTermScreenCell *a, const VTermScreenCell *b)
{
    return a->attrs.bold == b->attrs.bold && a->attrs.underline == b->attrs.underline &&
           a->attrs.italic == b->attrs.italic && a->attrs.reverse == b->attrs.reverse &&
           vterm_color_is_equal(&a->fg, &b->fg) && vterm_color_is_equal(&a->bg, &b->bg);
}

static void print_color(const char *name, const VTermColor *col)
{
    if (VTERM_COLOR_IS_INDEXED(col))
        printf(" %s=%d", name, col->indexed.idx);
    else
        printf(" %s=#%02x%02x%02x", name, col->rgb.red, col->rgb.green, col->rgb.blue);
}

static void print_run(int row, int first, int last, const VTermScreenCell *c)
{
    printf("attr %d,%d-%d", row + 1, first + 1, last + 1);
    if (c->attrs.bold)
        printf(" bold");
    if (c->attrs.underline)
        printf(" underline=%d", c->attrs.underline);
    if (c->attrs.italic)
        printf(" italic");
    if (c->attrs.reverse)
        printf(" reverse");
    if (!VTERM_COLOR_IS_DEFAULT_FG(&c->fg))
        print_color("fg", &c->fg);
    if (!VTERM_COLOR_IS_DEFAULT_BG(&c->bg))
        print_color("bg", &c->bg);
    putchar('\n');
}

static void print_attrs(VTermScreen *screen, int rows, int cols)
{
    for (int r = 0; r < rows; r++) {
        int first = -1;
        VTermScreenCell start;
        for (int c = 0; c <= cols; c++) {
            VTermScreenCell cell;
            int in_run = 0;
            if (c < cols) {
                vterm_screen_get_cell(screen, (VTermPos){ r, c }, &cell);
                in_run = has_pen(&cell);
            }
            if (first >= 0 && (!in_run || !same_pen(&start, &cell))) {
                print_run(r, first, c - 1, &start);
                first = -1;
            }
            if (in_run && first < 0) {
                first = c;
                start = cell;
            }
        }
    }
}

static void print_mem(void)
{
    ace_proc_info_t list[16];
    int n = ace_proc_list(list, 16);
    int me = (int)getpid();
    for (int i = 0; i < n; i++)
        if (list[i].pid == me)
            printf("mem %zu\n", list[i].mem_psram);
}

int main(int argc, char **argv)
{
    int attrs = 0, mem = 0, i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (strcmp(argv[i], "-a") == 0)
            attrs = 1;
        else if (strcmp(argv[i], "-m") == 0)
            mem = 1;
        else {
            usage();
            return 2;
        }
    }
    if (argc - i != 2) {
        usage();
        return 2;
    }
    int rows = parse_int(argv[i], 1, 200);
    int cols = parse_int(argv[i + 1], 1, 400);
    if (rows < 0 || cols < 0) {
        usage();
        return 2;
    }

    VTerm *vt = vterm_new(rows, cols);
    if (vt == NULL) {
        fputs("vtdump: out of memory\n", stderr);
        return 1;
    }
    vterm_set_utf8(vt, 1);
    VTermScreen *screen = vterm_obtain_screen(vt);
    vterm_screen_enable_altscreen(screen, 1);
    vterm_screen_reset(screen, 1);

    char buf[512];
    ssize_t n;
    while ((n = read(0, buf, sizeof buf)) > 0)
        vterm_input_write(vt, buf, (size_t)n);
    if (n < 0)
        fprintf(stderr, "vtdump: read: %s\n", strerror(errno));

    print_screen(screen, rows, cols);
    VTermPos cur;
    vterm_state_get_cursorpos(vterm_obtain_state(vt), &cur);
    printf("cursor %d,%d\n", cur.row + 1, cur.col + 1);
    if (attrs)
        print_attrs(screen, rows, cols);
    if (mem)
        print_mem();
    vterm_free(vt);
    return 0;
}
