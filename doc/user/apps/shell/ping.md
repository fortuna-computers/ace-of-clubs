# ping

Send ICMP echo requests.

## Synopsis

```
ping [-c COUNT] [-s SIZE] HOST
```

## Description

Sends one request a second to HOST (a name or an IPv4 or IPv6 address) and
prints the round-trip time of each reply. Ctrl-C stops it and prints the
statistics. Exit status: 0 if any reply came, 1 if none, 2 on errors.

## Options

| Option | Meaning |
|---|---|
| `-c COUNT` | stop after COUNT requests |
| `-s SIZE` | the size of the data in each request |

## Examples

```sh
ping -c 4 example.com
```
