// Sockets on lwIP (task 8.8): thin wrappers over lwIP's BSD socket calls
// that return -errno, keep every socket non-blocking, and copy name lookups
// out of lwIP's memory. See net.h. The only file that includes lwIP's
// socket headers; it checks them against the SDK's numbers (net_abi.h).
#include "net.h"

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <string.h>

#include "esp_log.h"
#include "lwip/inet.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "net_abi.h"
#include "net_addrinfo.h"

static const char *TAG = "net";

NET_ABI_CHECK()

// lwIP on ESP-IDF uses newlib's errno values, as programs do.
_Static_assert(EWOULDBLOCK == EAGAIN && EAGAIN == 11 && EINPROGRESS == 119 && ENFILE == 23,
               "lwIP's errno must be newlib's");

static int result(int r)
{
    return r < 0 ? -errno : r;
}

static ssize_t result_size(ssize_t r)
{
    return r < 0 ? -errno : r;
}

static bool set_nonblocking(int s)
{
    int on = 1;
    return lwip_ioctl(s, FIONBIO, &on) == 0;
}

int net_sock_open(int domain, int type, int protocol)
{
    int s = lwip_socket(domain, type, protocol);
    if (s < 0) {
        int err = errno;
        // lwIP says ENOBUFS when its netconns run out, ENFILE when its
        // socket slots do: both are the system-wide limit.
        return err == ENOBUFS ? -ENFILE : -err;
    }
    if (!set_nonblocking(s)) {
        int err = errno;
        lwip_close(s);
        ESP_LOGE(TAG, "socket %d: can't make it non-blocking: %s", s, strerror(err));
        return -err;
    }
    return s;
}

int net_sock_close(int s)
{
    return result(lwip_close(s));
}

int net_sock_bind(int s, const struct sockaddr *addr, uint32_t len)
{
    return result(lwip_bind(s, addr, len));
}

int net_sock_listen(int s, int backlog)
{
    return result(lwip_listen(s, backlog));
}

int net_sock_accept(int s, struct sockaddr *addr, uint32_t *len)
{
    int n = lwip_accept(s, addr, len);
    if (n < 0)
        return errno == ENOBUFS ? -ENFILE : -errno;
    if (!set_nonblocking(n)) {
        int err = errno;
        lwip_close(n);
        return -err;
    }
    return n;
}

int net_sock_connect(int s, const struct sockaddr *addr, uint32_t len)
{
    return result(lwip_connect(s, addr, len));
}

int net_sock_shutdown(int s, int how)
{
    return result(lwip_shutdown(s, how));
}

ssize_t net_sock_sendto(int s, const void *buf, size_t len, int flags,
                        const struct sockaddr *to, uint32_t tolen)
{
    if (to == NULL)
        return result_size(lwip_send(s, buf, len, flags));
    return result_size(lwip_sendto(s, buf, len, flags, to, tolen));
}

ssize_t net_sock_recvfrom(int s, void *buf, size_t len, int flags,
                          struct sockaddr *from, uint32_t *fromlen)
{
    return result_size(lwip_recvfrom(s, buf, len, flags, from, fromlen));
}

ssize_t net_sock_sendmsg(int s, const struct msghdr *msg, int flags)
{
    return result_size(lwip_sendmsg(s, msg, flags));
}

ssize_t net_sock_recvmsg(int s, struct msghdr *msg, int flags)
{
    return result_size(lwip_recvmsg(s, msg, flags));
}

int net_sock_getopt(int s, int level, int name, void *value, uint32_t *len)
{
    return result(lwip_getsockopt(s, level, name, value, len));
}

int net_sock_setopt(int s, int level, int name, const void *value, uint32_t len)
{
    return result(lwip_setsockopt(s, level, name, value, len));
}

int net_sock_name(int s, bool peer, struct sockaddr *addr, uint32_t *len)
{
    return result(peer ? lwip_getpeername(s, addr, len) : lwip_getsockname(s, addr, len));
}

int net_sock_error(int s)
{
    int err = 0;
    socklen_t len = sizeof err;
    if (lwip_getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len) != 0)
        return -errno;
    return -err;
}

int net_sock_pending(int s)
{
    int n = 0;
    return lwip_ioctl(s, FIONREAD, &n) == 0 ? n : -errno;
}

// A zero timeout: lwIP only looks, and registers nothing.
short net_sock_poll(int s, short events)
{
    struct pollfd p = { .fd = s, .events = events };
    if (lwip_poll(&p, 1, 0) < 0)
        return POLLNVAL;
    return p.revents;
}

int net_getaddrinfo(const char *node, const char *service, const struct addrinfo *hints,
                    void *(*alloc)(size_t), struct addrinfo **res)
{
    *res = NULL;
    struct addrinfo *list = NULL;
    int err = lwip_getaddrinfo(node, service, hints, &list);
    if (err != 0)
        return err;
    void *block = alloc(net_addrinfo_size(list));
    if (block != NULL)
        *res = net_addrinfo_copy(list, block);
    lwip_freeaddrinfo(list);
    return block != NULL ? 0 : EAI_MEMORY;
}

int net_gethostbyname(const char *name, struct hostent *out, char *buf, size_t size)
{
    struct hostent *found = NULL;
    int h_err = 0;
    if (lwip_gethostbyname_r(name, out, buf, size, &found, &h_err) != 0)
        return h_err == ERANGE ? -ERANGE : -ENOENT;
    return found != NULL ? 0 : -ENOENT;
}

// inet_pton's IPv4 form: four decimal numbers up to 255, dots between.
// lwIP's parser also takes inet_aton's ("10.1", hex, octal).
static bool is_dotted_quad(const char *s)
{
    for (int part = 0; part < 4; part++) {
        int value = 0, digits = 0;
        for (; *s >= '0' && *s <= '9'; s++) {
            value = value * 10 + (*s - '0');
            if (++digits > 3 || value > 255)
                return false;
        }
        if (digits == 0 || *s != (part < 3 ? '.' : '\0'))
            return false;
        s++;
    }
    return true;
}

int net_inet_pton(int af, const char *src, void *dst)
{
    if (af != AF_INET && af != AF_INET6)
        return -EAFNOSUPPORT;
    if (af == AF_INET && !is_dotted_quad(src))
        return 0;
    return lwip_inet_pton(af, src, dst) == 1 ? 1 : 0;
}

int net_inet_ntop(int af, const void *src, char *dst, uint32_t size)
{
    if (af != AF_INET && af != AF_INET6)
        return -EAFNOSUPPORT;
    if (lwip_inet_ntop(af, src, dst, size) == NULL)
        return -ENOSPC;
    // lwIP writes IPv6 in capitals; RFC 5952 and every Unix, in small letters.
    for (char *c = dst; *c != '\0'; c++)
        *c = (char)tolower((unsigned char)*c);
    return 0;
}

bool net_inet_aton(const char *cp, uint32_t *addr)
{
    ip4_addr_t a;
    if (!ip4addr_aton(cp, &a))
        return false;
    *addr = ip4_addr_get_u32(&a);
    return true;
}
