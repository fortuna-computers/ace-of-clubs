// mail_compose: the Compose window of the mail client (17.4c4). A second top-level window of the
// process, one at a time; the main window goes on working. Sending is the SEND job of mail_net.
// Only the UI thread calls these.
#ifndef MAIL_COMPOSE_H
#define MAIL_COMPOSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mail_conf.h"
#include "mail_net.h"

// What the window starts with (copied). NULL or "" for a field means empty.
typedef struct {
    const char *to, *cc, *subject, *body;
    const char *in_reply_to, *references;   // a reply's threading headers
    const char *answer_folder;              // raw name of the folder of the message answered ...
    uint32_t answer_uid;                    // ... and its UID (0: not a reply): it gets \Answered
    uint32_t draft_uid;                     // a draft opened from the Drafts folder: its UID (0: a new message) ...
    const char *draft_id;                   // ... and its Message-ID (saved again under the same one)
} compose_start_t;

// What the window needs from the app (the functions run on the UI thread).
typedef struct {
    void (*say)(const char *text);          // the main window's status line
    void (*job_submitted)(void);            // a job went to the network thread (the app counts them)
    void (*quit)(void);                     // the user chose to save a draft and quit: the save is done
} compose_hooks_t;

void compose_init(const compose_hooks_t *hooks);

// The account used for the next message: the settings, the password and the raw name of the
// Sent and Drafts folders (NULL: the server has none; without Drafts there is no Save draft). Copied.
void compose_set_account(const mail_conf_t *conf, const char *pass, const char *sent_folder, const char *drafts_folder);

bool compose_is_open(void);

// Opens the window. false: one is open already (it takes the keyboard and the status line says
// so) or the window could not be made.
bool compose_open(const compose_start_t *s);

// A forward waits for one of the original's attachments: the tag for its NJ_ATTACH job
// (job.tag, job.gen = compose_serial()), or -1 when the window has no room.
int compose_expect_attachment(const char *name, const char *type);
unsigned compose_serial(void);

// The answers of NJ_ATTACH, NJ_SEND and NJ_DRAFT jobs. The first takes r->raw. The second closes the
// window on success and says "Sent to ..." on the status line; a failure shows the error and
// keeps everything. The third remembers the draft's UID; if the user was closing, it closes.
void compose_attachment_done(net_result_t *r);
void compose_send_done(const net_result_t *r);
void compose_draft_done(const net_result_t *r);

// For Quit and the main window's close box: true when no message is being written, or the user
// agreed to discard it (and the window is closed). false: stay (also when the user chose to save a
// draft: hooks.quit runs when the save is done).
bool compose_confirm_quit(void);

// Frees what the window holds. After net_stop (the network thread may still read the attachments).
void compose_free(void);

#endif
