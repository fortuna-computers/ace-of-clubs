// usenet_net: the newsreader's network thread (17.20c), after mail_net: NNTP blocks and the UI
// library is not thread-safe, so one C11 thread owns the NNTP connection (opened on the first
// job, kept, reopened after an error), takes jobs from a queue and posts results to another; a
// byte written to a pipe tells the UI (the descriptor of net_start, watched with ui_watch_fd).
// Only the UI thread calls these.
#ifndef USENET_NET_H
#define USENET_NET_H

#include <stdbool.h>
#include <stddef.h>

#define NET_GROUP_MAX 120           // groups of one COUNTS job (the rest show no count)
#define NET_LIST_MAX 500            // groups one LIST gives

typedef enum {
    NJ_COUNTS,      // GROUP for each name of `names`: count, low and high of each
    NJ_LIST,        // LIST ACTIVE pattern
    NJ_GROUP,       // GROUP, then OVER of the (up to) page articles below `before`
    NJ_ARTICLE,     // the article `num` of `group`
    NJ_POST,        // POST the article `post` (a whole message, CRLF line ends)
    NJ_TEST,        // open a session with the job's own server and account, log in, quit
} net_kind_t;

typedef struct {
    net_kind_t kind;
    unsigned gen;           // echoed in the result: the UI drops answers for what it left
    char group[256];        // GROUP, ARTICLE
    char pattern[128];      // LIST
    long before;            // GROUP: the page ends below this article number (0: the newest page)
    int page;               // GROUP
    long num;               // ARTICLE
    char *names;            // COUNTS: group names, one per line. Owned by the queue once net_submit took it
    char *post;             // POST: the message, malloc'd. Owned by the queue once net_submit took it
    size_t post_len;
    char host[128];         // TEST: the account to try
    int port;
    char user[128];
    char pass[128];
} net_job_t;

typedef struct {            // one overview line; the strings are in the same allocation
    long num;
    char *subject, *from, *date, *msgid, *refs;
} net_over_t;

typedef struct {
    char *name;
    long count, low, high;  // low > high: the server said no (err in the result is for the job)
    bool ok;
} net_count_t;

typedef struct {
    char name[160];
    long low, high;
    char status;
} net_listed_t;

typedef struct {
    net_kind_t kind;
    unsigned gen;
    int err;                // 0, or an errno value
    char msg[256];          // what went wrong (err != 0)
    char group[256];        // GROUP, ARTICLE: the job's
    long num;               // ARTICLE: the job's
    long glow, ghigh;       // GROUP: the server's range for the group
    long lo;                // GROUP: the first article number asked for
    net_over_t **ov;        // GROUP: the overview lines, as the server sent them
    size_t nov;
    char *raw;              // ARTICLE: header, blank line, body (raw_len bytes, then a NUL)
    size_t raw_len;
    net_count_t *counts;    // COUNTS
    size_t ncounts;
    net_listed_t *listed;   // LIST (at most NET_LIST_MAX)
    size_t nlisted;
    bool listed_more;       // LIST: the server had more
    bool can_post;          // the connection's
} net_result_t;

// Starts the thread. The descriptor that becomes readable when a result waits, or -1 with errno.
int net_start(void);

// The server for the next connection (host, port, user, password; user "": no login). A change
// closes the open connection. Copies its arguments.
void net_set_account(const char *host, int port, const char *user, const char *pass);

// Queues a job: 0, or -1 with errno (EBUSY: the queue is full; a COUNTS job's names and a POST job's
// post stay the caller's).
int net_submit(const net_job_t *j);

// The next finished job (its doorbell byte is read), or NULL.
net_result_t *net_take(void);
void net_result_free(net_result_t *r);

// Cancels what runs, joins the thread, frees everything.
void net_stop(void);

#endif
