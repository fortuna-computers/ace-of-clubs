// net: the mail client's network thread (8.18f). The UI library is not thread-safe and IMAP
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
    NJ_BODY,        // the structure, the header and the text of one message
    NJ_FLAGS,       // add or remove \Seen / \Flagged on one message
    NJ_DELETE,      // move one message to dest, or (no dest) remove it for good
    NJ_MORE,        // headers of the (up to) 50 messages below low_uid
    NJ_SAVE,        // one attachment, decoded, into a file
} net_kind_t;

typedef struct {
    net_kind_t kind;
    char folder[256];       // SYNC, BODY: raw name
    uint32_t uid;           // BODY
    uint32_t uidvalidity;   // SYNC: the cache's (0: nothing cached)
    uint32_t top_uid;       // SYNC: highest and lowest cached UID (0: none)
    uint32_t low_uid;
    unsigned first_n;       // SYNC: how many messages to list when nothing is cached
    unsigned flag_bits;     // FLAGS: IMAP_F_SEEN and/or IMAP_F_FLAGGED
    bool add;               // FLAGS: add (else remove) them
    char dest[256];         // DELETE: raw name of the Trash folder ("": expunge in place)
    char section[24];       // SAVE: the part, its transfer encoding and the file
    char encoding[24];
    char path[256];
} net_job_t;

typedef struct {
    char name[256];         // the file name, or "type/subtype" when it has none
    char type[64];          // "image/png"
    char section[24];
    char encoding[24];
    uint32_t size;          // bytes as sent (encoded)
} net_att_t;

typedef struct {
    net_kind_t kind;
    int err;                // 0, or an errno value
    char msg[256];          // what went wrong (err != 0)
    char folder[256];       // SYNC, BODY: the job's
    uint32_t uid;           // BODY: the job's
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
    char *text;             // BODY: Markdown for the view
    net_att_t *atts;        // BODY: the parts that are not the text shown
    size_t natts;
    bool exhausted;         // MORE: nothing older is left
    size_t saved;           // SAVE: bytes written
} net_result_t;

// Starts the thread. Returns the descriptor that becomes readable when a result is waiting,
// or -1 with errno.
int net_start(void);

// The account for the next connection (host:port of the IMAP server, user, App Password).
// A change closes the open connection. Copies its arguments.
void net_set_account(const char *host, int port, const char *user, const char *pass);

// Queues a job: 0, or -1 with errno (EBUSY: the queue is full).
int net_submit(const net_job_t *j);

// Next finished job, or NULL (and the pipe byte is consumed when the queue is empty).
net_result_t *net_take(void);
void net_result_free(net_result_t *r);

// Bytes written so far by the SAVE job that runs (0 when none), and a request to stop it:
// the job fails with ECANCELED and removes its file. Callable from the UI thread any time.
size_t net_progress(void);
void net_stop_job(void);

// Cancels what runs, joins the thread, frees everything.
void net_stop(void);

#endif
