#include "proc_stdio.h"

#include <stdio_ext.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"

// How often a blocked read wakes up to see whether the process was killed.
#define READ_POLL pdMS_TO_TICKS(100)

struct proc_stream {
    tty_t *tty;
    volatile bool connected;   // false: proc_stdio_disconnect() cut it off
};

static int stream_read(void *cookie, char *buf, int len)
{
    proc_stream_t *link = cookie;
    // A prompt written without a newline shows before the program waits
    // for its answer. (newlib does this only for line-buffered input, and
    // then flushes every process's streams.)
    fflush(stdout);
    while (link->connected) {
        proc_io_check();
        ssize_t n = tty_read(link->tty, buf, (size_t)len, READ_POLL);
        if (n != TTY_TIMEOUT)
            return (int)n;   // 0: end of file (Ctrl-D)
    }
    return 0;
}

static int stream_write(void *cookie, const char *buf, int len)
{
    proc_stream_t *link = cookie;
    if (link->connected && proc_io_check())
        tty_write(link->tty, buf, (size_t)len);
    return len;
}

static int stream_close(void *cookie)
{
    free(cookie);
    return 0;
}

static FILE *open_stream(tty_t *tty, bool input, proc_stream_t **link_out)
{
    proc_stream_t *link = malloc(sizeof *link);
    if (link == NULL)
        return NULL;
    link->tty = tty;
    link->connected = true;
    FILE *f = funopen(link, input ? stream_read : NULL, input ? NULL : stream_write,
                      NULL, stream_close);
    if (f == NULL) {
        free(link);
        return NULL;
    }
    __fsetlocking(f, FSETLOCKING_BYCALLER);
    *link_out = link;
    return f;
}

bool proc_stdio_open(proc_stdio_t *s, tty_t *tty)
{
    *s = (proc_stdio_t){ 0 };
    s->in = open_stream(tty, true, &s->links[0]);
    s->out = open_stream(tty, false, &s->links[1]);
    s->err = open_stream(tty, false, &s->links[2]);
    if (s->in == NULL || s->out == NULL || s->err == NULL) {
        proc_stdio_close(s);
        return false;
    }
    // funopen streams are not terminals to stdio, so it would buffer them fully.
    setvbuf(s->out, NULL, _IOLBF, BUFSIZ);
    setvbuf(s->err, NULL, _IONBF, 0);
    return true;
}

void proc_stdio_close(proc_stdio_t *s)
{
    FILE *streams[] = { s->in, s->out, s->err };
    for (size_t i = 0; i < 3; i++)
        if (streams[i] != NULL)
            fclose(streams[i]);   // frees the link too (stream_close)
    *s = (proc_stdio_t){ 0 };
}

void proc_stdio_disconnect(proc_stdio_t *s)
{
    for (size_t i = 0; i < 3; i++)
        if (s->links[i] != NULL)
            s->links[i]->connected = false;
    *s = (proc_stdio_t){ 0 };   // ESP-IDF closes them now, not us
}
