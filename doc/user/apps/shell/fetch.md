# fetch

An HTTP and HTTPS client, like `curl`.

## Synopsis

```
fetch [-fiIksvL] [-o FILE | -O] [-d DATA] [-X METHOD] [-H HEADER]...
      [--cacert FILE] URL
```

## Description

Requests URL and writes the body to standard output (or a file). HTTPS is
checked against the certificates built into the firmware, with the dates
compared with the clock. Connecting gives up after 10 seconds ("connect to HOST port N failed: Connection timed out").

## Options

| Option | Meaning |
|---|---|
| `-f` | fail on HTTP errors (no body) |
| `-i` | include the response headers in the output |
| `-I` | only the headers (a HEAD request) |
| `-s` | silent: no progress meter |
| `-v` | verbose: show the request and response |
| `-L` | follow redirects (up to 10). A redirect to another host, port or scheme drops the `-H` headers `Authorization`, `Cookie`, `Host` and `Proxy-Authorization`, and a redirect from `https` to `http` is refused |
| `-k` | do not check the server's certificate |
| `-o FILE` | write the body to FILE |
| `-O` | name the file after the URL |
| `-d DATA` | send DATA as the body (`@file` reads a file, `@-` standard input) |
| `-X METHOD` | the method |
| `-H HEADER` | add a header (`Name: value`; up to 32) |
| `--cacert FILE` | trust the certificates in FILE instead of the built-in ones |

## Examples

```sh
fetch -L https://example.com/ -o /sd/page.html
fetch -I http://example.com/
```
