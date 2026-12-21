// usenet_compose: the window that writes an article (17.20d): a new post or a follow-up. A second
// top-level window of the process, one at a time; the reader goes on working. Sending is the NJ_POST
// job of usenet_net. Only the UI thread calls these.
#ifndef USENET_COMPOSE_H
#define USENET_COMPOSE_H

#include <stdbool.h>
#include <stddef.h>

#include "usenet_conf.h"
#include "usenet_net.h"

// What the window starts with (copied). NULL or "" for a field means empty.
typedef struct {
    const char *groups;             // comma separated
    bool groups_locked;             // a follow-up: the groups cannot be edited
    const char *subject;
    const char *body;               // the quote and the signature of a follow-up, or the signature
    const char *references;         // a follow-up's References; NULL for a new post
} ucompose_start_t;

// What the window needs from the app (the functions run on the UI thread).
typedef struct {
    void (*say)(const char *text);  // the main window's status line
    void (*job_submitted)(void);    // a job went to the network thread (the app counts them)
} ucompose_hooks_t;

void ucompose_init(const ucompose_hooks_t *hooks);

bool ucompose_is_open(void);

// Opens the window; conf gives the From (name and e-mail, copied). false: one is open already (it
// takes the keyboard and the status line says so) or the window could not be made.
bool ucompose_open(const usenet_conf_t *conf, const ucompose_start_t *s);

// The answer of the NJ_POST job. Success closes the window and says "Posted to ..." on the main
// status line; a failure shows the server's text in a message box and keeps everything.
void ucompose_post_done(const net_result_t *r);

// For Quit and the main window's close box: true when no article is being written, or the user
// agreed to discard it (the window is closed). false: stay.
bool ucompose_confirm_quit(void);

#endif
