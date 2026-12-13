# Example: a TCP client

Look up a name, connect, send an HTTP request and print the answer. Wi-Fi must be
connected ([Wi-Fi and network](../../user/network.md)). A socket is a file
descriptor, so `read`, `write` and `close` work on it. See
[sys/socket.h](../posix/socket.md) and [netdb.h](../posix/netdb.md).

## Example

C:

```c
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int main(void)
{
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM };
    struct addrinfo *ai;
    int err = getaddrinfo("example.com", "80", &hints, &ai);
    if (err != 0) {
        fprintf(stderr, "lookup: %s\n", gai_strerror(err));
        return 1;
    }
    int fd = socket(ai->ai_family, ai->ai_socktype, 0);
    if (fd < 0 || connect(fd, ai->ai_addr, ai->ai_addrlen) < 0) {
        perror("connect");
        freeaddrinfo(ai);
        return 1;
    }
    freeaddrinfo(ai);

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
local socket = require "socket"

local tcp = assert(socket.tcp())
tcp:settimeout(10)
assert(tcp:connect("example.com", 80))
tcp:send("GET / HTTP/1.0\r\nHost: example.com\r\n\r\n")
print(tcp:receive("*a"))
tcp:close()
```
