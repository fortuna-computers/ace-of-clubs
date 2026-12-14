// The public IP lookup (task 9.18c): a thread that GETs [wm] public_ip_url over
// plain HTTP while Wi-Fi is connected, so the WM never blocks on the network.
// The thread never draws; the monitor panel reads the result each second
// (wm_pubip_get). The rules (URL, request, answer) are wm_pubip_parse.c's.
#include "wm.h"

#include <netdb.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "wm_pubip_parse.h"

#define OK_AFTER_S (10 * 60)      // a good answer is looked up again after 10 min
#define RETRY_AFTER_S 60          // a failure after 1 min
#define TIMEOUT_S 5

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static bool started;
static bool wanted;               // Wi-Fi is connected and a URL is set
static bool url_ok;
static pubip_url url;
static char ip[16];               // "" when unknown
static int countdown;             // seconds to the next lookup; 0: now
static bool failed_logged;
static int generation;            // bumped when the URL changes or the link drops

static bool lookup(const pubip_url *u, char out[16])
{
    char port[8], req[256], resp[512];
    snprintf(port, sizeof port, "%d", u->port);
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res;
    if (getaddrinfo(u->host, port, &hints, &res) != 0)
        return false;
    int fd = socket(res->ai_family, res->ai_socktype, 0);
    bool ok = false;
    if (fd >= 0) {
        struct timeval tv = { TIMEOUT_S, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        if (connect(fd, res->ai_addr, res->ai_addrlen) == 0 &&
            pubip_request(u, req, sizeof req) && send(fd, req, strlen(req), 0) > 0) {
            size_t n = 0;
            ssize_t r;
            while (n < sizeof resp && (r = recv(fd, resp + n, sizeof resp - n, 0)) > 0)
                n += (size_t)r;
            ok = pubip_response(resp, n, out);
        }
        close(fd);
    }
    freeaddrinfo(res);
    return ok;
}

static void *thread_main(void *arg)
{
    (void)arg;
    for (;;) {
        sleep(1);
        pthread_mutex_lock(&lock);
        bool go = wanted && url_ok && --countdown <= 0;
        pubip_url u = url;
        int gen = generation;
        pthread_mutex_unlock(&lock);
        if (!go)
            continue;
        char got[16] = "";
        bool ok = lookup(&u, got);
        pthread_mutex_lock(&lock);
        if (gen == generation) {   // not stale: the URL or the link changed meanwhile
            snprintf(ip, sizeof ip, "%s", ok ? got : "");
            countdown = ok ? OK_AFTER_S : RETRY_AFTER_S;
        }
        pthread_mutex_unlock(&lock);
        if (!ok && !failed_logged)   // once per run of failures, not every minute
            fprintf(stderr, "wm: public ip lookup of %s failed\n", u.host);
        failed_logged = !ok;
    }
    return NULL;
}

// The URL from the theme's reload; "" or a bad one turns the lookup off.
void wm_pubip_set_url(const char *s)
{
    pubip_url u;
    bool ok = s[0] != '\0' && pubip_url_parse(s, &u);
    if (s[0] != '\0' && !ok)
        fprintf(stderr, "wm: public_ip_url \"%s\": only http://host[:port]/path is accepted\n", s);
    pthread_mutex_lock(&lock);
    if (ok != url_ok || (ok && memcmp(&u, &url, sizeof u) != 0)) {
        generation++;
        ip[0] = '\0';
        countdown = 0;
    }
    url_ok = ok;
    if (ok)
        url = u;
    pthread_mutex_unlock(&lock);
}

// Wi-Fi up (look up now, then every 10 min) or down (forget the address).
void wm_pubip_set_connected(bool connected)
{
    pthread_mutex_lock(&lock);
    if (connected && !wanted)
        countdown = 0;
    if (!connected && wanted) {
        generation++;
        ip[0] = '\0';
    }
    wanted = connected;
    bool start = connected && !started;
    pthread_mutex_unlock(&lock);
    if (start) {
        pthread_t t;
        if (pthread_create(&t, NULL, thread_main, NULL) == 0) {
            pthread_detach(t);
            started = true;
        } else {
            fprintf(stderr, "wm: public ip thread not started\n");
        }
    }
}

// The address, or "" while unknown.
void wm_pubip_get(char out[16])
{
    pthread_mutex_lock(&lock);
    memcpy(out, ip, sizeof ip);
    pthread_mutex_unlock(&lock);
}
