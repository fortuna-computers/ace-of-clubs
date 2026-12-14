// Password login of telnetd (task 8.6a); see telnetd_auth.h.
#include "telnetd_auth.h"

#include <string.h>

static int due(uint32_t now, uint32_t at)
{
    return (int32_t)(now - at) >= 0;
}

void telnetd_login_init(telnetd_login_t *l, uint32_t now)
{
    memset(l, 0, sizeof *l);
    l->start = now;
}

int telnetd_secure_equal(const char *a, size_t alen, const char *b, size_t blen)
{
    size_t max = alen > blen ? alen : blen;
    unsigned diff = (unsigned)(alen ^ blen);
    for (size_t i = 0; i < max; i++) {
        unsigned ca = i < alen ? (unsigned char)a[i] : 0;
        unsigned cb = i < blen ? (unsigned char)b[i] : 0;
        diff |= ca ^ cb;
    }
    return diff == 0;
}

static telnetd_login_result_t end_of_line(telnetd_login_t *l, uint32_t now, const char *password)
{
    int ok = !l->overflow && telnetd_secure_equal(l->line, l->len, password, strlen(password));
    l->len = 0;
    l->overflow = 0;
    if (ok)
        return TELNETD_LOGIN_OK;
    if (++l->tries >= TELNETD_TRIES)
        return TELNETD_LOGIN_FAILED;
    l->paused = 1;
    l->pause_until = now + TELNETD_PAUSE_MS;
    return TELNETD_LOGIN_WRONG;
}

telnetd_login_result_t telnetd_login_feed(telnetd_login_t *l, const uint8_t *in, size_t n, uint32_t now,
                                          const char *password)
{
    if (l->paused) {
        if (!due(now, l->pause_until))
            return TELNETD_LOGIN_MORE;   // discarded
        l->paused = 0;
    }
    for (size_t i = 0; i < n; i++) {
        uint8_t b = in[i];
        int after_cr = l->after_cr;
        l->after_cr = 0;
        if (b == '\r' || (b == '\n' && !after_cr)) {
            l->after_cr = b == '\r';
            return end_of_line(l, now, password);
        }
        if ((b == '\n' || b == 0) && after_cr)
            continue;
        if (l->len < sizeof l->line)
            l->line[l->len++] = (char)b;
        else
            l->overflow = 1;
    }
    return TELNETD_LOGIN_MORE;
}

telnetd_login_result_t telnetd_login_timer(telnetd_login_t *l, uint32_t now)
{
    if ((uint32_t)(now - l->start) >= TELNETD_LOGIN_MS)
        return TELNETD_LOGIN_TIMED_OUT;
    if (l->paused && due(now, l->pause_until)) {
        l->paused = 0;
        l->after_cr = 0;
        return TELNETD_LOGIN_PROMPT;
    }
    return TELNETD_LOGIN_MORE;
}

uint32_t telnetd_login_wait_ms(const telnetd_login_t *l, uint32_t now)
{
    uint32_t left = TELNETD_LOGIN_MS - (uint32_t)(now - l->start);
    if ((int32_t)left < 0)
        left = 0;
    if (l->paused) {
        uint32_t p = l->pause_until - now;
        if ((int32_t)p < 0)
            p = 0;
        if (p < left)
            left = p;
    }
    return left;
}
