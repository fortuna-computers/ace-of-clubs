// Networking: Wi-Fi in station mode (task 8.1), on ESP-IDF's Wi-Fi driver
// and lwIP. Programs reach it through <ace/wifi.h> (proc_ace_wifi.c).
//
// One remembered network, kept by the Wi-Fi driver in its own NVS storage.
// Two settings in config (config.h), read at boot:
//   wifi.enabled   "no" keeps the radio off across boots (net_wifi_off)
//   wifi.hostname  the name DHCP announces (default "ace-of-clubs")
// Connecting never blocks the caller: net_wifi_connect starts it, and
// net_wifi_status shows how it goes. A dropped link or a failed try is
// retried after 1, 2, 4... up to 60 s, forever, except after a wrong
// password (until the next net_wifi_connect, net_wifi_on or boot).
// State changes are logged on the debug console (tag "net").
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "esp_err.h"

#define NET_SSID_MAX         32
#define NET_PASSWORD_MIN     8     // WPA/WPA2/WPA3 passphrase limits;
#define NET_PASSWORD_MAX     63    //   "" is an open network
#define NET_ERROR_MAX        31
#define NET_SCAN_MAX         32    // networks kept from one scan
#define NET_HOSTNAME_DEFAULT "ace-of-clubs"

typedef enum {
    NET_WIFI_OFF,          // radio stopped (wifi.enabled = no, or net_wifi_off)
    NET_WIFI_IDLE,         // radio on, not trying: no network saved, or gave up
    NET_WIFI_CONNECTING,   // trying, or waiting to retry
    NET_WIFI_CONNECTED,    // has an IP address
} net_wifi_state_t;

typedef struct {
    net_wifi_state_t state;
    char ssid[NET_SSID_MAX + 1];         // the saved network; "" when none
    int rssi;                            // dBm; 0 unless connected
    int channel;                         // 0 unless connected
    uint8_t mac[6];                      // the board's station MAC
    uint32_t ip, netmask, gateway, dns;  // network byte order; 0 unless connected
    char last_error[NET_ERROR_MAX + 1];  // why the last try failed; "" after success
} net_wifi_status_t;

typedef struct {
    char ssid[NET_SSID_MAX + 1];         // "" for a hidden network
    int rssi;                            // dBm
    int channel;
    bool secured;                        // needs a password
} net_wifi_ap_t;

// Errors common to the calls below: ESP_ERR_INVALID_STATE when net_init
// failed or wasn't called. Where a call saves wifi.enabled, a failed save
// returns config_set's error (ESP_ERR_NOT_FOUND: no card) after the radio
// has switched anyway.

// The host name: the wifi.hostname setting, or NET_HOSTNAME_DEFAULT when it
// is unset or empty. Used for DHCP and by gethostname. size should be
// CONFIG_VALUE_MAX + 1 (config.h); a shorter buffer may cut the name.
void net_hostname(char *out, size_t size);

// Start the stack at boot: NVS, the network interface, the Wi-Fi driver,
// and the radio unless wifi.enabled is "no"; connects to the saved network,
// if any, in the background. Call after the SD card is mounted, so the
// card's settings count. Returns at once.
esp_err_t net_init(void);

// Save ssid and password (NULL or "" for an open network) as the network
// to use, turn Wi-Fi on (wifi.enabled = yes) and start connecting.
// ESP_ERR_INVALID_ARG: ssid NULL, "" or over NET_SSID_MAX bytes, password
// not "" and outside NET_PASSWORD_MIN..MAX. ESP_ERR_NOT_FOUND: connecting,
// but wifi.enabled could not be saved (no card): it won't last a reboot.
esp_err_t net_wifi_connect(const char *ssid, const char *password);

// Turn the radio on and connect to the saved network, if any; also retries
// after a wrong password. Saves wifi.enabled = yes.
// ESP_ERR_NOT_FOUND: on, but the setting could not be saved (as above).
esp_err_t net_wifi_on(void);

// Turn the radio off, so it stays off across boots (wifi.enabled = no).
// ESP_ERR_NOT_FOUND: off, but the setting could not be saved.
esp_err_t net_wifi_off(void);

// Turn the radio off for a shutdown (proc_system_shutdown), leaving wifi.enabled
// as the user set it for the next boot.
esp_err_t net_wifi_stop(void);

// Erase the saved network and drop the link; the radio stays as it is.
esp_err_t net_wifi_forget(void);

// Look for networks (about 2 s) and copy up to max of them into aps,
// strongest first; *count is how many were found (at most NET_SCAN_MAX are
// kept), which may be more than max. Holds no lock while it waits: every
// 100 ms it calls check (if not NULL), which may end the calling task, or
// return false to give up (ESP_ERR_TIMEOUT). ESP_ERR_WIFI_NOT_STARTED: Wi-Fi is off.
// ESP_ERR_WIFI_STATE: busy (another scan, or a connect in progress).
esp_err_t net_wifi_scan(net_wifi_ap_t *aps, int max, int *count, bool (*check)(void));

// A copy of the current state.
esp_err_t net_wifi_status(net_wifi_status_t *st);

// Sockets (task 8.8): thin wrappers over lwIP's BSD sockets (net_sock.c),
// for the socket file kind (file.h) and the calls programs get
// (proc_sock.c). Nothing outside net/ includes lwIP's socket headers: the
// structs here are the SDK's (sdk/include/sys/socket.h, netdb.h), which
// have lwIP's layout (net_abi.h). s is lwIP's socket number.
//
// Every socket is non-blocking inside lwIP, from its creation: no call
// here ever waits (except the name lookups). -EAGAIN (or -EINPROGRESS from
// connect) means "not now"; the waiting is the caller's, so a kill never
// finds a task waiting inside lwIP. Errors are -errno.
#include <stddef.h>
#include <sys/types.h>

struct sockaddr;
struct msghdr;
struct addrinfo;
struct hostent;

// A new socket (lwIP's socket(); type without SOCK_NONBLOCK): its number,
// or -errno (-ENFILE when all CONFIG_LWIP_MAX_SOCKETS are taken).
int net_sock_open(int domain, int type, int protocol);
int net_sock_close(int s);
int net_sock_bind(int s, const struct sockaddr *addr, uint32_t len);
int net_sock_listen(int s, int backlog);
// A connection waiting on listening socket s: its new socket (non-blocking
// too), or -EAGAIN when none waits.
int net_sock_accept(int s, struct sockaddr *addr, uint32_t *len);
// Start connecting: 0 (done at once), -EINPROGRESS (going on: s becomes
// writable when it ends; net_sock_error tells how), or -errno.
int net_sock_connect(int s, const struct sockaddr *addr, uint32_t len);
int net_sock_shutdown(int s, int how);
// to NULL: send. Bytes taken (maybe fewer than len), or -errno.
ssize_t net_sock_sendto(int s, const void *buf, size_t len, int flags,
                        const struct sockaddr *to, uint32_t tolen);
// from NULL: recv. Bytes read, 0 at end of stream, or -errno.
ssize_t net_sock_recvfrom(int s, void *buf, size_t len, int flags,
                          struct sockaddr *from, uint32_t *fromlen);
ssize_t net_sock_sendmsg(int s, const struct msghdr *msg, int flags);
ssize_t net_sock_recvmsg(int s, struct msghdr *msg, int flags);
int net_sock_getopt(int s, int level, int name, void *value, uint32_t *len);
int net_sock_setopt(int s, int level, int name, const void *value, uint32_t len);
// The local (peer false) or remote address.
int net_sock_name(int s, bool peer, struct sockaddr *addr, uint32_t *len);
// The pending error (SO_ERROR, cleared): 0 or -errno.
int net_sock_error(int s);
// Bytes a read would get now (FIONREAD), or -errno.
int net_sock_pending(int s);
// What s is ready for now: poll() bits (POLLIN, POLLOUT, POLLERR, ...).
short net_sock_poll(int s, short events);

// Name lookups (lwIP's DNS client; they wait, a few seconds at most).
// getaddrinfo's result is copied into one block from alloc (the calling
// process's memory), so free(*res) frees it all; lwIP's own is freed at
// once. Returns 0 or an EAI_* code (netdb.h).
int net_getaddrinfo(const char *node, const char *service, const struct addrinfo *hints,
                    void *(*alloc)(size_t), struct addrinfo **res);
// gethostbyname_r: the result in *out, pointing into buf. 0, or -ENOENT
// (not found), -ERANGE (buf too small).
int net_gethostbyname(const char *name, struct hostent *out, char *buf, size_t size);

// Address text (pure functions).
int net_inet_pton(int af, const char *src, void *dst);   // 1, 0 (bad text), -EAFNOSUPPORT
int net_inet_ntop(int af, const void *src, char *dst, uint32_t size);   // 0, -ENOSPC, -EAFNOSUPPORT
bool net_inet_aton(const char *cp, uint32_t *addr);   // inet_aton's forms ("10.1"); network order

// NTP (task 8.3): the clock is set from an NTP server with ESP-IDF's SNTP
// client. The chip and the system clock hold UTC (clock.h), so the
// answer goes to clock_set() as it is; clock.utc_offset only sets the zone.
// Settings (config.h), read at boot and again by net_ntp_sync:
//   clock.utc_offset  "+HH:MM" or "-HH:MM", -12:00..+14:00; unset or invalid:
//                     UTC (NTP works either way; an invalid one is in last_error)
//   ntp.enabled       "no" turns it off (default yes)
//   ntp.server        one server name (default pool.ntp.org)
//   ntp.interval      seconds between syncs, at least 15 (default 3600)
// A sync happens each time Wi-Fi gets an address, then every interval. The
// clock is always stepped, never slewed, so it may move backwards.
#define NET_NTP_SERVER_MAX 63
#define NET_NTP_ERROR_MAX  127

typedef enum {
    NET_NTP_OFF,         // ntp.enabled = no
    NET_NTP_NO_OFFSET,   // no longer used (unset means UTC); kept so the numbers do not move
    NET_NTP_WAITING,     // no answer since boot or since the last net_ntp_sync
    NET_NTP_SYNCED,      // an answer was applied since then
} net_ntp_state_t;

typedef struct {
    net_ntp_state_t state;
    char server[NET_NTP_SERVER_MAX + 1];
    int utc_offset_min;                       // minutes east of UTC; 0 when none
    uint32_t interval_s;
    time_t last_sync;                         // UTC; 0 = never
    int64_t last_step_ms;                     // NTP time minus the clock, before the step
    char last_error[NET_NTP_ERROR_MAX + 1];   // "" or what went wrong
} net_ntp_status_t;

// Read the settings again and ask the server now (returns at once; the
// answer shows in net_ntp_status). Sets the state to WAITING or OFF. ESP_ERR_INVALID_STATE when net_init failed or wasn't called.
esp_err_t net_ntp_sync(void);

// A copy of the current state. ESP_ERR_INVALID_STATE as above.
esp_err_t net_ntp_status(net_ntp_status_t *st);

// TLS (task 8.11): client sessions on a connected TCP socket, with
// ESP-IDF's mbedTLS (net_tls.c; nothing outside net/ includes its headers).
// The socket file kind (file_sock.c) owns a session and drives it; the
// calls here never wait: -EAGAIN means "not now, the socket isn't ready",
// as net_sock_*'s. A session's calls are serialized by its own lock, so
// threads sharing the fd may use it at once. At most NET_TLS_MAX sessions
// exist at a time, system-wide; each takes ~45 KB of PSRAM.
#define NET_TLS_MAX 12

typedef struct net_tls net_tls_t;

typedef struct net_tls_opts {
    const char *hostname;   // SNI and the certificate check; NULL only with no_verify
    const char *ca_pem;     // trusted CAs in PEM, '\0'-terminated, replacing
                            //   the built-in bundle; NULL: the bundle
    size_t ca_len;          // strlen(ca_pem) + 1
    bool no_verify;         // skip the certificate check
} net_tls_opts_t;

typedef struct net_tls_info {
    char version[16];       // "TLSv1.3"
    char cipher[64];
    char subject[128];      // the peer certificate's subject DN ("" if none)
    char issuer[128];
    int64_t not_after;      // its expiry (UTC seconds); 0 if none
    bool verified;
    uint8_t fingerprint[32]; // SHA-256 of the peer certificate's DER; zero if none
} net_tls_info_t;

// A new client session on lwIP socket s (connected TCP), ready for
// net_tls_handshake. -ENFILE (NET_TLS_MAX open), -ENOMEM, -EIO (ca_pem
// holds no usable certificate; err says so), -EINVAL.
int net_tls_new(int s, const net_tls_opts_t *opts, net_tls_t **out, char *err, size_t errlen);

// One step of the handshake: 0 when done, -EAGAIN (call again when the
// socket is ready), or -ECONNABORTED (failed: err says why), -ENOMEM.
// Logs one line on the debug console when it ends.
int net_tls_handshake(net_tls_t *t, char *err, size_t errlen);

// After the handshake. read: bytes, 0 at the end (close_notify, or a TCP
// close without it), -EAGAIN, -errno of the socket, -EIO (bad data).
// write: bytes taken, -EAGAIN, -errno. After -EAGAIN, write the same bytes
// again (the record is already sealed; mbedTLS's rule).
// Two threads writing one session would mix up the sealed record, so a
// writer holds the write lock from its first try to its last (the wait
// loop included): net_tls_write_lock waits up to ms (0: just try) and says
// whether it got it; net_tls_write_unlock gives it back. Reads need no lock.
ssize_t net_tls_read(net_tls_t *t, void *buf, size_t len);
ssize_t net_tls_write(net_tls_t *t, const void *buf, size_t len);
bool net_tls_write_lock(net_tls_t *t, unsigned ms);
void net_tls_write_unlock(net_tls_t *t);

// Decrypted bytes waiting in the session (a read gets them at once).
size_t net_tls_pending(net_tls_t *t);

// Send close_notify: one try, no waiting.
void net_tls_close_notify(net_tls_t *t);

// Free the session (the socket stays the caller's).
void net_tls_free(net_tls_t *t);

// The session's details (after the handshake).
void net_tls_info(net_tls_t *t, net_tls_info_t *info);
