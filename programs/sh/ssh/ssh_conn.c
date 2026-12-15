// SSH login (RFC 4252, keyboard-interactive RFC 4256) and the one session
// channel (RFC 4254) for the client engine. The transport is ssh_proto.c.
#include <stdio.h>
#include <string.h>

#include "monocypher.h"
#include "ssh_int.h"

// ---- login ----

static int send_auth_request(ssh_t *s, const char *method)
{
    wire_writer_t w = pay_begin(s, MSG_USERAUTH_REQUEST);
    put_cstring(&w, s->user);
    put_cstring(&w, "ssh-connection");
    put_cstring(&w, method);
    if (strcmp(method, "keyboard-interactive") == 0) {
        put_cstring(&w, "");   // language
        put_cstring(&w, "");   // submethods
    }
    return pay_send(s, &w);
}

int conn_start(ssh_t *s)
{
    wire_writer_t w = pay_begin(s, MSG_SERVICE_REQUEST);
    put_cstring(&w, "ssh-userauth");
    s->st = ST_SERVICE;
    s->tries_left = SSH_AUTH_TRIES;
    return pay_send(s, &w);
}

// The program's turn to type a password.
static int ask_password(ssh_t *s)
{
    char text[160];
    if (s->host[0])
        snprintf(text, sizeof text, "%s@%s's password: ", s->user, s->host);
    else
        snprintf(text, sizeof text, "%s's password: ", s->user);
    ev_item_t *it = ev_new(s, SSH_EV_PROMPT, strlen(text) + 3);
    if (!it)
        return -1;
    ssh_event_t *ev = ev_of(it);
    ev->name = ev_text(it, (const uint8_t *)"", 0);
    ev->instruction = ev_text(it, (const uint8_t *)"", 0);
    ev->n_prompts = 1;
    ev->prompts[0] = ev_text(it, (const uint8_t *)text, strlen(text));
    ev->echo[0] = false;
    s->method = AUTH_PASSWORD;
    s->st = ST_AUTH_ANSWER;
    return 0;
}

// Next try with the methods the server still allows.
static int start_try(ssh_t *s, const uint8_t *methods, size_t n)
{
    if (namelist_has((const char *)methods, n, "password"))
        return ask_password(s);
    if (namelist_has((const char *)methods, n, "keyboard-interactive")) {
        s->method = AUTH_KI;
        s->st = ST_AUTH_KI;
        return send_auth_request(s, "keyboard-interactive");
    }
    char list[160];
    ssh_sanitize(list, sizeof list, methods, n);
    return ssh_fail(s, DISC_NO_MORE_AUTH_METHODS, "server accepts none of our login methods: %s", list);
}

static int got_auth_failure(ssh_t *s, wire_reader_t *r)
{
    const uint8_t *methods;
    size_t n;
    get_string(r, &methods, &n);
    if (r->error)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad USERAUTH_FAILURE from server");
    if (s->st != ST_AUTH_NONE) {   // "none" only asked for the list
        if (--s->tries_left == 0)
            return ssh_fail(s, DISC_NO_MORE_AUTH_METHODS, "Permission denied");
        ev_item_t *it = ev_new(s, SSH_EV_AUTH_FAILED, 0);
        if (!it)
            return -1;
        ev_of(it)->tries_left = s->tries_left;
    }
    return start_try(s, methods, n);
}

static int got_banner(ssh_t *s, wire_reader_t *r)
{
    const uint8_t *text;
    size_t n;
    get_string(r, &text, &n);
    if (r->error)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad USERAUTH_BANNER from server");
    ev_item_t *it = ev_new(s, SSH_EV_BANNER, n + 1);
    if (!it)
        return -1;
    ev_of(it)->text = ev_text(it, text, n);
    return 0;
}

static int send_info_response(ssh_t *s, const char *const *answers, int n)
{
    wire_writer_t w = pay_begin(s, MSG_USERAUTH_INFO_RESPONSE);
    put_u32(&w, (uint32_t)s->ki_n);
    for (int i = 0; i < s->ki_n; i++)
        put_cstring(&w, i < n && answers[i] ? answers[i] : "");
    int rc = pay_send(s, &w);
    crypto_wipe(s->pay, w.len);
    return rc;
}

static int got_info_request(ssh_t *s, wire_reader_t *r)
{
    const uint8_t *name, *instr, *lang;
    size_t name_n, instr_n, lang_n;
    get_string(r, &name, &name_n);
    get_string(r, &instr, &instr_n);
    get_string(r, &lang, &lang_n);
    uint32_t count = get_u32(r);
    if (r->error)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad USERAUTH_INFO_REQUEST from server");
    if (count > SSH_MAX_PROMPTS)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "server asks %u questions (at most %d)", (unsigned)count,
                        SSH_MAX_PROMPTS);
    s->ki_n = (int)count;
    if (count == 0)
        return send_info_response(s, NULL, 0);

    // The whole request is at most one packet: room for all of it.
    ev_item_t *it = ev_new(s, SSH_EV_PROMPT, r->len + 3);
    if (!it)
        return -1;
    ssh_event_t *ev = ev_of(it);
    ev->name = ev_text(it, name, name_n);
    ev->instruction = ev_text(it, instr, instr_n);
    ev->n_prompts = (int)count;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *p;
        size_t n;
        get_string(r, &p, &n);
        ev->echo[i] = get_bool(r);
        ev->prompts[i] = ev_text(it, p, n);
    }
    if (r->error)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad USERAUTH_INFO_REQUEST from server");
    s->st = ST_AUTH_ANSWER;
    return 0;
}

int ssh_auth_answer(ssh_t *s, const char *const *answers, int n)
{
    if (s->st != ST_AUTH_ANSWER)
        return s->st == ST_DEAD ? -1 : 0;
    if (s->method == AUTH_KI) {
        s->st = ST_AUTH_KI;
        return send_info_response(s, answers, n);
    }
    wire_writer_t w = pay_begin(s, MSG_USERAUTH_REQUEST);
    put_cstring(&w, s->user);
    put_cstring(&w, "ssh-connection");
    put_cstring(&w, "password");
    put_bool(&w, false);
    put_cstring(&w, n > 0 && answers[0] ? answers[0] : "");
    s->st = ST_AUTH_PASSWORD;
    int rc = pay_send(s, &w);
    crypto_wipe(s->pay, w.len);
    return rc;
}

// ---- the channel ----

static int open_channel(ssh_t *s)
{
    wire_writer_t w = pay_begin(s, MSG_CHANNEL_OPEN);
    put_cstring(&w, "session");
    put_u32(&w, 0);   // our channel id
    put_u32(&w, LOCAL_WINDOW);
    put_u32(&w, LOCAL_MAXPKT);
    s->local_window = LOCAL_WINDOW;
    s->st = ST_CH_OPEN;
    return pay_send(s, &w);
}

static wire_writer_t channel_request(ssh_t *s, const char *type, bool want_reply)
{
    wire_writer_t w = pay_begin(s, MSG_CHANNEL_REQUEST);
    put_u32(&w, s->peer_id);
    put_cstring(&w, type);
    put_bool(&w, want_reply);
    return w;
}

static int send_exec(ssh_t *s)
{
    wire_writer_t w = channel_request(s, s->command ? "exec" : "shell", true);
    if (s->command)
        put_cstring(&w, s->command);
    s->st = ST_CH_EXEC;
    return pay_send(s, &w);
}

static int got_open_confirmation(ssh_t *s, wire_reader_t *r)
{
    get_u32(r);   // our id (we open only one)
    s->peer_id = get_u32(r);
    s->peer_window = get_u32(r);
    s->peer_max = get_u32(r);
    if (r->error || s->peer_max == 0)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_OPEN_CONFIRMATION from server");
    if (!s->pty)
        return send_exec(s);
    wire_writer_t w = channel_request(s, "pty-req", true);
    put_cstring(&w, s->term);
    put_u32(&w, (uint32_t)s->cols);
    put_u32(&w, (uint32_t)s->rows);
    put_u32(&w, 0);
    put_u32(&w, 0);
    put_string(&w, "", 1);   // terminal modes: only TTY_OP_END
    s->st = ST_CH_PTY;
    return pay_send(s, &w);
}

static int got_open_failure(ssh_t *s, wire_reader_t *r)
{
    get_u32(r);
    get_u32(r);   // reason code
    const uint8_t *text;
    size_t n;
    get_string(r, &text, &n);
    char why[160];
    ssh_sanitize(why, sizeof why, text, n);
    return ssh_fail(s, DISC_BY_APPLICATION, "the server refused the session: %s", why);
}

static int got_data(ssh_t *s, int stream, const uint8_t *p, size_t n)
{
    if (n > s->local_window)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "the server sent more than the window allows");
    s->local_window -= (uint32_t)n;
    if (stream >= 0 && n > 0) {
        ev_item_t *it = ev_new(s, SSH_EV_DATA, n);
        if (!it)
            return -1;
        ssh_event_t *ev = ev_of(it);
        ev->stream = stream;
        ev->data = ev_bytes(it, p, n);
        ev->len = n;
    }
    if (s->local_window <= LOCAL_WINDOW / 2) {
        wire_writer_t w = pay_begin(s, MSG_CHANNEL_WINDOW_ADJUST);
        put_u32(&w, s->peer_id);
        put_u32(&w, LOCAL_WINDOW - s->local_window);
        s->local_window = LOCAL_WINDOW;
        return pay_send(s, &w);
    }
    return 0;
}

static int got_channel_request(ssh_t *s, wire_reader_t *r)
{
    // The name is compared in place: a long unknown name must still get its
    // FAILURE reply, so it may not set the reader's error flag.
    const uint8_t *type;
    size_t type_n;
    get_string(r, &type, &type_n);
    bool want_reply = get_bool(r);
    if (!r->error && type_n == 11 && memcmp(type, "exit-status", 11) == 0) {
        uint32_t status = get_u32(r);
        ev_item_t *it = ev_new(s, SSH_EV_EXIT, 0);
        if (!it)
            return -1;
        ev_of(it)->status = (int)status;
        return 0;
    }
    if (!r->error && type_n == 11 && memcmp(type, "exit-signal", 11) == 0) {
        const uint8_t *name;
        size_t n;
        get_string(r, &name, &n);
        ev_item_t *it = ev_new(s, SSH_EV_EXIT, n + 1);
        if (!it)
            return -1;
        ev_of(it)->status = 255;
        ev_of(it)->signal = ev_text(it, name, n);
        return 0;
    }
    if (!want_reply)
        return 0;
    wire_writer_t w = pay_begin(s, MSG_CHANNEL_FAILURE);
    put_u32(&w, s->peer_id);
    return pay_send(s, &w);
}

static int got_close(ssh_t *s)
{
    wire_writer_t w = pay_begin(s, MSG_CHANNEL_CLOSE);
    put_u32(&w, s->peer_id);
    if (pay_send(s, &w) != 0 || send_disconnect(s, DISC_BY_APPLICATION, "disconnected by user") != 0)
        return -1;
    ev_item_t *it = ev_new(s, SSH_EV_CLOSED, 32);
    if (!it)
        return -1;
    ev_of(it)->text = ev_text(it, (const uint8_t *)"connection closed", 17);
    s->st = ST_CLOSED;
    return 0;
}

// Messages for our open channel (after the confirmation).
static int channel_packet(ssh_t *s, uint8_t msg, wire_reader_t *r)
{
    uint32_t id = get_u32(r);
    if (r->error || id != 0)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "message %u for unknown channel %u", msg, (unsigned)id);
    const uint8_t *p;
    size_t n;
    switch (msg) {
    case MSG_CHANNEL_WINDOW_ADJUST: {
        uint32_t add = get_u32(r);
        s->peer_window = add > UINT32_MAX - s->peer_window ? UINT32_MAX : s->peer_window + add;
        return 0;
    }
    case MSG_CHANNEL_DATA:
        get_string(r, &p, &n);
        return r->error ? ssh_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_DATA from server") : got_data(s, 0, p, n);
    case MSG_CHANNEL_EXTENDED_DATA: {
        uint32_t type = get_u32(r);
        get_string(r, &p, &n);
        if (r->error)
            return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_EXTENDED_DATA from server");
        return got_data(s, type == 1 ? 1 : -1, p, n);   // other types: counted, dropped
    }
    case MSG_CHANNEL_EOF:
        return 0;
    case MSG_CHANNEL_CLOSE:
        return got_close(s);
    case MSG_CHANNEL_REQUEST:
        return got_channel_request(s, r);
    case MSG_CHANNEL_SUCCESS:
    case MSG_CHANNEL_FAILURE:
        if (s->st == ST_CH_PTY && msg == MSG_CHANNEL_SUCCESS)
            return send_exec(s);
        if (s->st == ST_CH_PTY)
            return ssh_fail(s, DISC_BY_APPLICATION, "the server refused a pty");
        if (s->st == ST_CH_EXEC && msg == MSG_CHANNEL_FAILURE)
            return ssh_fail(s, DISC_BY_APPLICATION, s->command ? "the server refused the command"
                                                               : "the server refused a shell");
        if (s->st == ST_CH_EXEC) {
            s->st = ST_SESSION;
            return ev_new(s, SSH_EV_READY, 0) ? 0 : -1;
        }
        return 0;   // a reply to nothing we asked: ignored
    }
    return 1;
}

int conn_packet(ssh_t *s, uint8_t msg, wire_reader_t *r)
{
    if (msg == MSG_GLOBAL_REQUEST) {
        const uint8_t *name;
        size_t name_n;
        get_string(r, &name, &name_n);   // the name is not used: every global request is refused
        (void)name;
        (void)name_n;
        if (!get_bool(r))
            return 0;
        wire_writer_t w = pay_begin(s, MSG_REQUEST_FAILURE);
        return pay_send(s, &w);
    }
    switch (s->st) {
    case ST_SERVICE:
        if (msg != MSG_SERVICE_ACCEPT)
            break;
        s->st = ST_AUTH_NONE;
        return send_auth_request(s, "none");
    case ST_AUTH_NONE:
    case ST_AUTH_ANSWER:
    case ST_AUTH_PASSWORD:
    case ST_AUTH_KI:
        if (msg == MSG_USERAUTH_BANNER)
            return got_banner(s, r);
        if (msg == MSG_USERAUTH_SUCCESS && s->st != ST_AUTH_ANSWER)
            return open_channel(s);
        if (msg == MSG_USERAUTH_FAILURE && s->st != ST_AUTH_ANSWER)
            return got_auth_failure(s, r);
        if (msg == MSG_USERAUTH_INFO_REQUEST && s->st == ST_AUTH_PASSWORD)
            return ssh_fail(s, DISC_BY_APPLICATION, "the server wants a new password: not supported");
        if (msg == MSG_USERAUTH_INFO_REQUEST && s->st == ST_AUTH_KI)
            return got_info_request(s, r);
        break;
    case ST_CH_OPEN:
        if (msg == MSG_CHANNEL_OPEN_CONFIRMATION)
            return got_open_confirmation(s, r);
        if (msg == MSG_CHANNEL_OPEN_FAILURE)
            return got_open_failure(s, r);
        break;
    case ST_CH_PTY:
    case ST_CH_EXEC:
    case ST_SESSION:
        if (msg >= MSG_CHANNEL_WINDOW_ADJUST && msg <= MSG_CHANNEL_FAILURE)
            return channel_packet(s, msg, r);
        break;
    default:
        break;
    }
    return 1;
}

// ---- the program's side of the session ----

size_t ssh_send(ssh_t *s, const uint8_t *p, size_t n)
{
    size_t done = 0;
    while (s->st == ST_SESSION && !s->sent_eof && done < n) {
        size_t chunk = n - done;
        if (chunk > s->peer_window)
            chunk = s->peer_window;
        if (chunk > s->peer_max)
            chunk = s->peer_max;
        if (chunk > DATA_MAX)
            chunk = DATA_MAX;
        if (chunk == 0)
            break;
        wire_writer_t w = pay_begin(s, MSG_CHANNEL_DATA);
        put_u32(&w, s->peer_id);
        put_string(&w, p + done, chunk);
        if (pay_send(s, &w) != 0)
            break;
        s->peer_window -= (uint32_t)chunk;
        done += chunk;
    }
    return done;
}

void ssh_send_eof(ssh_t *s)
{
    if (s->st != ST_SESSION || s->sent_eof)
        return;
    wire_writer_t w = pay_begin(s, MSG_CHANNEL_EOF);
    put_u32(&w, s->peer_id);
    if (pay_send(s, &w) == 0)
        s->sent_eof = true;
}

void ssh_window_change(ssh_t *s, int cols, int rows)
{
    if (s->st != ST_SESSION || !s->pty)
        return;
    wire_writer_t w = channel_request(s, "window-change", false);
    put_u32(&w, (uint32_t)cols);
    put_u32(&w, (uint32_t)rows);
    put_u32(&w, 0);
    put_u32(&w, 0);
    pay_send(s, &w);
}
