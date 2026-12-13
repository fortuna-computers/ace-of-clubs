// screenshot: the graphics card's picture of the screen, through the window
// manager (task 12.3b). The picture is an FVB
// file (the card's image format). Without -o it goes to stdout as base64
// between "-----BEGIN FVB-----" and "-----END FVB-----" lines, for
// kernel/tools/screenshot.py on the PC to pick up over the UART.
//
//   screenshot [-w] [-d SECONDS] [-o FILE]
//     -w          the focused window, frame included (default: the whole screen)
//     -d SECONDS  wait this long first (to open a menu meanwhile)
//     -o FILE     write the .fvb file instead
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "wm_client.h"

#define LINE_BYTES 57   // 76 base64 characters per line

// The picture, gathered whole before it is printed: printing over the UART
// is slow, and the card reads the screen as the chunks go out.
typedef struct {
    uint8_t *bytes;
    size_t len, cap;
    bool no_memory;
} picture;

static void gather(void *ctx, const uint8_t *bytes, size_t len)
{
    picture *p = ctx;
    if (p->no_memory)
        return;
    if (p->len + len > p->cap) {
        size_t cap = p->cap > 0 ? p->cap * 2 : 16384;
        while (cap < p->len + len)
            cap *= 2;
        uint8_t *b = realloc(p->bytes, cap);
        if (b == NULL) {
            p->no_memory = true;
            return;
        }
        p->bytes = b;
        p->cap = cap;
    }
    memcpy(p->bytes + p->len, bytes, len);
    p->len += len;
}

static void print_base64(const uint8_t *b, size_t n)
{
    static const char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    puts("-----BEGIN FVB-----");
    for (size_t line = 0; line < n; line += LINE_BYTES) {
        char out[LINE_BYTES / 3 * 4 + 2];
        size_t k = 0;
        size_t end = line + LINE_BYTES < n ? line + LINE_BYTES : n;
        for (size_t i = line; i < end; i += 3) {
            uint32_t v = (uint32_t)b[i] << 16;
            if (i + 1 < end)
                v |= (uint32_t)b[i + 1] << 8;
            if (i + 2 < end)
                v |= b[i + 2];
            out[k++] = digits[(v >> 18) & 63];
            out[k++] = digits[(v >> 12) & 63];
            out[k++] = i + 1 < end ? digits[(v >> 6) & 63] : '=';
            out[k++] = i + 2 < end ? digits[v & 63] : '=';
        }
        out[k++] = '\n';
        fwrite(out, 1, k, stdout);
    }
    puts("-----END FVB-----");
}

static int write_file(const char *path, const uint8_t *b, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "screenshot: %s: %s\n", path, strerror(errno));
        return -1;
    }
    bool ok = fwrite(b, 1, n, f) == n;
    if (fclose(f) != 0)
        ok = false;
    if (!ok) {
        fprintf(stderr, "screenshot: %s: write failed: %s\n", path, strerror(errno));
        return -1;
    }
    return 0;
}

static int usage(void)
{
    fprintf(stderr, "usage: screenshot [-w] [-d SECONDS] [-o FILE]\n");
    return 2;
}

int main(int argc, char **argv)
{
    uint8_t what = WM_SHOT_SCREEN;
    long delay = 0;
    const char *out = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-w") == 0) {
            what = WM_SHOT_WINDOW;
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            char *end;
            delay = strtol(argv[++i], &end, 10);
            if (*argv[i] == '\0' || *end != '\0' || delay < 0 || delay > 3600) {
                fprintf(stderr, "screenshot: -d: not a number of seconds (0-3600): %s\n", argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out = argv[++i];
        } else {
            return usage();
        }
    }

    if (delay > 0)
        sleep((unsigned)delay);
    if (wm_connect() < 0) {
        if (errno == ENOENT)
            fprintf(stderr, "screenshot: needs the window manager\n");
        else
            fprintf(stderr, "screenshot: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    picture p = { 0 };
    // Connected until the end: the WM logs a client's leaving on this
    // terminal, which must not land inside the base64 lines.
    int status = 0;
    if (wm_shot(what, gather, &p) < 0) {
        fprintf(stderr, "screenshot: %s\n", strerror(errno));
        status = 1;
    } else if (p.no_memory) {
        fprintf(stderr, "screenshot: out of memory for the picture (%zu bytes so far)\n", p.len);
        status = 1;
    } else if (out != NULL) {
        status = write_file(out, p.bytes, p.len) < 0 ? 1 : 0;
    } else {
        print_base64(p.bytes, p.len);
        fflush(stdout);
    }
    free(p.bytes);
    wm_disconnect();
    return status;
}
