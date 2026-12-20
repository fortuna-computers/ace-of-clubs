// mail_net: the mail client's network thread (17.4c1, from 8.18f). The UI library is not thread-safe and IMAP
// blocks, so one C11 thread owns the IMAP connection (opened on the first job, kept, reopened
// after an error), takes jobs from a queue and posts results to another; a byte written to a
// pipe tells the UI (net_fd, watched with ui_watch_fd). Only the UI thread calls these.
#ifndef MAIL_NET_H
#define MAIL_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cache.h"
#include "imap_parse.h"

typedef enum {
    NJ_FOLDERS,     // LIST
    NJ_SYNC,        // SELECT, new headers, flags of the cached window, the folder's current UIDs
    NJ_MORE,        // headers of the (up to) page messages below low_uid
    NJ_TEST,        // open an IMAP session with the job's own account, log in, log out
} net_kind_t;

typedef struct {
    net_kind_t kind;
    char folder[256];       // SYNC, MORE: raw name
    uint32_t uidvalidity;   // SYNC: the cache's (0: nothing cached)
    uint32_t top_uid;       // SYNC: highest and lowest cached UID (0: none)
    uint32_t low_uid;       // SYNC, MORE
    unsigned first_n;       // SYNC, MORE: how many messages to list at most
    char host[128];         // TEST: the account to try (not the one of net_set_account)
    int port;
    char user[128];
    char pass[128];
} net_job_t;

typedef struct {
    net_kind_t kind;
    int err;                // 0, or an errno value
    char msg[256];          // what went wrong (err != 0)
    char folder[256];       // SYNC, MORE: the job's
    imap_folder_t *folders; // FOLDERS
    size_t nfolders;
    uint32_t uidvalidity;   // SYNC: the server's
    bool reset;             // SYNC: it differs from the cache's: start the cache over
    cache_msg_t *msgs;      // SYNC: headers of the new messages
    size_t nmsgs;
    cache_msg_t *flags;     // SYNC: uid and flags of the cached window
    size_t nflags;
    uint32_t *uids;         // SYNC: the UIDs the server has from low_uid up (or the newest first_n)
    size_t nuids;
    bool exhausted;         // MORE: nothing older is left
} net_result_t;

// Starts the thread. Returns the descriptor that becomes readable when a result is waiting,
// or -1 with errno.
int net_start(void);

// The account for the next connection (host:port of the IMAP server, user, App Password).
// A change closes the open connection. Copies its arguments.
void net_set_account(const char *host, int port, const char *user, const char *pass);

// Queues a job: 0, or -1 with errno (EBUSY: the queue is full).
int net_submit(const net_job_t *j);

// Next finished job (its doorbell byte is read), or NULL.
net_result_t *net_take(void);
void net_result_free(net_result_t *r);

// Cancels what runs, joins the thread, frees everything.
void net_stop(void);

#endif
