# memwatch

Show how much memory is free, or log it to a file over hours or days.

## Synopsis

```
memwatch
memwatch -l FILE [-i SECONDS]
```

## Description

With no arguments, `memwatch` prints one line with both heaps and the number of processes:

```
internal free=61440 largest=40960 min=52224 total=204800 psram free=5242880 largest=4980736 procs=4
```

`internal` is the fast RAM shared with the kernel; a new program's task stack (up to 16 KB) goes there when one block of it is that large and 32 KB stay free, else to PSRAM (slower), so a low `largest` means new programs get PSRAM stacks. `min` is the lowest `free` has been since boot. Sizes are in bytes.

With `-l FILE`, it appends one CSV line every `SECONDS` (default 60, 1 to 86400) and keeps going until it is killed, so run it in the background (or as a service, see [service](service.md)). The file gets a header line starting with `#`, then `uptime_s,int_free,int_largest,int_min,psram_free,nprocs`. When the largest internal block falls under 24 KB, the lines `# PID NAME INTERNAL_BYTES PSRAM_BYTES` for every process follow the sample, so the log shows who was running when RAM got tight.

To read such a log: a step down in `int_free` is one event; a steady slope is a leak.

The same numbers come from [`ace_mem_info`](../../../developer/ace/ace-mem.md) and [`ace_proc_list`](../../../developer/ace/ace-proc.md#ace_proc_list).

## Exit status

0 on success, 1 when the file cannot be opened or written, 2 on a usage error.
