// kshell's `edit FILE` (kshell_edit.c): a small nano-like full-screen
// editor. Arrows, Home/End, PgUp/PgDn, typing, Backspace, Delete, Enter;
// Ctrl-S saves, Ctrl-Q quits (asking first if the text changed). Files up
// to 64 KB; long lines scroll sideways.
#pragma once

void kshell_cmd_edit(int argc, char **argv);
