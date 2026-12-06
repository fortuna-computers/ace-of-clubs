// kshell's session: the banner, then commands until `exit` (kshell.c).
// kshell_freeze.c calls it with the computer frozen and the console taken.
#pragma once

// The command history and current directory stay for the next session.
void kshell_session(void);
