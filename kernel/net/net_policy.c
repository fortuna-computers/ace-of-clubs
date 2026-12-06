// Disconnect reasons and the retry wait (net_policy.h). The codes are the
// Wi-Fi driver's WIFI_REASON_* values, written as numbers so this file
// builds on the host; net_wifi.c checks them against the driver's names.
#include "net_policy.h"

#include <stddef.h>

typedef struct {
    int reason;
    const char *text;
    net_reason_action_t action;
} reason_row_t;

static const reason_row_t reasons[] = {
    {   2, "authentication expired",     NET_REASON_RETRY   },  // AUTH_EXPIRE
    {   3, "the network let us go",      NET_REASON_RETRY   },  // AUTH_LEAVE
    {   4, "dropped for inactivity",     NET_REASON_RETRY   },  // DISASSOC_DUE_TO_INACTIVITY
    {   5, "network full",               NET_REASON_RETRY   },  // ASSOC_TOOMANY
    {   8, "left the network",           NET_REASON_OURS    },  // ASSOC_LEAVE
    {  15, "wrong password",             NET_REASON_GIVE_UP },  // 4WAY_HANDSHAKE_TIMEOUT
    {  23, "authentication failed",      NET_REASON_GIVE_UP },  // 802_1X_AUTH_FAILED
    {  39, "timeout",                    NET_REASON_RETRY   },  // TIMEOUT
    { 200, "signal lost",                NET_REASON_RETRY   },  // BEACON_TIMEOUT
    { 201, "network not found",          NET_REASON_RETRY   },  // NO_AP_FOUND
    { 202, "wrong password",             NET_REASON_GIVE_UP },  // AUTH_FAIL
    { 203, "association failed",         NET_REASON_RETRY   },  // ASSOC_FAIL
    { 204, "wrong password",             NET_REASON_GIVE_UP },  // HANDSHAKE_TIMEOUT
    { 205, "connection failed",          NET_REASON_RETRY   },  // CONNECTION_FAIL
    { 210, "security not supported",     NET_REASON_RETRY   },  // NO_AP_FOUND_W_COMPATIBLE_SECURITY
    { 211, "security not supported",     NET_REASON_RETRY   },  // NO_AP_FOUND_IN_AUTHMODE_THRESHOLD
};

static const reason_row_t *find(int reason)
{
    for (size_t i = 0; i < sizeof reasons / sizeof reasons[0]; i++)
        if (reasons[i].reason == reason)
            return &reasons[i];
    return NULL;
}

const char *net_reason_text(int reason)
{
    const reason_row_t *row = find(reason);
    return row != NULL ? row->text : "disconnected";
}

net_reason_action_t net_reason_action(int reason)
{
    const reason_row_t *row = find(reason);
    return row != NULL ? row->action : NET_REASON_RETRY;
}

int net_retry_next(int retry_s)
{
    if (retry_s < NET_RETRY_FIRST_S)
        return NET_RETRY_FIRST_S;
    return retry_s >= NET_RETRY_MAX_S / 2 ? NET_RETRY_MAX_S : retry_s * 2;
}
