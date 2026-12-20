# The Unix tools (sbase)

The standard Unix tools come from [sbase](https://git.suckless.org/sbase)
(suckless, MIT licence), ported with small changes. Each tool is its own
program in `/sys`. They follow POSIX where sbase does; sbase has fewer options
than GNU tools, and prints the reason for an error (`cat: open x: No such file
or directory`).

| Tool | What it does | Differences |
|---|---|---|
| `[`, `test` | test file types and compare strings and numbers | |
| `basename`, `dirname` | strip a path to its last part or its directory | |
| `cat` | print files | |
| `chmod` | set the execute and write bits | octal or `+x`, `a-w`...; only the execute and write bits stick |
| `cmp` | compare two files byte by byte | |
| `cp` | copy files and, with `-r`, directories | |
| `cut` | cut columns or fields from lines | |
| `date` | show the time; `date mmddHHMM[[CC]yy]` sets the clock and the clock chip | an impossible date rolls over into a later valid one |
| `du` | the size of files and directories | shows data size, not space used on the card; stops about 13 levels down |
| `echo` | print its arguments | |
| `env` | run a command with a changed environment; `env -i` empties it | ends with the command's status (126, 127 if it cannot start) |
| `false`, `true` | do nothing, failing or succeeding | |
| `find` | find files | `-exec` starts programs without `fork` |
| `grep` | search for patterns (extended regular expressions with `-E`) | |
| `head`, `tail` | the first or last lines; `tail -f` follows a file | |
| `uname` | print the system name, host name, version and machine | `-a` all, `-s -n -r -v -m`; see [sys/utsname.h](../../../developer/posix/utsname.md) |
| `kill` | send a signal (default TERM) to processes; `kill -l` lists the names | see [kill](../shell/kill.md) |
| `ls` | list a directory; `-l`, `-R` and so on | colors directories (blue), links (cyan) and executable files (green), none of them bold, when writing to a terminal and `NO_COLOR` is not set; no `.` or `..` entries; owners shown as numbers |
| `mkdir`, `rmdir` | make and remove directories | |
| `mv` | move or rename | on one volume; across volumes it copies and removes |
| `od` | dump files in octal and other formats | |
| `printenv` | print environment variables | |
| `printf` | formatted output | |
| `pwd` | print the current directory | |
| `rm` | remove files; `-r` directories | `-r` stops about 13 levels down; asks first for a read-only file |
| `sed` | stream editor | |
| `seq` | print a sequence of numbers | |
| `sleep` | wait | |
| `sort` | sort lines | |
| `strings` | print the text in binary files | |
| `tar` | create, list and extract tar archives; `-z` filters through gzip | `-z` runs `/sys/sh/gzip` and waits for it; no `-j`, `-J`, `-Z` or `-a` (their programs are not on the card); extraction stops at a symlink, hard link, device or FIFO entry; owners are ignored; `-m` is accepted |
| `tee` | copy input to files and output | |
| `touch` | change a file's time or create it | `-t` takes `YYYYMMDDhhmm` |
| `tr` | translate or delete characters | |
| `uniq` | remove repeated lines | |
| `wc` | count lines, words and bytes | |
| `which` | where a command is | |
| `xargs` | build command lines from input | with no command it fails (it looks for `/bin/echo`); batches at 16 KB |

There is no `chown` or `ln` among them (the file system has no owners or
links). `ps`, the process list, is not an sbase tool: see [ps](../shell/ps.md).

Regular expressions in `grep` and `sed` are musl's. The `-r` tree walks
(`rm`, `du`) use one open file per directory level, and a process has 16: see
[Oddities](../../oddities.md).
