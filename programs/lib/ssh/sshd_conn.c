// SSH login (RFC 4252) and the one session channel (RFC 4254) for the server
// engine (task 14.12b2). The transport is sshd_proto.c. Who may log in is the
// program's call: the engine parses, checks signatures and keeps the books.
#include <stdio.h>
#include <string.h>

#include "monocypher.h"
#include "sshd_int.h"

static bool is(const uint8_t *p, size_t n, const char *lit)
{
    return n == strlen(lit) && memcmp(p, lit, n) == 0;
}

// ---- login ----

static int send_failure(sshd_t *s)
{
    wire_writer_t w = sd_pay_begin(s, MSG_USERAUTH_FAILURE);
    put_cstring(&w, "publickey,password");
    put_bool(&w, false);   // not a partial success
    return sd_pay_send(s, &w);
}

// A wrong login: refused, and the connection dropped at the last try.
static int failed_try(sshd_t *s)
{
    if (++s->fails >= s->opts.max_tries)
        return sshd_fail(s, DISC_NO_MORE_AUTH_METHODS, "too many authentication failures");
    return send_failure(s);
}

static int login_ok(sshd_t *s, const char *method)
{
    wire_writer_t w = sd_pay_begin(s, MSG_USERAUTH_SUCCESS);
    if (sd_pay_send(s, &w) != 0)
        return -1;
    s->st = SD_CONNECTED;
    size_t method_n = strlen(method);
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_AUTH_OK, strlen(s->user) + 1 + method_n + 1);
    if (!it)
        return -1;
    sshd_event_t *ev = sd_ev_of(it);
    ev->user = sd_ev_text(it, (const uint8_t *)s->user, strlen(s->user));
    ev->text = sd_ev_text(it, (const uint8_t *)method, method_n);
    return 0;
}

static int auth_password(sshd_t *s, wire_reader_t *r)
{
    bool change = get_bool(r);
    const uint8_t *pw;
    size_t pw_n;
    get_string(r, &pw, &pw_n);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad USERAUTH_REQUEST from client");
    if (change)
        return send_failure(s);   // changing passwords is not offered
    size_t user_n = strlen(s->user);
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_AUTH_PASSWORD, user_n + 1 + pw_n + 1);
    if (!it)
        return -1;
    sd_ev_secret(it);
    sshd_event_t *ev = sd_ev_of(it);
    ev->user = sd_ev_text(it, (const uint8_t *)s->user, user_n);
    ev->data = sd_ev_bytes(it, pw, pw_n);
    ev->len = pw_n;
    s->pend = PEND_PASSWORD;
    s->hold = true;
    return 0;
}

// The key blob must be string "ssh-ed25519" + string pk[32], and nothing else.
static bool blob_ok(const uint8_t *blob, size_t n)
{
    wire_reader_t r;
    wire_reader_init(&r, blob, n);
    const uint8_t *type, *pk;
    size_t type_n, pk_n;
    get_string(&r, &type, &type_n);
    get_string(&r, &pk, &pk_n);
    return !r.error && is(type, type_n, "ssh-ed25519") && pk_n == 32 && r.pos == n;
}

// Whether sig is the key's signature over what RFC 4252 7 says is signed.
static bool signature_ok(sshd_t *s, const uint8_t *user, size_t user_n, const uint8_t *blob, size_t blob_n,
                         const uint8_t *sig, size_t sig_n)
{
    uint8_t data[400];   // 36 + 1 + (4 + USER_MAX) + 18 + 13 + 1 + 15 + 4 + 64
    wire_writer_t w;
    wire_writer_init(&w, data, sizeof data);
    put_string(&w, s->session_id, SHA256_LEN);
    put_u8(&w, MSG_USERAUTH_REQUEST);
    put_string(&w, user, user_n);
    put_cstring(&w, "ssh-connection");
    put_cstring(&w, "publickey");
    put_bool(&w, true);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, blob, blob_n);
    if (w.error)
        return false;
    return hostkey_verify_data((kex_bytes_t){blob, blob_n}, (kex_bytes_t){sig, sig_n}, data, w.len) == 0;
}

static int auth_publickey(sshd_t *s, wire_reader_t *r, const uint8_t *user, size_t user_n)
{
    bool has_sig = get_bool(r);
    const uint8_t *alg, *blob, *sig = NULL;
    size_t alg_n, blob_n, sig_n = 0;
    get_string(r, &alg, &alg_n);
    get_string(r, &blob, &blob_n);
    if (has_sig)
        get_string(r, &sig, &sig_n);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad USERAUTH_REQUEST from client");
    if (!is(alg, alg_n, "ssh-ed25519") || !blob_ok(blob, blob_n))
        return send_failure(s);
    if (has_sig && !signature_ok(s, user, user_n, blob, blob_n, sig, sig_n))
        return failed_try(s);
    size_t user_len = strlen(s->user);
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_AUTH_KEY, user_len + 1 + blob_n + 1);
    if (!it)
        return -1;
    sshd_event_t *ev = sd_ev_of(it);
    ev->user = sd_ev_text(it, (const uint8_t *)s->user, user_len);
    ev->data = sd_ev_bytes(it, blob, blob_n);
    ev->len = blob_n;
    ev->has_sig = has_sig;
    memcpy(s->pend_blob, blob, blob_n);
    s->pend_blob_n = blob_n;
    s->pend = has_sig ? PEND_KEY_SIGNED : PEND_KEY_QUERY;
    s->hold = true;
    return 0;
}

static int got_auth_request(sshd_t *s, wire_reader_t *r)
{
    if (s->st != SD_AUTH)
        return 0;   // already logged in: RFC 4252 5.1 says to ignore it
    const uint8_t *user, *service, *method;
    size_t user_n, service_n, method_n;
    get_string(r, &user, &user_n);
    get_string(r, &service, &service_n);
    get_string(r, &method, &method_n);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad USERAUTH_REQUEST from client");
    if (!is(service, service_n, "ssh-connection")) {
        char what[64];
        sd_sanitize(what, sizeof what, service, service_n);
        return sshd_fail(s, DISC_SERVICE_NOT_AVAILABLE, "service not available: %s", what);
    }
    if (user_n > USER_MAX)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "user name too long (%zu bytes, at most %d)", user_n, USER_MAX);
    sd_sanitize(s->user, sizeof s->user, user, user_n);
    if (is(method, method_n, "password"))
        return auth_password(s, r);
    if (is(method, method_n, "publickey"))
        return auth_publickey(s, r, user, user_n);
    return send_failure(s);   // "none" (asking for the list), keyboard-interactive, anything else
}

int sshd_auth_reply(sshd_t *s, bool ok)
{
    if (s->st == SD_DEAD)
        return -1;
    if (!s->hold || s->pend == PEND_NONE)
        return 0;
    int pend = s->pend;
    s->pend = PEND_NONE;
    s->hold = s->hold_subsys;
    int rc;
    if (pend == PEND_KEY_QUERY && ok) {
        wire_writer_t w = sd_pay_begin(s, MSG_USERAUTH_PK_OK);
        put_cstring(&w, "ssh-ed25519");
        put_string(&w, s->pend_blob, s->pend_blob_n);
        rc = sd_pay_send(s, &w);
    } else if (pend == PEND_KEY_QUERY) {
        rc = send_failure(s);
    } else if (ok) {
        rc = login_ok(s, pend == PEND_PASSWORD ? "password" : "publickey");
    } else {
        rc = failed_try(s);
    }
    if (rc != 0)
        return -1;
    return sd_process(s);   // whatever the client sent meanwhile
}

// ---- the channel ----

static int send_reply(sshd_t *s, bool want_reply, bool ok)
{
    if (!want_reply)
        return 0;
    wire_writer_t w = sd_pay_begin(s, ok ? MSG_CHANNEL_SUCCESS : MSG_CHANNEL_FAILURE);
    put_u32(&w, s->peer_id);
    return sd_pay_send(s, &w);
}

static int got_open(sshd_t *s, wire_reader_t *r)
{
    const uint8_t *type;
    size_t type_n;
    get_string(r, &type, &type_n);
    uint32_t sender = get_u32(r), window = get_u32(r), max_pkt = get_u32(r);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_OPEN from client");
    if (!is(type, type_n, "session") || s->ch_open) {   // one session, nothing else (no forwarding)
        wire_writer_t w = sd_pay_begin(s, MSG_CHANNEL_OPEN_FAILURE);
        put_u32(&w, sender);
        put_u32(&w, OPEN_ADMIN_PROHIBITED);
        put_cstring(&w, "administratively prohibited");
        put_cstring(&w, "");
        return sd_pay_send(s, &w);
    }
    if (max_pkt == 0)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_OPEN from client: maximum packet size 0");
    s->ch_open = true;
    s->peer_id = sender;
    s->peer_window = window;
    s->peer_max = max_pkt;
    s->local_window = LOCAL_WINDOW;
    wire_writer_t w = sd_pay_begin(s, MSG_CHANNEL_OPEN_CONFIRMATION);
    put_u32(&w, sender);
    put_u32(&w, 0);   // our channel id
    put_u32(&w, LOCAL_WINDOW);
    put_u32(&w, LOCAL_MAXPKT);
    return sd_pay_send(s, &w);
}

static int req_pty(sshd_t *s, wire_reader_t *r, bool want_reply)
{
    const uint8_t *term;
    size_t term_n;
    get_string(r, &term, &term_n);
    uint32_t cols = get_u32(r), rows = get_u32(r);
    get_u32(r);   // pixel width and height
    get_u32(r);
    const uint8_t *modes;
    size_t modes_n;
    get_string(r, &modes, &modes_n);   // terminal modes: not used
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad pty-req from client");
    if (s->ch_pty || s->ch_started)
        return send_reply(s, want_reply, false);
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_PTY, term_n + 1);
    if (!it)
        return -1;
    sshd_event_t *ev = sd_ev_of(it);
    ev->text = sd_ev_text(it, term, term_n);
    ev->cols = (int)cols;
    ev->rows = (int)rows;
    s->ch_pty = true;
    return send_reply(s, want_reply, true);
}

// shell and exec: the engine accepts at once; the program starts the process
// on the event. cmd is NULL for a shell.
static int req_start(sshd_t *s, wire_reader_t *r, bool want_reply, bool exec)
{
    const uint8_t *cmd = NULL;
    size_t cmd_n = 0;
    if (exec)
        get_string(r, &cmd, &cmd_n);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad %s request from client", exec ? "exec" : "shell");
    if (s->ch_started || (exec && memchr(cmd, 0, cmd_n)))
        return send_reply(s, want_reply, false);
    sd_ev_t *it = sd_ev_new(s, exec ? SSHD_EV_EXEC : SSHD_EV_SHELL, cmd_n + 1);
    if (!it)
        return -1;
    if (exec)
        sd_ev_of(it)->text = (const char *)sd_ev_bytes(it, cmd, cmd_n);
    s->ch_started = true;
    return send_reply(s, want_reply, true);
}

static int req_subsystem(sshd_t *s, wire_reader_t *r, bool want_reply)
{
    const uint8_t *name;
    size_t name_n;
    get_string(r, &name, &name_n);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad subsystem request from client");
    if (s->ch_started)
        return send_reply(s, want_reply, false);
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_SUBSYSTEM, name_n + 1);
    if (!it)
        return -1;
    sd_ev_of(it)->text = sd_ev_text(it, name, name_n);
    if (want_reply) {   // the program knows whether it has this subsystem
        s->hold_subsys = true;
        s->hold = true;
    } else {
        s->ch_started = true;
    }
    return 0;
}

static int req_window(sshd_t *s, wire_reader_t *r, bool want_reply)
{
    uint32_t cols = get_u32(r), rows = get_u32(r);
    get_u32(r);
    get_u32(r);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad window-change from client");
    if (!s->ch_pty)
        return send_reply(s, want_reply, false);
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_WINDOW, 0);
    if (!it)
        return -1;
    sd_ev_of(it)->cols = (int)cols;
    sd_ev_of(it)->rows = (int)rows;
    return send_reply(s, want_reply, true);
}

static int got_channel_request(sshd_t *s, wire_reader_t *r)
{
    // The name is compared in place: a long unknown name must still get its
    // FAILURE reply, so it may not set the reader's error flag.
    const uint8_t *type;
    size_t type_n;
    get_string(r, &type, &type_n);
    bool want_reply = get_bool(r);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_REQUEST from client");
    if (is(type, type_n, "pty-req"))
        return req_pty(s, r, want_reply);
    if (is(type, type_n, "shell"))
        return req_start(s, r, want_reply, false);
    if (is(type, type_n, "exec"))
        return req_start(s, r, want_reply, true);
    if (is(type, type_n, "subsystem"))
        return req_subsystem(s, r, want_reply);
    if (is(type, type_n, "window-change"))
        return req_window(s, r, want_reply);
    return send_reply(s, want_reply, false);   // env, x11-req, auth-agent-req@openssh.com, signal, ...
}

int sshd_request_reply(sshd_t *s, bool ok)
{
    if (s->st == SD_DEAD)
        return -1;
    if (!s->hold_subsys)
        return 0;
    s->hold_subsys = false;
    s->hold = s->pend != PEND_NONE;
    if (ok)
        s->ch_started = true;
    if (send_reply(s, true, ok) != 0)
        return -1;
    return sd_process(s);
}

static int got_data(sshd_t *s, bool deliver, const uint8_t *p, size_t n)
{
    if (n > s->local_window)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "the client sent more than the window allows");
    s->local_window -= (uint32_t)n;
    if (deliver && n > 0 && !s->ch_close_sent) {
        sd_ev_t *it = sd_ev_new(s, SSHD_EV_DATA, n + 1);
        if (!it)
            return -1;
        sshd_event_t *ev = sd_ev_of(it);
        ev->data = sd_ev_bytes(it, p, n);
        ev->len = n;
    }
    if (s->local_window <= LOCAL_WINDOW / 2) {
        wire_writer_t w = sd_pay_begin(s, MSG_CHANNEL_WINDOW_ADJUST);
        put_u32(&w, s->peer_id);
        put_u32(&w, LOCAL_WINDOW - s->local_window);
        s->local_window = LOCAL_WINDOW;
        return sd_pay_send(s, &w);
    }
    return 0;
}

static int got_close(sshd_t *s)
{
    if (!s->ch_close_sent) {   // RFC 4254 5.3: answer a CLOSE with ours
        wire_writer_t w = sd_pay_begin(s, MSG_CHANNEL_CLOSE);
        put_u32(&w, s->peer_id);
        if (sd_pay_send(s, &w) != 0)
            return -1;
        s->ch_close_sent = true;
    }
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_CLOSED, 32);
    if (!it)
        return -1;
    sd_ev_of(it)->text = sd_ev_text(it, (const uint8_t *)"connection closed", 17);
    s->st = SD_CLOSED;
    return 0;
}

// Messages for our channel.
static int channel_packet(sshd_t *s, uint8_t msg, wire_reader_t *r)
{
    uint32_t id = get_u32(r);
    if (r->error || !s->ch_open || id != 0)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "message %u for unknown channel %u", msg, (unsigned)id);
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
        return r->error ? sshd_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_DATA from client") : got_data(s, true, p, n);
    case MSG_CHANNEL_EXTENDED_DATA:   // a client has no stderr: counted, dropped
        get_u32(r);
        get_string(r, &p, &n);
        return r->error ? sshd_fail(s, DISC_PROTOCOL_ERROR, "bad CHANNEL_EXTENDED_DATA from client")
                        : got_data(s, false, p, n);
    case MSG_CHANNEL_EOF:
        return sd_ev_new(s, SSHD_EV_EOF, 0) ? 0 : -1;
    case MSG_CHANNEL_CLOSE:
        return got_close(s);
    case MSG_CHANNEL_REQUEST:
        return got_channel_request(s, r);
    case MSG_CHANNEL_SUCCESS:
    case MSG_CHANNEL_FAILURE:
        return 0;   // a reply to nothing we asked
    }
    return 1;
}

int sd_conn_packet(sshd_t *s, uint8_t msg, wire_reader_t *r)
{
    if (msg == MSG_USERAUTH_REQUEST)
        return got_auth_request(s, r);
    if (s->st != SD_CONNECTED)
        return 1;
    if (msg == MSG_GLOBAL_REQUEST) {   // tcpip-forward, keepalive@openssh.com...: all refused
        const uint8_t *name;
        size_t name_n;
        get_string(r, &name, &name_n);
        if (!get_bool(r))
            return 0;
        wire_writer_t w = sd_pay_begin(s, MSG_REQUEST_FAILURE);
        return sd_pay_send(s, &w);
    }
    if (msg == MSG_CHANNEL_OPEN)
        return got_open(s, r);
    if (msg >= MSG_CHANNEL_WINDOW_ADJUST && msg <= MSG_CHANNEL_FAILURE)
        return channel_packet(s, msg, r);
    return 1;
}

// ---- the program's side of the session ----

static bool can_send(const sshd_t *s)
{
    return s->st == SD_CONNECTED && s->ch_open && !s->ch_eof_sent && !s->ch_close_sent;
}

size_t sshd_send(sshd_t *s, int stream, const uint8_t *p, size_t n)
{
    size_t done = 0;
    while (can_send(s) && done < n) {
        size_t chunk = n - done;
        if (chunk > s->peer_window)
            chunk = s->peer_window;
        if (chunk > s->peer_max)
            chunk = s->peer_max;
        if (chunk > DATA_MAX)
            chunk = DATA_MAX;
        if (chunk == 0)
            break;
        wire_writer_t w = sd_pay_begin(s, stream == 1 ? MSG_CHANNEL_EXTENDED_DATA : MSG_CHANNEL_DATA);
        put_u32(&w, s->peer_id);
        if (stream == 1)
            put_u32(&w, 1);   // SSH_EXTENDED_DATA_STDERR
        put_string(&w, p + done, chunk);
        if (sd_pay_send(s, &w) != 0)
            break;
        s->peer_window -= (uint32_t)chunk;
        done += chunk;
    }
    return done;
}

void sshd_send_eof(sshd_t *s)
{
    if (!can_send(s))
        return;
    wire_writer_t w = sd_pay_begin(s, MSG_CHANNEL_EOF);
    put_u32(&w, s->peer_id);
    if (sd_pay_send(s, &w) == 0)
        s->ch_eof_sent = true;
}

void sshd_exit_status(sshd_t *s, int status)
{
    if (s->st != SD_CONNECTED || !s->ch_open || s->ch_close_sent)
        return;
    wire_writer_t w = sd_pay_begin(s, MSG_CHANNEL_REQUEST);
    put_u32(&w, s->peer_id);
    put_cstring(&w, "exit-status");
    put_bool(&w, false);
    put_u32(&w, (uint32_t)status);
    sd_pay_send(s, &w);
}

void sshd_close_channel(sshd_t *s)
{
    if (s->st != SD_CONNECTED || !s->ch_open || s->ch_close_sent)
        return;
    wire_writer_t w = sd_pay_begin(s, MSG_CHANNEL_CLOSE);
    put_u32(&w, s->peer_id);
    if (sd_pay_send(s, &w) == 0)
        s->ch_close_sent = true;
}
