// kshell's file commands (kshell_files.c) and the output helper they share
// with kshell.c. Each command takes the TTY and the split command line.
#pragma once

#include <stdbool.h>

#include "drivers/tty.h"

// printf to the TTY; lines longer than 159 characters are cut.
void kshell_print(tty_t *tty, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

// Whether the user pressed Ctrl-C since the last call; then it prints "^C"
// and a newline. Commands with long output call it between lines (or
// blocks) and stop when it says so. Other keys typed meanwhile are dropped.
bool kshell_interrupted(tty_t *tty);

// kshell's current directory, for the prompt.
const char *kshell_cwd(void);

void kshell_cmd_ls(tty_t *tty, int argc, char **argv);
void kshell_cmd_cat(tty_t *tty, int argc, char **argv);
void kshell_cmd_catb(tty_t *tty, int argc, char **argv);
void kshell_cmd_cd(tty_t *tty, int argc, char **argv);
void kshell_cmd_pwd(tty_t *tty, int argc, char **argv);
void kshell_cmd_mkdir(tty_t *tty, int argc, char **argv);
void kshell_cmd_rm(tty_t *tty, int argc, char **argv);
void kshell_cmd_rmdir(tty_t *tty, int argc, char **argv);
void kshell_cmd_cp(tty_t *tty, int argc, char **argv);
void kshell_cmd_mv(tty_t *tty, int argc, char **argv);
void kshell_cmd_write(tty_t *tty, int argc, char **argv);
void kshell_cmd_mount(tty_t *tty, int argc, char **argv);
void kshell_cmd_eject(tty_t *tty, int argc, char **argv);
void kshell_cmd_part(tty_t *tty, int argc, char **argv);
void kshell_cmd_format(tty_t *tty, int argc, char **argv);
