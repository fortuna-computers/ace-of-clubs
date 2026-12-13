# Example: fetch a page over TLS

The same as [the TCP example](ex-tcp.md), but on port 443: after `connect`, one
call, `ace_tls_start`, turns the socket into a TLS one, and from then on `read`
and `write` carry the decrypted stream. The server's certificate and name are
checked (the clock must be set). If the check fails, `ace_tls_start` returns -1
and `err` says why. See [ace/tls.h](../ace/ace-tls.md).

## Example

C:

```c
#include <ace/tls.h>
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int main(void)
{
    const char *host = "example.com";
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM };
    struct addrinfo *ai;
    if (getaddrinfo(host, "443", &hints, &ai) != 0) {
        fprintf(stderr, "lookup failed\n");
        return 1;
    }
    int fd = socket(ai->ai_family, ai->ai_socktype, 0);
    if (fd < 0 || connect(fd, ai->ai_addr, ai->ai_addrlen) < 0) {
        perror("connect");
        freeaddrinfo(ai);
        return 1;
    }
    freeaddrinfo(ai);

    char err[128];
    ace_tls_opts_t opts = { .hostname = host };
    if (ace_tls_start(fd, &opts, err, sizeof err) < 0) {
        fprintf(stderr, "TLS: %s\n", err);
        return 1;
    }

    const char *request = "GET / HTTP/1.0\r\nHost: example.com\r\n\r\n";
    write(fd, request, strlen(request));
    char buf[512];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0)
        fwrite(buf, 1, (size_t)n, stdout);
    close(fd);
    return 0;
}
```

Lua:

```lua
local https = require "ssl.https"

local body, code = https.request("https://example.com/")
print(code)
print(body)
```
