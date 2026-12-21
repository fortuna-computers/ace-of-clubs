# net.h and net_abi.h

Networking: Wi-Fi in station mode (task 8.1), on ESP-IDF's Wi-Fi driver
and lwIP. Programs reach it through <ace/wifi.h> (proc_ace_wifi.c).

One remembered network, kept by the Wi-Fi driver in its own NVS storage.
Two settings in config (config.h), read at boot:
  wifi.enabled   "no" keeps the radio off across boots (net_wifi_off)
  wifi.hostname  the name DHCP announces (default "ace-of-clubs")
Connecting never blocks the caller: net_wifi_connect starts it, and
net_wifi_status shows how it goes. A dropped link or a failed try is
retried after 1, 2, 4... up to 60 s, forever, except after a wrong
password (until the next net_wifi_connect, net_wifi_on or boot).
State changes are logged on the debug console (tag "net").

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`net_hostname`](#net_hostname)
- [`net_init`](#net_init)
- [`net_wifi_connect`](#net_wifi_connect)
- [`net_wifi_on`](#net_wifi_on)
- [`net_wifi_off`](#net_wifi_off)
- [`net_wifi_stop`](#net_wifi_stop)
- [`net_wifi_forget`](#net_wifi_forget)
- [`net_wifi_scan`](#net_wifi_scan)
- [`net_wifi_status`](#net_wifi_status)
- [`net_sock_open`](#net_sock_open)
- [`net_getaddrinfo`](#net_getaddrinfo)
- [`net_ntp_sync`](#net_ntp_sync)
- [`net_ntp_status`](#net_ntp_status)
- [`net_tls_new`](#net_tls_new)
- [`net_tls_handshake`](#net_tls_handshake)
- [`net_tls_read`](#net_tls_read)
- [`net_tls_pending`](#net_tls_pending)
- [`net_tls_close_notify`](#net_tls_close_notify)
- [`net_tls_free`](#net_tls_free)
- [`net_tls_info`](#net_tls_info)

## Types and constants

```c fragment
#define NET_SSID_MAX         32
#define NET_PASSWORD_MIN     8     // WPA/WPA2/WPA3 passphrase limits;
#define NET_PASSWORD_MAX     63    //   "" is an open network
#define NET_ERROR_MAX        31
#define NET_SCAN_MAX         32    // networks kept from one scan
#define NET_HOSTNAME_DEFAULT "ace-of-clubs"
```

```c fragment
typedef enum {
    NET_WIFI_OFF,          // radio stopped (wifi.enabled = no, or net_wifi_off)
    NET_WIFI_IDLE,         // radio on, not trying: no network saved, or gave up
    NET_WIFI_CONNECTING,   // trying, or waiting to retry
    NET_WIFI_CONNECTED,    // has an IP address
} net_wifi_state_t;
```

```c fragment
typedef struct {
    net_wifi_state_t state;
    char ssid[NET_SSID_MAX + 1];         // the saved network; "" when none
    int rssi;                            // dBm; 0 unless connected
    int channel;                         // 0 unless connected
    uint8_t mac[6];                      // the board's station MAC
    uint32_t ip, netmask, gateway, dns;  // network byte order; 0 unless connected
    char last_error[NET_ERROR_MAX + 1];  // why the last try failed; "" after success
} net_wifi_status_t;
```

```c fragment
typedef struct {
    char ssid[NET_SSID_MAX + 1];         // "" for a hidden network
    int rssi;                            // dBm
    int channel;
    bool secured;                        // needs a password
} net_wifi_ap_t;
```

Errors common to the calls below: ESP_ERR_INVALID_STATE when net_init
failed or wasn't called. Where a call saves wifi.enabled, a failed save
returns config_set's error (ESP_ERR_NOT_FOUND: no card) after the radio
has switched anyway.

Sockets (task 8.8): thin wrappers over lwIP's BSD sockets (net_sock.c),
for the socket file kind (file.h) and the calls programs get
(proc_sock.c). Nothing outside net/ includes lwIP's socket headers: the
structs here are the SDK's (sdk/include/sys/socket.h, netdb.h), which
have lwIP's layout (net_abi.h). s is lwIP's socket number.

Every socket is non-blocking inside lwIP, from its creation: no call
here ever waits (except the name lookups). -EAGAIN (or -EINPROGRESS from
connect) means "not now"; the waiting is the caller's, so a kill never
finds a task waiting inside lwIP. Errors are -errno.

```c fragment
struct sockaddr;
struct msghdr;
struct addrinfo;
struct hostent;
```

Address text (pure functions).

```c fragment
int net_inet_pton(int af, const char *src, void *dst);   // 1, 0 (bad text), -EAFNOSUPPORT
int net_inet_ntop(int af, const void *src, char *dst, uint32_t size);   // 0, -ENOSPC, -EAFNOSUPPORT
bool net_inet_aton(const char *cp, uint32_t *addr);   // inet_aton's forms ("10.1"); network order
```

NTP (task 8.3): the clock is set from an NTP server with ESP-IDF's SNTP
client. The chip and the system clock hold UTC (clock.h), so the
answer goes to clock_set() as it is; clock.utc_offset only sets the zone.
Settings (config.h), read at boot and again by net_ntp_sync:
  clock.utc_offset  "+HH:MM" or "-HH:MM", -12:00..+14:00; unset or invalid:
                    UTC (NTP works either way; an invalid one is in last_error)
  ntp.enabled       "no" turns it off (default yes)
  ntp.server        one server name (default pool.ntp.org)
  ntp.interval      seconds between syncs, at least 15 (default 3600)
A sync happens each time Wi-Fi gets an address, then every interval. The
clock is always stepped, never slewed, so it may move backwards.

```c fragment
#define NET_NTP_SERVER_MAX 63
#define NET_NTP_ERROR_MAX  127
```

```c fragment
typedef enum {
    NET_NTP_OFF,         // ntp.enabled = no
    NET_NTP_NO_OFFSET,   // no longer used (unset means UTC); kept so the numbers do not move
    NET_NTP_WAITING,     // no answer since boot or since the last net_ntp_sync
    NET_NTP_SYNCED,      // an answer was applied since then
} net_ntp_state_t;
```

```c fragment
typedef struct {
    net_ntp_state_t state;
    char server[NET_NTP_SERVER_MAX + 1];
    int utc_offset_min;                       // minutes east of UTC; 0 when none
    uint32_t interval_s;
    time_t last_sync;                         // UTC; 0 = never
    int64_t last_step_ms;                     // NTP time minus the clock, before the step
    char last_error[NET_NTP_ERROR_MAX + 1];   // "" or what went wrong
} net_ntp_status_t;
```

TLS (task 8.11): client sessions on a connected TCP socket, with
ESP-IDF's mbedTLS (net_tls.c; nothing outside net/ includes its headers).
The socket file kind (file_sock.c) owns a session and drives it; the
calls here never wait: -EAGAIN means "not now, the socket isn't ready",
as net_sock_*'s. A session's calls are serialized by its own lock, so
threads sharing the fd may use it at once. At most NET_TLS_MAX sessions
exist at a time, system-wide; each takes ~45 KB of PSRAM.

```c fragment
#define NET_TLS_MAX 12
```

```c fragment
typedef struct net_tls net_tls_t;
```

```c fragment
typedef struct net_tls_opts {
    const char *hostname;   // SNI and the certificate check; NULL only with no_verify
    const char *ca_pem;     // trusted CAs in PEM, '\0'-terminated, replacing
                            //   the built-in bundle; NULL: the bundle
    size_t ca_len;          // strlen(ca_pem) + 1
    bool no_verify;         // skip the certificate check
} net_tls_opts_t;
```

```c fragment
typedef struct net_tls_info {
    char version[16];       // "TLSv1.3"
    char cipher[64];
    char subject[128];      // the peer certificate's subject DN ("" if none)
    char issuer[128];
    int64_t not_after;      // its expiry (UTC seconds); 0 if none
    bool verified;
} net_tls_info_t;
```

The socket ABI programs see (task 8.8): every number, struct size and
field offset the SDK's socket headers (sdk/include/sys/socket.h,
netinet/in.h, netinet/tcp.h, netdb.h) state. Programs' structs and flags
pass to lwIP unchanged, so the SDK and lwIP must agree; one translation
unit can't include both (they define the same names), so each side checks
itself against this table: net/net_sock.c lwIP's headers, proc/proc_sock.c
the SDK's (NET_ABI_CHECK). A mismatch stops the build.

The EAI_* codes past EAI_FAMILY, NI_* and SOCK_NONBLOCK/SOCK_CLOEXEC are
ours (lwIP has none), so only the SDK side checks them.

X(name, value): constants both sides define.

```c fragment
#define NET_ABI_CONSTANTS(X) \
    X(AF_UNSPEC, 0) X(AF_INET, 2) X(AF_INET6, 10) \
    X(PF_UNSPEC, 0) X(PF_INET, 2) X(PF_INET6, 10) \
    X(SOCK_STREAM, 1) X(SOCK_DGRAM, 2) X(SOCK_RAW, 3) \
    X(SOL_SOCKET, 0xfff) \
    X(SO_DEBUG, 0x0001) X(SO_ACCEPTCONN, 0x0002) X(SO_REUSEADDR, 0x0004) \
    X(SO_KEEPALIVE, 0x0008) X(SO_DONTROUTE, 0x0010) X(SO_BROADCAST, 0x0020) \
    X(SO_LINGER, 0x0080) X(SO_OOBINLINE, 0x0100) X(SO_REUSEPORT, 0x0200) \
    X(SO_SNDBUF, 0x1001) X(SO_RCVBUF, 0x1002) X(SO_SNDTIMEO, 0x1005) \
    X(SO_RCVTIMEO, 0x1006) X(SO_ERROR, 0x1007) X(SO_TYPE, 0x1008) \
    X(SO_BINDTODEVICE, 0x100b) \
    X(MSG_PEEK, 0x01) X(MSG_WAITALL, 0x02) X(MSG_OOB, 0x04) X(MSG_TRUNC, 0x04) \
    X(MSG_CTRUNC, 0x08) X(MSG_DONTWAIT, 0x08) X(MSG_MORE, 0x10) X(MSG_NOSIGNAL, 0x20) \
    X(SHUT_RD, 0) X(SHUT_WR, 1) X(SHUT_RDWR, 2) \
    X(IPPROTO_IP, 0) X(IPPROTO_ICMP, 1) X(IPPROTO_TCP, 6) X(IPPROTO_UDP, 17) \
    X(IPPROTO_IPV6, 41) X(IPPROTO_ICMPV6, 58) X(IPPROTO_RAW, 255) \
    X(IP_TOS, 1) X(IP_TTL, 2) X(IP_ADD_MEMBERSHIP, 3) X(IP_DROP_MEMBERSHIP, 4) \
    X(IP_MULTICAST_TTL, 5) X(IP_MULTICAST_IF, 6) X(IP_MULTICAST_LOOP, 7) X(IP_PKTINFO, 8) \
    X(IPV6_V6ONLY, 27) \
    X(TCP_NODELAY, 1) X(TCP_KEEPALIVE, 2) X(TCP_KEEPIDLE, 3) X(TCP_KEEPINTVL, 4) \
    X(TCP_KEEPCNT, 5) \
    X(INADDR_ANY, 0x00000000UL) X(INADDR_LOOPBACK, 0x7f000001UL) \
    X(INADDR_BROADCAST, 0xffffffffUL) X(INADDR_NONE, 0xffffffffUL) \
    X(INET_ADDRSTRLEN, 16) X(INET6_ADDRSTRLEN, 46) \
    X(AI_PASSIVE, 0x01) X(AI_CANONNAME, 0x02) X(AI_NUMERICHOST, 0x04) \
    X(AI_NUMERICSERV, 0x08) X(AI_V4MAPPED, 0x10) X(AI_ALL, 0x20) X(AI_ADDRCONFIG, 0x40) \
    X(EAI_NONAME, 200) X(EAI_SERVICE, 201) X(EAI_FAIL, 202) X(EAI_MEMORY, 203) \
    X(EAI_FAMILY, 204) \
    X(FIONREAD, 0x4004667fUL) X(FIONBIO, 0x8004667eUL)
```

Constants only the SDK defines (the kernel's own: SOCK_NONBLOCK is
newlib's O_NONBLOCK, as on Linux).

```c fragment
#define NET_ABI_SDK_CONSTANTS(X) \
    X(SOCK_NONBLOCK, 0x4000) X(SOCK_CLOEXEC, 0x40000) \
    X(EAI_AGAIN, 2) X(EAI_BADFLAGS, 3) X(EAI_SOCKTYPE, 10) X(EAI_OVERFLOW, 208) \
    X(EAI_SYSTEM, 209) \
    X(NI_MAXHOST, 1025) X(NI_MAXSERV, 32) X(NI_NUMERICHOST, 0x01) \
    X(NI_NUMERICSERV, 0x02) X(NI_NOFQDN, 0x04) X(NI_NAMEREQD, 0x08) X(NI_DGRAM, 0x10)
```

X(type, size)

```c fragment
#define NET_ABI_SIZES(X) \
    X(socklen_t, 4) X(sa_family_t, 1) X(in_port_t, 2) X(in_addr_t, 4) \
    X(struct sockaddr, 16) X(struct sockaddr_in, 16) X(struct sockaddr_in6, 28) \
    X(struct sockaddr_storage, 28) X(struct in_addr, 4) X(struct in6_addr, 16) \
    X(struct iovec, 8) X(struct msghdr, 28) X(struct cmsghdr, 12) X(struct linger, 8) \
    X(struct ip_mreq, 8) X(struct addrinfo, 32) X(struct hostent, 20)
```

X(type, field, offset); the BSD length byte is at 0 in every sockaddr.

```c fragment
#define NET_ABI_OFFSETS(X) \
    X(struct sockaddr, sa_family, 1) X(struct sockaddr, sa_data, 2) \
    X(struct sockaddr_storage, ss_family, 1) \
    X(struct sockaddr_in, sin_family, 1) X(struct sockaddr_in, sin_port, 2) \
    X(struct sockaddr_in, sin_addr, 4) X(struct sockaddr_in, sin_zero, 8) \
    X(struct sockaddr_in6, sin6_family, 1) X(struct sockaddr_in6, sin6_port, 2) \
    X(struct sockaddr_in6, sin6_flowinfo, 4) X(struct sockaddr_in6, sin6_addr, 8) \
    X(struct sockaddr_in6, sin6_scope_id, 24) \
    X(struct in6_addr, s6_addr, 0) \
    X(struct iovec, iov_base, 0) X(struct iovec, iov_len, 4) \
    X(struct msghdr, msg_name, 0) X(struct msghdr, msg_namelen, 4) \
    X(struct msghdr, msg_iov, 8) X(struct msghdr, msg_iovlen, 12) \
    X(struct msghdr, msg_control, 16) X(struct msghdr, msg_controllen, 20) \
    X(struct msghdr, msg_flags, 24) \
    X(struct cmsghdr, cmsg_len, 0) X(struct cmsghdr, cmsg_level, 4) \
    X(struct cmsghdr, cmsg_type, 8) \
    X(struct linger, l_onoff, 0) X(struct linger, l_linger, 4) \
    X(struct ip_mreq, imr_multiaddr, 0) X(struct ip_mreq, imr_interface, 4) \
    X(struct addrinfo, ai_flags, 0) X(struct addrinfo, ai_family, 4) \
    X(struct addrinfo, ai_socktype, 8) X(struct addrinfo, ai_protocol, 12) \
    X(struct addrinfo, ai_addrlen, 16) X(struct addrinfo, ai_addr, 20) \
    X(struct addrinfo, ai_canonname, 24) X(struct addrinfo, ai_next, 28) \
    X(struct hostent, h_name, 0) X(struct hostent, h_aliases, 4) \
    X(struct hostent, h_addrtype, 8) X(struct hostent, h_length, 12) \
    X(struct hostent, h_addr_list, 16)
```

```c fragment
#define NET_ABI_CHECK_CONSTANT(name, value) \
    _Static_assert((unsigned long)(name) == (unsigned long)(value), "socket ABI: " #name);
#define NET_ABI_CHECK_SIZE(type, size) \
    _Static_assert(sizeof(type) == (size), "socket ABI: sizeof " #type);
#define NET_ABI_CHECK_OFFSET(type, field, offset) \
    _Static_assert(offsetof(type, field) == (offset), "socket ABI: " #type "." #field);
```

Check every entry against the headers in scope.

```c fragment
#define NET_ABI_CHECK() \
    NET_ABI_CONSTANTS(NET_ABI_CHECK_CONSTANT) \
    NET_ABI_SIZES(NET_ABI_CHECK_SIZE) \
    NET_ABI_OFFSETS(NET_ABI_CHECK_OFFSET)
```

## net_hostname

### Synopsis

```c fragment
void net_hostname(char *out, size_t size);
```

### Description

The host name: the wifi.hostname setting, or NET_HOSTNAME_DEFAULT when it
is unset or empty. Used for DHCP and by gethostname. size should be
CONFIG_VALUE_MAX + 1 (config.h); a shorter buffer may cut the name.

## net_init

### Synopsis

```c fragment
esp_err_t net_init(void);
```

### Description

Start the stack at boot: NVS, the network interface, the Wi-Fi driver,
and the radio unless wifi.enabled is "no"; connects to the saved network,
if any, in the background. Call after the SD card is mounted, so the
card's settings count. Returns at once.

## net_wifi_connect

### Synopsis

```c fragment
esp_err_t net_wifi_connect(const char *ssid, const char *password);
```

### Description

Save ssid and password (NULL or "" for an open network) as the network
to use, turn Wi-Fi on (wifi.enabled = yes) and start connecting.
ESP_ERR_INVALID_ARG: ssid NULL, "" or over NET_SSID_MAX bytes, password
not "" and outside NET_PASSWORD_MIN..MAX. ESP_ERR_NOT_FOUND: connecting,
but wifi.enabled could not be saved (no card): it won't last a reboot.

## net_wifi_on

### Synopsis

```c fragment
esp_err_t net_wifi_on(void);
```

### Description

Turn the radio on and connect to the saved network, if any; also retries
after a wrong password. Saves wifi.enabled = yes.
ESP_ERR_NOT_FOUND: on, but the setting could not be saved (as above).

## net_wifi_off

### Synopsis

```c fragment
esp_err_t net_wifi_off(void);
```

### Description

Turn the radio off, so it stays off across boots (wifi.enabled = no).
ESP_ERR_NOT_FOUND: off, but the setting could not be saved.

## net_wifi_stop

### Synopsis

```c fragment
esp_err_t net_wifi_stop(void);
```

### Description

Turn the radio off for a shutdown (proc_system_shutdown), leaving wifi.enabled
as the user set it for the next boot.

## net_wifi_forget

### Synopsis

```c fragment
esp_err_t net_wifi_forget(void);
```

### Description

Erase the saved network and drop the link; the radio stays as it is.

## net_wifi_scan

### Synopsis

```c fragment
esp_err_t net_wifi_scan(net_wifi_ap_t *aps, int max, int *count, bool (*check)(void));
```

### Description

Look for networks (about 2 s) and copy up to max of them into aps,
strongest first; *count is how many were found (at most NET_SCAN_MAX are
kept), which may be more than max. Holds no lock while it waits: every
100 ms it calls check (if not NULL), which may end the calling task, or
return false to give up (ESP_ERR_TIMEOUT). ESP_ERR_WIFI_NOT_STARTED: Wi-Fi is off.
ESP_ERR_WIFI_STATE: busy (another scan, or a connect in progress).

## net_wifi_status

### Synopsis

```c fragment
esp_err_t net_wifi_status(net_wifi_status_t *st);
```

### Description

A copy of the current state.

## net_sock_open

### Synopsis

```c fragment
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
```

### Description

A new socket (lwIP's socket(); type without SOCK_NONBLOCK): its number,
or -errno (-ENFILE when all CONFIG_LWIP_MAX_SOCKETS are taken).

## net_getaddrinfo

### Synopsis

```c fragment
int net_getaddrinfo(const char *node, const char *service, const struct addrinfo *hints,
                    void *(*alloc)(size_t), struct addrinfo **res);
// gethostbyname_r: the result in *out, pointing into buf. 0, or -ENOENT
// (not found), -ERANGE (buf too small).
int net_gethostbyname(const char *name, struct hostent *out, char *buf, size_t size);
```

### Description

Name lookups (lwIP's DNS client; they wait, a few seconds at most).
getaddrinfo's result is copied into one block from alloc (the calling
process's memory), so free(*res) frees it all; lwIP's own is freed at
once. Returns 0 or an EAI_* code (netdb.h).

## net_ntp_sync

### Synopsis

```c fragment
esp_err_t net_ntp_sync(void);
```

### Description

Read the settings again and ask the server now (returns at once; the
answer shows in net_ntp_status). Sets the state to WAITING or OFF. ESP_ERR_INVALID_STATE when net_init failed or wasn't called.

## net_ntp_status

### Synopsis

```c fragment
esp_err_t net_ntp_status(net_ntp_status_t *st);
```

### Description

A copy of the current state. ESP_ERR_INVALID_STATE as above.

## net_tls_new

### Synopsis

```c fragment
int net_tls_new(int s, const net_tls_opts_t *opts, net_tls_t **out, char *err, size_t errlen);
```

### Description

A new client session on lwIP socket s (connected TCP), ready for
net_tls_handshake. -ENFILE (NET_TLS_MAX open), -ENOMEM, -EIO (ca_pem
holds no usable certificate; err says so), -EINVAL.

## net_tls_handshake

### Synopsis

```c fragment
int net_tls_handshake(net_tls_t *t, char *err, size_t errlen);
```

### Description

One step of the handshake: 0 when done, -EAGAIN (call again when the
socket is ready), or -ECONNABORTED (failed: err says why), -ENOMEM.
Logs one line on the debug console when it ends.

## net_tls_read

### Synopsis

```c fragment
ssize_t net_tls_read(net_tls_t *t, void *buf, size_t len);
ssize_t net_tls_write(net_tls_t *t, const void *buf, size_t len);
bool net_tls_write_lock(net_tls_t *t, unsigned ms);
void net_tls_write_unlock(net_tls_t *t);
```

### Description

After the handshake. read: bytes, 0 at the end (close_notify, or a TCP
close without it), -EAGAIN, -errno of the socket, -EIO (bad data).
write: bytes taken, -EAGAIN, -errno. After -EAGAIN, write the same bytes
again (the record is already sealed; mbedTLS's rule); the count is never
more than `len`.
Two threads writing one session would mix up the sealed record, so a
writer holds the write lock from its first try to its last (the wait
loop included): `net_tls_write_lock` waits up to `ms` (0: just try) and
says whether it got it; `net_tls_write_unlock` gives it back. Reads need
no lock.

## net_tls_pending

### Synopsis

```c fragment
size_t net_tls_pending(net_tls_t *t);
```

### Description

Decrypted bytes waiting in the session (a read gets them at once).

## net_tls_close_notify

### Synopsis

```c fragment
void net_tls_close_notify(net_tls_t *t);
```

### Description

Send close_notify: one try, no waiting.

## net_tls_free

### Synopsis

```c fragment
void net_tls_free(net_tls_t *t);
```

### Description

Free the session (the socket stays the caller's).

## net_tls_info

### Synopsis

```c fragment
void net_tls_info(net_tls_t *t, net_tls_info_t *info);
```

### Description

The session's details (after the handshake).
