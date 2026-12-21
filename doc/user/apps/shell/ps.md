# ps

List the processes.

## Synopsis

```
ps
```

## Description

`ps` prints one line per process, sorted by PID, under a header. At most 16 processes exist at once.

```
  PID  PPID STATE     THR     MEM NAME
    1     0 run         1     12K init
    2     1 run         1     96K sh
   14     2 run         1      9K ps
```

| Column | Meaning |
|---|---|
| `PID`, `PPID` | the process and its parent (0: the kernel) |
| `STATE` | `run`; `exit N` (ended by itself with code N, its parent has not waited yet); `killed` (ended by a signal or Ctrl-C, not waited for yet) |
| `THR` | running threads, the main one included (0 once ended) |
| `MEM` | PSRAM plus fast RAM the process holds, in KB, rounded up |
| `NAME` | the program's name, cut at 15 characters |

`ps` takes no options.

The same list comes from [`ace_proc_list`](../../../developer/ace/ace-proc.md#ace_proc_list), and Settings has it as the Processes page. To stop a process, see [kill](kill.md).

## Exit status

0 on success, 1 on an unknown argument or when the list cannot be read.
