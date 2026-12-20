// zos_input: Frotz's input functions (os_*) on the window (14.28d): a line editor with a
// history, single-key reads, timeouts. The core runs on the main thread and these functions
// pump the window's events until the player answers; no callback calls into the core.
#include "zos.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "zmap.h"
#include "zui.h"

// The keys zmap hands out are Frotz's own codes; a change in either breaks input silently.
_Static_assert(ZM_BACKSPACE == ZC_BACKSPACE && ZM_RETURN == ZC_RETURN && ZM_ESCAPE == ZC_ESCAPE,
               "zmap.h and frotz.h disagree on control keys");
_Static_assert(ZM_ARROW_UP == ZC_ARROW_UP && ZM_ARROW_DOWN == ZC_ARROW_DOWN &&
               ZM_ARROW_LEFT == ZC_ARROW_LEFT && ZM_ARROW_RIGHT == ZC_ARROW_RIGHT,
               "zmap.h and frotz.h disagree on arrows");
_Static_assert(ZM_FKEY_F1 == ZC_FKEY_F1 && ZM_NUMPAD_0 == ZC_NUMPAD_0, "zmap.h and frotz.h disagree on function keys");

bool is_terminator(zchar key);

static zline line;
static int tail_pending;        // a timed read ended with the line still being typed
static zchar tail_text[ZL_MAX + 1];

// The core redraws an input line after text printed during a timed read (screen_write_input);
// ours is still shown as the input line, so the copy is dropped.
int zos_swallow(const zchar *s)
{
    if (!tail_pending)
        return 0;
    for (int i = 0;; i++) {
        if (s[i] != tail_text[i])
            return 0;
        if (s[i] == 0)
            return 1;
    }
}

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// The next key, or 0 when `deadline` (ms on the monotonic clock; 0: none) passes first.
static int next_key(long deadline)
{
    for (;;) {
        int k = zui_pop_key();
        if (k != 0)
            return k;
        int wait = -1;
        if (deadline != 0) {
            long left = deadline - now_ms();
            if (left <= 0)
                return 0;
            wait = left > 1000000 ? 1000000 : (int)left;
        }
        zui_wait(wait);
    }
}

// What the player typed, past the part that was already on the screen, as text of the story.
static void commit_line(void)
{
    char out[4 * ZL_MAX + 1];
    int n = zl_utf8(&line, out, sizeof out, NULL);
    zui_input(NULL, 0);
    zos_echo(out, (size_t)n);
}

void zos_commit_input(void)
{
    if (!tail_pending)
        return;
    tail_pending = 0;
    zui_input(NULL, 0);
    char out[4 * ZL_MAX + 1];
    int n = zl_utf8(&line, out, sizeof out, NULL);
    zos_echo(out, (size_t)n);
}

zchar os_read_line(int max, zchar *buf, int timeout, int width, int continued)
{
    (void)width;
    uint16_t init[ZL_MAX + 1];
    int n = 0;
    while (buf[n] != 0 && n < ZL_MAX) {
        init[n] = buf[n];
        n++;
    }
    zos_flush();
    if (tail_pending && !continued)
        zos_commit_input();
    // Text already on the screen cannot be edited; a timed read's own tail (kept as the input
    // line, not as text) can.
    zl_begin(&line, init, n, max, continued && tail_pending ? 0 : n);
    tail_pending = 0;
    long deadline = timeout > 0 ? now_ms() + (long)timeout * 100 : 0;
    zui_set_line_pending(1);
    zchar key;
    for (;;) {
        char out[4 * ZL_MAX + 1];
        int caret;
        zl_utf8(&line, out, sizeof out, &caret);
        zui_input(out, caret);
        int k = next_key(deadline);
        if (k == 0) {
            key = ZC_TIME_OUT;
            tail_pending = 1;
            break;
        }
        if (k < 0x1000 && is_terminator((zchar)k)) {
            key = (zchar)k;
            commit_line();
            zl_remember(&line);
            break;
        }
        zl_key(&line, k);
    }
    zui_set_line_pending(0);
    int i;
    for (i = 0; i < line.len; i++)
        buf[i] = line.text[i];
    buf[i] = 0;
    if (key == ZC_TIME_OUT)
        for (i = 0; i <= line.len; i++)
            tail_text[i] = buf[i];
    return key;
}

zchar os_read_key(int timeout, int cursor)
{
    zos_flush();
    zos_commit_input();
    zui_input(cursor ? "" : NULL, 0);     // the caret at the end of the text when asked for
    long deadline = timeout > 0 ? now_ms() + (long)timeout * 100 : 0;
    for (;;) {
        int k = next_key(deadline);
        if (k == 0 || k < 0x1000) {
            zui_input(NULL, 0);             // no longer reading: the caret goes
            return k == 0 ? ZC_TIME_OUT : (zchar)k;
        }
    }
}

// The core calls this between instructions: keep the window alive while a story computes.
void os_tick(void)
{
    static unsigned counter;
    static long last;
    if (++counter % 2048 != 0)
        return;
    long t = now_ms();
    if (t - last < 100)
        return;
    last = t;
    zui_dispatch();
}

// The end of the story: leave its last text on the screen until the window is closed.
void zos_run_until_closed(void)
{
    zos_flush();
    zos_commit_input();
    zui_input(NULL, 0);
    zui_set_ended();
    for (;;)
        zui_wait(-1);
}
