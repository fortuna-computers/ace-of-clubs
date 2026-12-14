// Host test for telnetd_auth.c.
#include <stdio.h>
#include <string.h>

#include "telnetd_auth.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define PW "secret"
static telnetd_login_t l;

static telnetd_login_result_t feed(const char *s, size_t n, uint32_t now)
{
    return telnetd_login_feed(&l, (const uint8_t *)s, n, now, PW);
}
#define FEED(lit, now) feed((lit), sizeof(lit) - 1, (now))

int main(void)
{
    // compare
    CHECK(telnetd_secure_equal("abc", 3, "abc", 3));
    CHECK(!telnetd_secure_equal("abc", 3, "abd", 3));
    CHECK(!telnetd_secure_equal("ab", 2, "abc", 3));    // a prefix
    CHECK(!telnetd_secure_equal("abcd", 4, "abc", 3));  // longer
    CHECK(!telnetd_secure_equal("", 0, "abc", 3));
    CHECK(telnetd_secure_equal("", 0, "", 0));

    // right at the 1st try, every kind of line end
    telnetd_login_init(&l, 0);
    CHECK(FEED("secre", 10) == TELNETD_LOGIN_MORE);
    CHECK(FEED("t\r", 20) == TELNETD_LOGIN_OK);
    telnetd_login_init(&l, 0);
    CHECK(FEED("secret\n", 10) == TELNETD_LOGIN_OK);
    telnetd_login_init(&l, 0);
    CHECK(FEED("secret\r\n", 10) == TELNETD_LOGIN_OK);
    telnetd_login_init(&l, 0);
    CHECK(FEED("secret\r\0", 9) == TELNETD_LOGIN_OK);

    // an empty line is a wrong try; CR LF is one line end, not two
    telnetd_login_init(&l, 0);
    CHECK(FEED("\r\n", 0) == TELNETD_LOGIN_WRONG);
    CHECK(l.tries == 1);
    CHECK(telnetd_login_timer(&l, 1999) == TELNETD_LOGIN_MORE);
    CHECK(telnetd_login_timer(&l, 2000) == TELNETD_LOGIN_PROMPT);
    CHECK(telnetd_login_timer(&l, 2001) == TELNETD_LOGIN_MORE);   // once

    // wrong, wrong, right at the 3rd try; input during the pause is discarded
    telnetd_login_init(&l, 0);
    CHECK(FEED("nope\r", 100) == TELNETD_LOGIN_WRONG);
    CHECK(FEED("secret\r", 1000) == TELNETD_LOGIN_MORE);          // in the pause
    CHECK(telnetd_login_timer(&l, 2100) == TELNETD_LOGIN_PROMPT);
    CHECK(FEED("nope2\r", 2200) == TELNETD_LOGIN_WRONG);
    CHECK(telnetd_login_timer(&l, 4200) == TELNETD_LOGIN_PROMPT);
    CHECK(FEED("secret\r", 4300) == TELNETD_LOGIN_OK);

    // 3 wrong -> FAILED
    telnetd_login_init(&l, 0);
    CHECK(FEED("a\r", 0) == TELNETD_LOGIN_WRONG);
    CHECK(telnetd_login_timer(&l, 2000) == TELNETD_LOGIN_PROMPT);
    CHECK(FEED("b\r", 2000) == TELNETD_LOGIN_WRONG);
    CHECK(telnetd_login_timer(&l, 4000) == TELNETD_LOGIN_PROMPT);
    CHECK(FEED("c\r", 4000) == TELNETD_LOGIN_FAILED);

    // 65+ bytes is wrong, even when it starts with the password, also across feeds
    telnetd_login_init(&l, 0);
    {
        char big[100];
        memset(big, 'x', sizeof big);
        memcpy(big, PW, 6);
        CHECK(feed(big, 70, 0) == TELNETD_LOGIN_MORE);
        CHECK(FEED("\r", 0) == TELNETD_LOGIN_WRONG);
        telnetd_login_init(&l, 0);
        CHECK(feed(big, 30, 0) == TELNETD_LOGIN_MORE);
        CHECK(feed(big + 30, 40, 0) == TELNETD_LOGIN_MORE);
        CHECK(FEED("\r", 0) == TELNETD_LOGIN_WRONG);
    }

    // backspace is not special: a typo is a wrong try
    telnetd_login_init(&l, 0);
    CHECK(FEED("secrex\x7f" "t\r", 0) == TELNETD_LOGIN_WRONG);

    // timeout: 60 s exactly, not at 59.999
    telnetd_login_init(&l, 5000);
    CHECK(telnetd_login_timer(&l, 5000 + 59999) == TELNETD_LOGIN_MORE);
    CHECK(telnetd_login_timer(&l, 5000 + 60000) == TELNETD_LOGIN_TIMED_OUT);
    CHECK(telnetd_login_wait_ms(&l, 5000) == 60000);
    CHECK(telnetd_login_wait_ms(&l, 5000 + 70000) == 0);
    // the clock wraps
    telnetd_login_init(&l, 0xFFFFFF00u);
    CHECK(telnetd_login_timer(&l, 0xFFFFFF00u + 59999) == TELNETD_LOGIN_MORE);
    CHECK(telnetd_login_timer(&l, 0xFFFFFF00u + 60000) == TELNETD_LOGIN_TIMED_OUT);
    // the wait is the pause when it is nearer
    telnetd_login_init(&l, 0);
    CHECK(FEED("x\r", 1000) == TELNETD_LOGIN_WRONG);
    CHECK(telnetd_login_wait_ms(&l, 1500) == 1500);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
