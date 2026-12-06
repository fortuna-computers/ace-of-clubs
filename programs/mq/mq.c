// mq: message queues from the shell (task 6.3; <mqueue.h>).
//
//   mq recv [-f] [-c COUNT] [-t SECS] [-m MAXMSG] [-s MSGSIZE] NAME
//       Wait for a message on NAME and print it (a newline is added when it
//       has none). Creates NAME (with -m/-s, else 10 x 1024 bytes) if no
//       one holds it. -c: COUNT messages; -f: until stopped; -t: give up
//       after SECS seconds (exit 1).
//   mq send NAME [WORDS...]
//       Add one message to NAME: the words joined by spaces, or standard
//       input when there are none. NAME must exist: a queue is freed when
//       its last holder closes it, so a message sent to a queue no one
//       holds would be lost.
//   mq info NAME
//       Print NAME's sizes and the messages waiting.
//
// The queues that exist are listed in /mq (`ls -l /mq`).
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int usage(void)
{
    fprintf(stderr,
            "usage: mq recv [-f] [-c COUNT] [-t SECS] [-m MAXMSG] [-s MSGSIZE] NAME\n"
            "       mq send NAME [WORDS...]\n"
            "       mq info NAME\n");
    return 2;
}

static int fail(const char *name, const char *what)
{
    fprintf(stderr, "mq: %s: %s%s%s\n", name, what ? what : "", what ? ": " : "",
            strerror(errno));
    return 1;
}

// A positive whole number from text, or -1.
static long number(const char *text)
{
    char *end;
    long n = strtol(text, &end, 10);
    return end != text && *end == '\0' && n > 0 ? n : -1;
}

static int recv_cmd(int argc, char **argv)
{
    bool forever = false;
    long count = 1, secs = 0, maxmsg = 0, msgsize = 0;
    int i = 2;
    for (; i < argc && argv[i][0] == '-'; i++) {
        const char *opt = argv[i];
        if (strcmp(opt, "-f") == 0) {
            forever = true;
            continue;
        }
        if (i + 1 >= argc || opt[2] != '\0')
            return usage();
        long n = number(argv[++i]);
        if (n < 0)
            return usage();
        switch (opt[1]) {
        case 'c': count = n; break;
        case 't': secs = n; break;
        case 'm': maxmsg = n; break;
        case 's': msgsize = n; break;
        default: return usage();
        }
    }
    if (i != argc - 1)
        return usage();
    const char *name = argv[i];

    struct mq_attr attr = { .mq_maxmsg = maxmsg ? maxmsg : 10, .mq_msgsize = msgsize ? msgsize : 1024 };
    mqd_t q = mq_open(name, O_CREAT | O_RDONLY, 0666, &attr);
    if (q < 0)
        return fail(name, "open");
    if (mq_getattr(q, &attr) != 0)
        return fail(name, "getattr");
    char *buf = malloc((size_t)attr.mq_msgsize);
    if (buf == NULL)
        return fail(name, NULL);

    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += secs;
    for (long got = 0; forever || got < count; got++) {
        ssize_t n = secs > 0 ? mq_timedreceive(q, buf, (size_t)attr.mq_msgsize, NULL, &until)
                             : mq_receive(q, buf, (size_t)attr.mq_msgsize, NULL);
        if (n < 0) {
            if (errno == ETIMEDOUT)
                fprintf(stderr, "mq: %s: timed out\n", name);
            else
                fail(name, "receive");
            return 1;
        }
        fwrite(buf, 1, (size_t)n, stdout);
        if (n == 0 || buf[n - 1] != '\n')
            putchar('\n');
        fflush(stdout);
    }
    free(buf);
    mq_close(q);
    return 0;
}

static int send_cmd(int argc, char **argv)
{
    if (argc < 3)
        return usage();
    const char *name = argv[2];
    mqd_t q = mq_open(name, O_WRONLY);
    if (q < 0)
        return fail(name, errno == ENOENT ? "no one holds it" : "open");
    struct mq_attr attr;
    if (mq_getattr(q, &attr) != 0)
        return fail(name, "getattr");
    char *msg = malloc((size_t)attr.mq_msgsize + 1);
    if (msg == NULL)
        return fail(name, NULL);
    size_t len = 0;
    if (argc > 3) {
        for (int i = 3; i < argc; i++) {
            size_t n = strlen(argv[i]) + (i > 3);
            if (len + n > (size_t)attr.mq_msgsize) {
                fprintf(stderr, "mq: %s: message over %ld bytes\n", name, attr.mq_msgsize);
                return 1;
            }
            len += (size_t)snprintf(msg + len, n + 1, "%s%s", i > 3 ? " " : "", argv[i]);
        }
    } else {
        // Standard input, one byte over the limit to tell "too big" apart.
        size_t n;
        while (len <= (size_t)attr.mq_msgsize
               && (n = fread(msg + len, 1, (size_t)attr.mq_msgsize + 1 - len, stdin)) > 0)
            len += n;
        if (len > (size_t)attr.mq_msgsize) {
            fprintf(stderr, "mq: %s: message over %ld bytes\n", name, attr.mq_msgsize);
            return 1;
        }
    }
    if (mq_send(q, msg, len, 0) != 0)
        return fail(name, "send");
    free(msg);
    mq_close(q);
    return 0;
}

static int info_cmd(int argc, char **argv)
{
    if (argc != 3)
        return usage();
    const char *name = argv[2];
    mqd_t q = mq_open(name, O_RDONLY);
    if (q < 0)
        return fail(name, "open");
    struct mq_attr attr;
    if (mq_getattr(q, &attr) != 0)
        return fail(name, "getattr");
    printf("%s: %ld of %ld messages waiting, up to %ld bytes each\n", name, attr.mq_curmsgs,
           attr.mq_maxmsg, attr.mq_msgsize);
    mq_close(q);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return usage();
    if (strcmp(argv[1], "recv") == 0)
        return recv_cmd(argc, argv);
    if (strcmp(argv[1], "send") == 0)
        return send_cmd(argc, argv);
    if (strcmp(argv[1], "info") == 0)
        return info_cmd(argc, argv);
    return usage();
}
