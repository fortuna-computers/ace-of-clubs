// Name lookups and address text for programs (task 8.8; sdk/include/netdb.h,
// arpa/inet.h), on lwIP through net.h. What a call hands back is the
// process's own memory: getaddrinfo's list (one block, so freeaddrinfo is
// one free), and one buffer per process for gethostbyname and inet_ntoa
// (rec->netdb), never lwIP's static ones, which every process would share.
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>

#include <string.h>
#include <sys/utsname.h>

#include "config.h"
#include "esp_app_desc.h"
#include "kshell/kshell_build.h"
#include "net.h"
#include "proc_own.h"

// gethostbyname's result and inet_ntoa's text, per process.
typedef struct {
    struct hostent host;
    char host_buf[320];   // lwIP's helper (addresses, pointers) and the name, up to 255
    char ntoa[INET_ADDRSTRLEN];
} netdb_buf_t;

// The calling process's buffer, allocated (its memory) on first use; NULL
// when memory runs out or for a kernel task.
static netdb_buf_t *buffer(void)
{
    proc_rec_t *rec = proc_lock_self();
    netdb_buf_t *b = rec != NULL ? rec->netdb : NULL;
    proc_unlock();
    if (rec == NULL || b != NULL)
        return b;
    netdb_buf_t *fresh = proc_malloc(sizeof *fresh);
    if (fresh == NULL)
        return NULL;
    proc_lock_self();
    if (rec->netdb == NULL)   // another thread may have been first
        rec->netdb = fresh;
    b = rec->netdb;
    proc_unlock();
    if (b != fresh)
        proc_free(fresh);
    return b;
}

int proc_getaddrinfo(const char *node, const char *service, const struct addrinfo *hints,
                     struct addrinfo **res)
{
    if (res == NULL)
        return EAI_FAIL;
    return net_getaddrinfo(node, service, hints, proc_malloc, res);
}

void proc_freeaddrinfo(struct addrinfo *res)
{
    proc_free(res);   // one block (net_getaddrinfo)
}

const char *proc_gai_strerror(int code)
{
    switch (code) {
    case 0:            return "Success";
    case EAI_NONAME:   return "Name or service not known";
    case EAI_SERVICE:  return "Service not supported (only port numbers)";
    case EAI_FAIL:     return "Name lookup failed";
    case EAI_MEMORY:   return "Out of memory";
    case EAI_FAMILY:   return "Address family not supported";
    case EAI_AGAIN:    return "Temporary failure in name resolution";
    case EAI_BADFLAGS: return "Bad flags";
    case EAI_SOCKTYPE: return "Socket type not supported";
    case EAI_OVERFLOW: return "Buffer too small";
    case EAI_SYSTEM:   return "System error";
    default:           return "Unknown error";
    }
}

// Numeric only: there is no reverse DNS in lwIP.
int proc_getnameinfo(const struct sockaddr *addr, socklen_t addrlen, char *host,
                     socklen_t hostlen, char *serv, socklen_t servlen, int flags)
{
    if (addr == NULL)
        return EAI_FAIL;
    const void *ip;
    in_port_t port;
    if (addr->sa_family == AF_INET && addrlen >= sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *in = (const struct sockaddr_in *)addr;
        ip = &in->sin_addr;
        port = in->sin_port;
    } else if (addr->sa_family == AF_INET6 && addrlen >= sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)addr;
        ip = &in6->sin6_addr;
        port = in6->sin6_port;
    } else {
        return EAI_FAMILY;
    }
    if (host != NULL && hostlen > 0) {
        if (flags & NI_NAMEREQD)
            return EAI_NONAME;
        if (net_inet_ntop(addr->sa_family, ip, host, hostlen) != 0)
            return EAI_OVERFLOW;
    }
    if (serv != NULL && servlen > 0) {
        int n = snprintf(serv, servlen, "%u", ntohs(port));
        if (n < 0 || (socklen_t)n >= servlen)
            return EAI_OVERFLOW;
    }
    return 0;
}

struct hostent *proc_gethostbyname(const char *name)
{
    netdb_buf_t *b = buffer();
    if (name == NULL || b == NULL)
        return NULL;
    if (net_gethostbyname(name, &b->host, b->host_buf, sizeof b->host_buf) != 0)
        return NULL;
    return &b->host;
}

// The host name the network uses (net_hostname).
int proc_gethostname(char *name, size_t len)
{
    if (name == NULL) {
        errno = EFAULT;
        return -1;
    }
    char host[CONFIG_VALUE_MAX + 1];
    net_hostname(host, sizeof host);
    if (strlen(host) >= len) {
        errno = ENAMETOOLONG;
        return -1;
    }
    strcpy(name, host);
    return 0;
}

// uname(): the OS name and firmware version (task 18.3.1). The version field is
// "<git hash> <build date>"; both come from the stamp file main/build_time.cmake
// writes, which is refreshed when a kernel source changes.
int proc_uname(struct utsname *name)
{
    if (name == NULL) {
        errno = EFAULT;
        return -1;
    }
    memset(name, 0, sizeof *name);
    strcpy(name->sysname, "Ace of Clubs");
    net_hostname(name->nodename, sizeof name->nodename);
    snprintf(name->release, sizeof name->release, "%s", esp_app_get_description()->version);
    snprintf(name->version, sizeof name->version, "%s %.10s", kshell_git_hash, kshell_build_time);
    strcpy(name->machine, "esp32s3");
    return 0;
}

int proc_inet_pton(int af, const char *src, void *dst)
{
    if (src == NULL || dst == NULL) {
        errno = EFAULT;
        return -1;
    }
    int r = net_inet_pton(af, src, dst);
    if (r < 0) {
        errno = -r;
        return -1;
    }
    return r;
}

const char *proc_inet_ntop(int af, const void *src, char *dst, socklen_t size)
{
    if (src == NULL || dst == NULL) {
        errno = EFAULT;
        return NULL;
    }
    int err = net_inet_ntop(af, src, dst, size);
    if (err != 0) {
        errno = -err;
        return NULL;
    }
    return dst;
}

int proc_inet_aton(const char *cp, struct in_addr *addr)
{
    uint32_t a;
    if (cp == NULL || !net_inet_aton(cp, &a))
        return 0;
    if (addr != NULL)
        addr->s_addr = a;
    return 1;
}

in_addr_t proc_inet_addr(const char *cp)
{
    uint32_t a;
    return cp != NULL && net_inet_aton(cp, &a) ? a : INADDR_NONE;
}

char *proc_inet_ntoa(struct in_addr addr)
{
    netdb_buf_t *b = buffer();
    if (b == NULL)
        return NULL;
    net_inet_ntop(AF_INET, &addr, b->ntoa, sizeof b->ntoa);   // always fits
    return b->ntoa;
}
