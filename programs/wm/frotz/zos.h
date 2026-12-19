// zos: shared declarations of the Frotz OS layer's files (14.28d). Includes the Frotz core's
// header, so it must not meet ui.h: the window side is zui.h.
#ifndef ZOS_H
#define ZOS_H

#include "frotz.h"
#include "zscreen_text.h"

// zos_screen.c
// Sends the lower window's pending text to the widget. Before any wait and at quit.
void zos_flush(void);
// Text the player typed, as part of the story's text (after Enter, or when the input is kept).
void zos_echo(const char *utf8, size_t n);
// The window's size changed: the header and the core's windows follow.
void zos_resized(void);

// zos_input.c
// The caret line is cleared and the tail typed so far becomes text: used when a read ends
// without the player's Enter (a new read, the end of the story).
void zos_commit_input(void);
// 1 when s is the line of a timed read still kept as the input line (the core redraws it).
int zos_swallow(const zchar *s);
// Frotz's os_tick pumps the window every so often; also at the end of the story.
void zos_run_until_closed(void);

// zos_misc.c
extern char zos_story_path[256];

#endif
