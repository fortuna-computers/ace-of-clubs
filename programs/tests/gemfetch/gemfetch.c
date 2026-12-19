// gemfetch: fetch one Gemini URL with the SDK's library (task 17.19b), for the board tests
// and for trying a server by hand. No redirects are followed (the window does that).
//
//   gemfetch [-k KNOWN_FILE] URL
//
// Prints "status: NN", "meta: ...", "fingerprint: HEX" and, with -k, "trust: new|known|
// changed|expired-replaced" (new and expired-replaced are saved in KNOWN_FILE, a changed
// certificate stops the fetch), then the body of a 2x answer.
// Exit: 0 a 2x answer, 1 another status or an error (one line on stderr), 2 usage, 3 the
// certificate changed.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gemini_known.h"
#include "gemini_net.h"

typedef struct {
    const char *known_path;     // NULL without -k
    gemini_known_list list;
    gk_verdict verdict;
    int checked;
} trust_t;

static const char *verdict_name(gk_verdict v)
{
    switch (v) {
    case GK_NEW: return "new";
    case GK_KNOWN: return "known";
    case GK_CHANGED: return "changed";
    default: return "expired-replaced";
    }
}

static int trust_cb(void *ctx, const char *hostport, const ace_tls_info_t *info)
{
    trust_t *t = ctx;
    if (t->known_path == NULL)
        return 0;
    t->verdict = gemini_known_check(&t->list, hostport, info->fingerprint, (int64_t)time(NULL));
    t->checked = 1;
    if (t->verdict == GK_CHANGED)
        return -1;
    if (t->verdict == GK_NEW || t->verdict == GK_EXPIRED_REPLACED) {
        if (t->verdict == GK_EXPIRED_REPLACED)
            fprintf(stderr, "gemfetch: %s: the stored certificate had expired, taking the new one\n", hostport);
        if (gemini_known_set(&t->list, hostport, info->fingerprint, info->not_after) != 0 ||
            gemini_known_save(&t->list, t->known_path) != 0) {
            perror("gemfetch: known hosts");
            return -1;
        }
    }
    return 0;
}

typedef struct {
    size_t total;
    int cut;
    int head_done;
    const gemini_resp_t *r;
    const trust_t *t;
} out_t;

// The lines before the body; once, as soon as the body starts or the fetch ends.
static void print_head(out_t *o)
{
    if (o->head_done || o->r->tls.version[0] == '\0')
        return;
    o->head_done = 1;
    if (o->r->status > 0) {
        printf("status: %d\n", o->r->status);
        printf("meta: %s\n", o->r->meta);
    }
    printf("fingerprint: ");
    for (int i = 0; i < 32; i++)
        printf("%02x", o->r->tls.fingerprint[i]);
    printf("\n");
    if (o->t->checked)
        printf("trust: %s\n", verdict_name(o->t->verdict));
}

static int out_sink(void *ctx, const char *data, size_t n)
{
    out_t *o = ctx;
    print_head(o);
    int stop = 0;
    if (n > GEMINI_BODY_MAX - o->total) {
        n = GEMINI_BODY_MAX - o->total;
        o->cut = 1;
        stop = 1;
    }
    fwrite(data, 1, n, stdout);
    o->total += n;
    return stop;
}

int main(int argc, char **argv)
{
    const char *known = NULL, *url = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-k") == 0 && i + 1 < argc && known == NULL)
            known = argv[++i];
        else if (url == NULL && argv[i][0] != '-')
            url = argv[i];
        else
            url = NULL, i = argc;
    }
    if (url == NULL) {
        fprintf(stderr, "usage: gemfetch [-k KNOWN_FILE] URL\n");
        return 2;
    }
    gemini_url_t u;
    const char *why;
    if (gemini_url_parse(url, &u, &why) != 0) {
        fprintf(stderr, "gemfetch: %s: %s\n", url, why);
        return 1;
    }
    trust_t t = { .known_path = known };
    if (known != NULL && gemini_known_load(&t.list, known) != 0) {
        perror("gemfetch: known hosts");
        return 1;
    }
    gemini_resp_t r;
    out_t o = { .r = &r, .t = &t };
    char err[300] = "";
    int rc = gemini_fetch(&u, -1, trust_cb, &t, out_sink, &o, &r, err, sizeof err);
    print_head(&o);

    int code = 0;
    if (rc == GEMINI_UNTRUSTED) {
        fprintf(stderr, "gemfetch: %s:%d: the certificate changed\n", u.host, u.port);
        code = 3;
    } else if (rc != GEMINI_OK) {
        fprintf(stderr, "gemfetch: %s\n", err[0] != '\0' ? err : "failed");
        code = 1;
    } else if (r.status < 20 || r.status > 29) {
        fprintf(stderr, "gemfetch: %s:%d: %d %s\n", u.host, u.port, r.status, gemini_status_text(r.status));
        code = 1;
    }
    if (o.cut)
        fprintf(stderr, "gemfetch: body cut at %d bytes\n", GEMINI_BODY_MAX);
    gemini_known_free(&t.list);
    return code;
}
