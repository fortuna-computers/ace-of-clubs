# kshell: the kernel shell (see doc/modules/kernel/kshell.md).
# kshell_line.c, kshell_parse.c, kshell_path.c and kshell_format.c are plain C with no ESP-IDF calls, so
# they are also unit-tested on the host (`make test`, sources in test/).
idf_component_register(SRCS "kshell.c" "kshell_files.c" "kshell_line.c" "kshell_mem.c"
                            "kshell_parse.c" "kshell_path.c" "kshell_format.c"
                       INCLUDE_DIRS "include"
                       REQUIRES tty sd fs
                       PRIV_REQUIRES hal soc log)
