# netdb.h and arpa/inet.h

Name lookup and address text.

## Functions

**Supported:** `getaddrinfo`, `freeaddrinfo`, `gai_strerror`, `getnameinfo`, `gethostbyname`, `inet_pton`, `inet_ntop`, `inet_addr`, `inet_aton`, `inet_ntoa`

**Not supported:** `gethostbyaddr`, `getservbyname`, `getprotobyname`, `getifaddrs`

## Different from POSIX

- `getnameinfo` is numeric only: there is no reverse lookup.
- `inet_ntoa` uses one buffer per process.
- `getaddrinfo` resolves names with DNS (needs Wi-Fi); to get both IPv4 and IPv6 addresses ask for each family, since an unspecified family returns lwIP's one preferred address.
