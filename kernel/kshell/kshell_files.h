// kshell's file commands (kshell_files.c). Each command takes the split
// command line.
#pragma once

// kshell's current directory, for the prompt.
const char *kshell_cwd(void);

void kshell_cmd_ls(int argc, char **argv);
void kshell_cmd_cat(int argc, char **argv);
void kshell_cmd_catb(int argc, char **argv);
void kshell_cmd_cd(int argc, char **argv);
void kshell_cmd_pwd(int argc, char **argv);
void kshell_cmd_mkdir(int argc, char **argv);
void kshell_cmd_rm(int argc, char **argv);
void kshell_cmd_rmdir(int argc, char **argv);
void kshell_cmd_cp(int argc, char **argv);
void kshell_cmd_mv(int argc, char **argv);
void kshell_cmd_write(int argc, char **argv);
void kshell_cmd_mount(int argc, char **argv);
void kshell_cmd_eject(int argc, char **argv);
void kshell_cmd_part(int argc, char **argv);
void kshell_cmd_format(int argc, char **argv);
