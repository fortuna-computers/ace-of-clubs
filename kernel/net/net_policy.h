// The Wi-Fi module's rules, kept apart from the driver calls so they can be
// tested on the host: what a disconnect reason means, and how long to wait
// before the next try. Private to net/.
#pragma once

#include <stdbool.h>

#define NET_RETRY_FIRST_S 1
#define NET_RETRY_MAX_S   60

typedef enum {
    NET_REASON_RETRY,     // a failure or a dropped link: try again later
    NET_REASON_GIVE_UP,   // wrong password: stop until told to try again
    NET_REASON_OURS,      // we left (off, forget, a new connect): nothing to do
} net_reason_action_t;

// The driver's disconnect reason code (WIFI_REASON_*), in words for
// net_wifi_status_t.last_error, e.g. "wrong password". Unknown codes give
// "disconnected".
const char *net_reason_text(int reason);

net_reason_action_t net_reason_action(int reason);

// The wait after one of retry_s seconds: doubled, at most NET_RETRY_MAX_S.
int net_retry_next(int retry_s);
