# mq

Message queues from the shell.

## Synopsis

```
mq recv [-f] [-c COUNT] [-t SECS] [-m MAXMSG] [-s MSGSIZE] NAME...
mq send NAME [WORDS...]
mq info NAME
```

## Description

- `mq recv`: waits for a message on any of the queues (up to 8) and prints it,
  preceded by `NAME: ` when there are several. It creates a queue no one holds
  (10 messages of 1024 bytes, or as `-m` and `-s` say).
- `mq send`: adds one message to NAME: the words joined by spaces, or standard
  input when there are none. The queue must exist: a queue is freed when its
  last holder closes it.
- `mq info`: the sizes and the messages waiting.

The queues that exist are listed in `/mq` (`ls -l /mq`).

## Options

| Option | Meaning |
|---|---|
| `-c COUNT` | stop after COUNT messages (from all queues together) |
| `-f` | keep going until stopped |
| `-t SECS` | give up after SECS seconds (exit 1) |
| `-m MAXMSG`, `-s MSGSIZE` | the sizes of a queue it creates |

## Examples

```sh
mq recv -c 1 /jobs &
mq send /jobs hello
```
