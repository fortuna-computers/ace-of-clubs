// Password login of telnetd (task 8.6a), without I/O. Host-tested.
// The caller owns the clock (milliseconds, wrapping) and the socket: it sends
// the texts below, calls telnetd_login_timer on every pass of its loop (before
// feeding bytes) and closes the connection on FAILED or TIMED_OUT.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define TELNETD_PASSWORD_MAX 64      // longer lines are always wrong
#define TELNETD_TRIES        3
#define TELNETD_PAUSE_MS     2000    // after a wrong try, input is discarded
#define TELNETD_LOGIN_MS     60000   // from connect to a correct password

#define TELNETD_TXT_BANNER  "Ace of Clubs telnet\r\n"
#define TELNETD_TXT_PROMPT  "Password: "
#define TELNETD_TXT_WRONG   "\r\nLogin incorrect\r\n"
#define TELNETD_TXT_TIMEOUT "\r\ntimed out\r\n"

typedef enum {
    TELNETD_LOGIN_MORE,       // nothing to do yet
    TELNETD_LOGIN_OK,         // correct password: start the shell
    TELNETD_LOGIN_WRONG,      // send TXT_WRONG; TXT_PROMPT follows when the timer says PROMPT
    TELNETD_LOGIN_FAILED,     // third wrong try: send TXT_WRONG and close
    TELNETD_LOGIN_PROMPT,     // (timer) the pause is over: send TXT_PROMPT
    TELNETD_LOGIN_TIMED_OUT,  // (timer) send TXT_TIMEOUT and close
} telnetd_login_result_t;

typedef struct {
    char line[TELNETD_PASSWORD_MAX];
    uint8_t len, overflow, after_cr, tries, paused;
    uint32_t start, pause_until;
} telnetd_login_t;

void telnetd_login_init(telnetd_login_t *l, uint32_t now);

// Keyboard bytes (a line ends at CR or LF; the LF or NUL after a CR is skipped).
// Stops at the first end of line: the bytes after it are dropped.
telnetd_login_result_t telnetd_login_feed(telnetd_login_t *l, const uint8_t *in, size_t n, uint32_t now,
                                          const char *password);

// TIMED_OUT, PROMPT (once, when the pause ends) or MORE.
telnetd_login_result_t telnetd_login_timer(telnetd_login_t *l, uint32_t now);

// Milliseconds until the timer has something to say (never negative).
uint32_t telnetd_login_wait_ms(const telnetd_login_t *l, uint32_t now);

// Equal strings, in time that depends on the longer length only.
int telnetd_secure_equal(const char *a, size_t alen, const char *b, size_t blen);
