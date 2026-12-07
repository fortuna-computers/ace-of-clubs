// NTP's hooks into the Wi-Fi module (net_wifi.c). Private to net/.
#pragma once

// Read the settings and start the SNTP client. Called by net_init once the
// network stack is up; the client asks again when the link has an address.
void net_ntp_start(void);

// The link got an address: ask the server now.
void net_ntp_link_up(void);
