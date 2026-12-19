# The `ssl` module

A client-only subset of [LuaSec](https://github.com/lunarmodules/luasec)'s API,
written for Ace of Clubs on the kernel's TLS ([ace/tls.h](../ace/ace-tls.md)). It
is installed in LuaSec's layout under `/sys/lualib/`: `ssl.lua`, `ssl/core.so`
and `ssl/https.lua`. A connection wraps a [LuaSocket](lua-socket.md) TCP object:
the kernel upgrades the socket's descriptor in place, so the socket's own I/O
methods serve TLS.

Teal: `/sys/lualib/ssl.d.tl` and `ssl/https.d.tl` declare this module (see [`tl`](../../user/apps/posix/tl.md)).

```lua fragment
local ssl = require "ssl"
local https = require "ssl.https"
```

## What is there

- `ssl.newcontext(params)` and `ssl.wrap(sock, params)`: a context, and a
  connection from a connected TCP object.
- The connection's `sni(name)`, `dohandshake()`, `send`, `receive`,
  `settimeout`, `close`, `getfd`, `dirty` and `getstats`; `info()` (`protocol`, `cipher`, the kernel's name for it, and `fingerprint`, the
  SHA-256 of the peer certificate as 64 lowercase hex digits), `getpeercertificate()` (subject, issuer and
  `notafter()`, in the form `"Mon DD HH:MM:SS YYYY GMT"`) and
  `getpeerverification()`.
- `ssl.https`: `request` and `tcp`, so `socket.http` over `https://` works.

## How it differs from LuaSec

- Certificates are **verified by default**, against the CAs built into the
  firmware, with the hostname and dates (so the clock must be set). Pass
  `verify = "none"` to skip the check, and `cafile` to trust another file.
- Every `protocol` value (`any`, `sslv23`, `tlsv1_2`, `tlsv1_3`) means TLS 1.2
  or 1.3.
- `dohandshake` blocks (bounded by `settimeout`) and never answers "wantread".
- `wrap` keeps `sock` valid.
- Redirects are `socket.http`'s; one that changes the scheme loses the
  request's `cafile` and `verify`. Proxies are refused.
- Client side only; at most 8 TLS sessions in the whole system.

## Example

```lua
local https = require "ssl.https"

local body, code = https.request("https://example.com/")
print(code, body and #body)
```

The tests `/sd/tests/luasec.lua` (loopback) show the whole API in use.
