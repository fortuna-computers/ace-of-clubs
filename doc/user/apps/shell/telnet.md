# telnet

A Telnet client.

## Synopsis

```
telnet HOST [PORT]
```

## Description

Opens an interactive Telnet session (default port 23). The client is passive:
it only answers the server's option requests. The terminal edits and echoes
the line until the server says it will echo, then the terminal is raw.

**Ctrl-]** ends the session at once.

## Examples

```sh
telnet towel.blinkenlights.nl
```
