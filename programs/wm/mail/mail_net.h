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
#include "compose.h"
#include "imap_parse.h"

typedef enum {
    NJ_FOLDERS,     // LIST
    NJ_SYNC,        // SELECT, new headers, flags of the cached window, the folder's current UIDs
    NJ_MORE,        // headers of the (up to) page messages below low_uid
    NJ_TEST,        // open an IMAP session with the job's own account, log in, log out
    NJ_BODY,        // the structure, the header and the raw text part of one message (17.4c2)
    NJ_PART,        // one part, raw (an image of the message)
    NJ_SAVE,        // one attachment, decoded, into a file
    NJ_FLAGS,       // add or remove flags of one message (17.4c3)
    NJ_MOVE,        // move one message to another folder
    NJ_DELETE,      // remove one message for good (EXPUNGE)
    NJ_SEND,        // SMTP the built message, then the copy in Sent and \Answered (17.4c4)
    NJ_DRAFT,       // APPEND the built draft to the Drafts folder, then delete the older copy (17.4c5)
    NJ_ATTACH,      // one part of a message in memory, decoded (a forward's attachment); like PART, any generation
} net_kind_t;

// A message to build and send. The strings are in one block; the memory parts' data belongs to the
// Compose window, which keeps it (and cannot close) until the answer comes.
typedef struct net_send {
    compose_t c;
    char *strs;
    const char **paths;
    compose_part_t *parts;
} net_send_t;
void net_send_free(net_send_t *s);

typedef struct {
    net_kind_t kind;
    char folder[256];       // SYNC, MORE: raw name
    uint32_t uidvalidity;   // SYNC: the cache's (0: nothing cached)
    uint32_t top_uid;       // SYNC: highest and lowest cached UID (0: none)
    uint32_t low_uid;       // SYNC, MORE
    unsigned first_n;       // SYNC, MORE: how many messages to list at most
    uint32_t uid;           // BODY, PART, SAVE
    bool prefer_html;       // BODY: show the HTML part when there is one
    bool mark_seen;         // BODY: add \Seen after the fetch
    int tag;                // PART: the view's image index, echoed in the result
    unsigned gen;           // PART: net_set_generation's value when asked; an older one is not run
    char section[24];       // PART, SAVE: the part, its transfer encoding; SAVE: the file
    char encoding[24];
    char path[256];
    char flags[32];         // FLAGS: "\\Seen", "\\Flagged" (what to add or remove)
    bool add;               // FLAGS: add them (else remove)
    char dest[256];         // MOVE: the raw name of the folder it goes to
    char host[128];         // TEST: the account to try (not the one of net_set_account)
    int port;
    char user[128];
    char pass[128];
    char draft_folder[256]; // SEND: the Drafts folder holding this message's draft ("": none) ...
    uint32_t draft_uid;     // ... its UID (0: unknown) ...
    char draft_id[320];     // ... and its Message-ID (searched for when the UID is unknown)
    struct net_send *send;  // SEND, DRAFT: what to build and send. The queue owns it from net_submit (net_send_free)
    // DRAFT: send (built with draft = true and its message_id), dest (the Drafts folder), uid (the UID of the copy saved
    // before, 0: none). Its result's uid is the new copy's UID (0: the server did not say).
    // SEND also uses host, port, user, pass (the SMTP account; user is the envelope sender), folder and
    // uid (the message answered, uid 0: none; it gets \\Answered) and dest (the Sent folder for a copy, "": none).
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
    uint32_t uid;           // BODY, PART, SAVE: the job's
    int tag;                // PART: the job's
    unsigned gen;           // PART: the job's
    mime_part_t *root;      // BODY: the message's structure (shown points into it)
    const mime_part_t *shown;   // BODY: the part in raw; NULL: the message has no text part
    char *hdr;              // BODY: the header block, raw (hdr_len bytes)
    size_t hdr_len;
    char *raw;              // BODY: the shown part as sent; PART: the part, transfer encoding undone (raw_len bytes, then a NUL)
    size_t raw_len;
    bool seen_set;          // BODY: \Seen was added on the server
    size_t saved;           // SAVE: bytes written
    // SEND: err 0 and a sentence in msg when the message went but a follow-up (the copy in Sent,
    // \Answered) failed; ATTACH uses uid, tag, raw and raw_len like PART.
} net_result_t;

// Starts the thread. Returns the descriptor that becomes readable when a result is waiting,
// or -1 with errno.
int net_start(void);

// The account for the next connection (host:port of the IMAP server, user, App Password).
// A change closes the open connection. Copies its arguments.
void net_set_account(const char *host, int port, const char *user, const char *pass);

// Queues a job: 0, or -1 with errno (EBUSY: the queue is full; a SEND's `send` is not taken then).
int net_submit(const net_job_t *j);

// Next finished job (its doorbell byte is read), or NULL.
net_result_t *net_take(void);
void net_result_free(net_result_t *r);

// Part jobs asked for an older generation are answered ECANCELED without being run (the
// reader moved to another message). Callable from the UI thread any time.
void net_set_generation(unsigned gen);

// Bytes written so far by the SAVE job that runs (0 when none), and a request to stop it: the
// job fails with ECANCELED and removes its file. Callable from the UI thread any time.
size_t net_progress(void);
void net_stop_job(void);

// Cancels what runs, joins the thread, frees everything.
void net_stop(void);

#endif
