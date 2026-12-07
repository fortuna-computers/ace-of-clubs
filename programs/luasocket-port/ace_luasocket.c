// What LuaSocket needs from the C library and the SDK doesn't give
// (see ace_luasocket.h). Built into socket/core.so with LuaSocket's files.
#include <errno.h>
#include <arpa/inet.h>
#include <string.h>

#include "ace_luasocket.h"

#undef gethostbyname
#undef h_errno
#undef recv

int ace_h_errno;

// The same call, but a failure sets ace_h_errno, as LuaSocket expects.
struct hostent *ace_gethostbyname(const char *name)
{
    struct hostent *h = gethostbyname(name);
    ace_h_errno = h == NULL ? HOST_NOT_FOUND : 0;
    return h;
}

// lwIP has no reverse DNS, so an IPv4 address is "named" by its own text (what
// a resolver does with no PTR record, and what makes socket.dns.toip of a
// numeric address work); anything else is not found.
struct hostent *gethostbyaddr(const void *addr, socklen_t len, int type)
{
    static struct hostent host;
    static char name[INET_ADDRSTRLEN];
    static char *aliases[1];
    static char *addresses[2];
    static struct in_addr copy;
    if (type != AF_INET || len != sizeof copy) {
        ace_h_errno = HOST_NOT_FOUND;
        return NULL;
    }
    memcpy(&copy, addr, sizeof copy);
    if (inet_ntop(AF_INET, &copy, name, sizeof name) == NULL) {
        ace_h_errno = HOST_NOT_FOUND;
        return NULL;
    }
    addresses[0] = (char *)&copy;
    host.h_name = name;
    host.h_aliases = aliases;
    host.h_addrtype = AF_INET;
    host.h_length = sizeof copy;
    host.h_addr_list = addresses;
    ace_h_errno = 0;
    return &host;
}

ssize_t ace_recv(int fd, void *buf, size_t len, int flags)
{
    if (len == 0) {
        int err = 0;
        socklen_t size = sizeof err;
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &size) != 0)
            return -1;
        if (err != 0) {
            // lwIP reports a refused connection (a reset during the handshake)
            // as ECONNRESET; this call only ever follows a connect.
            errno = err == ECONNRESET ? ECONNREFUSED : err;
            return -1;
        }
        return 0;
    }
    return recv(fd, buf, len, flags);
}

const char *hstrerror(int err)
{
    return err == HOST_NOT_FOUND ? "Unknown host" : "Unknown resolver error";
}
