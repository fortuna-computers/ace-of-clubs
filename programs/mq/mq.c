// mq: message queues from the shell (task 6.3; <mqueue.h>).
//
//   mq recv [-f] [-c COUNT] [-t SECS] [-m MAXMSG] [-s MSGSIZE] NAME...
//       Wait for a message on any NAME (up to 8) and print it (a newline is
//       added when it has none; with several names, after "NAME: ").
//       Creates each NAME (with -m/-s, else 10 x 1024 bytes) if no one
//       holds it. -c: COUNT messages, from all the queues together; -f:
//       until stopped; -t: give up after SECS seconds (exit 1).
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
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int usage(void)
{
    fprintf(stderr,
            "usage: mq recv [-f] [-c COUNT] [-t SECS] [-m MAXMSG] [-s MSGSIZE] NAME...\n"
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

#define RECV_MAX 8   // queues one recv waits on

// Milliseconds until deadline (CLOCK_MONOTONIC), at least 0.
static int ms_until(const struct timespec *deadline)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long long ms = (long long)(deadline->tv_sec - now.tv_sec) * 1000
                   + (deadline->tv_nsec - now.tv_nsec) / 1000000;
    return ms < 0 ? 0 : ms > 1000000000 ? 1000000000 : (int)ms;
}

// Print one message; a newline is added when it has none.
static void print_message(const char *prefix, const char *msg, ssize_t n)
{
    if (prefix != NULL)
        printf("%s: ", prefix);
    fwrite(msg, 1, (size_t)n, stdout);
    if (n == 0 || msg[n - 1] != '\n')
        putchar('\n');
    fflush(stdout);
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
    int queues = argc - i;
    if (queues < 1 || queues > RECV_MAX)
        return usage();
    char **names = argv + i;

    // Non-blocking: poll says when a queue has a message, and if another
    // receiver takes it first the receive gives EAGAIN instead of waiting.
    struct pollfd fds[RECV_MAX];
    long biggest = 0;
    for (int k = 0; k < queues; k++) {
        struct mq_attr attr = { .mq_maxmsg = maxmsg ? maxmsg : 10,
                                .mq_msgsize = msgsize ? msgsize : 1024 };
        mqd_t q = mq_open(names[k], O_CREAT | O_RDONLY | O_NONBLOCK, 0666, &attr);
        if (q < 0)
            return fail(names[k], "open");
        if (mq_getattr(q, &attr) != 0)
            return fail(names[k], "getattr");
        if (attr.mq_msgsize > biggest)
            biggest = attr.mq_msgsize;
        fds[k] = (struct pollfd){ .fd = q, .events = POLLIN };
    }
    char *buf = malloc((size_t)biggest);
    if (buf == NULL)
        return fail(names[0], NULL);

    struct timespec deadline;
    clock_gettime(CLOCK_MONOTONIC, &deadline);
    deadline.tv_sec += secs;
    long got = 0;
    while (forever || got < count) {
        int ready = poll(fds, (nfds_t)queues, secs > 0 ? ms_until(&deadline) : -1);
        if (ready < 0)
            return fail(names[0], "poll");
        if (ready == 0) {
            if (queues == 1)
                fprintf(stderr, "mq: %s: timed out\n", names[0]);
            else
                fprintf(stderr, "mq: timed out\n");
            return 1;
        }
        for (int k = 0; k < queues && (forever || got < count); k++) {
            if (!(fds[k].revents & POLLIN))
                continue;
            ssize_t n = mq_receive(fds[k].fd, buf, (size_t)biggest, NULL);
            if (n < 0 && errno == EAGAIN)
                continue;   // another receiver was first
            if (n < 0)
                return fail(names[k], "receive");
            print_message(queues > 1 ? names[k] : NULL, buf, n);
            got++;
        }
    }
    free(buf);
    for (int k = 0; k < queues; k++)
        mq_close(fds[k].fd);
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
