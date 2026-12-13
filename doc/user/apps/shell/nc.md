# nc

A pipe between standard input and output and a TCP or UDP connection.

## Synopsis

```
nc [-46uvz] [-w SECS] HOST PORT[-PORT]
nc -l [-46uv] [-w SECS] PORT
```

## Description

Connects to HOST and PORT and copies standard input to the connection and
the connection to standard output. At the end of standard input a TCP
connection is half-closed, and `nc` keeps printing what the other side sends
until it closes. With `-l` it listens for one connection instead.

## Options

| Option | Meaning |
|---|---|
| `-4`, `-6` | IPv4 or IPv6 only |
| `-u` | UDP instead of TCP |
| `-l` | listen |
| `-v` | say what is happening |
| `-z` | only check whether the port (or range) is open |
| `-w SECS` | time out after SECS seconds |

## Examples

```sh
echo "GET / HTTP/1.0" | nc example.com 80
nc -z example.com 20-30
```
