// The screen saver's rules (wm_saver.h, task 9.29b).
#include "wm_saver.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool enabled(const wm_saver_state *s)
{
    return s->idle_ms > 0 && s->name[0] != '\0' && strcmp(s->name, "none") != 0;
}

bool wm_saver_name_ok(const char *name)
{
    if (name == NULL || name[0] == '\0' || strlen(name) >= WM_SAVER_NAME_MAX
        || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return false;
    for (const char *c = name; *c != '\0'; c++) {   // the path goes through a command line
        if (!isalnum((unsigned char)*c) && *c != '.' && *c != '_' && *c != '-')
            return false;
    }
    return true;
}

void wm_saver_configure(wm_saver_state *s, const char *name, const char *minutes, long now,
                        bool *bad)
{
    long min = WM_SAVER_MINUTES_DEFAULT;
    *bad = false;
    if (minutes != NULL && minutes[0] != '\0') {
        char *end;
        long v = strtol(minutes, &end, 10);
        if (*end == '\0' && v >= 0 && v <= 10000)
            min = v;
        else
            *bad = true;
    }
    snprintf(s->name, sizeof s->name, "%s", name != NULL ? name : "");
    s->idle_ms = min * 60000;
    s->last_input = now;
    s->tried = false;
}

void wm_saver_input(wm_saver_state *s, long now)
{
    s->last_input = now;
    s->tried = false;
}

bool wm_saver_due(const wm_saver_state *s, long now, bool card_lent)
{
    return enabled(s) && s->pid < 0 && !s->tried && !card_lent
           && now - s->last_input >= s->idle_ms;
}

int wm_saver_timeout(const wm_saver_state *s, long now)
{
    if (!enabled(s) || s->pid >= 0 || s->tried)
        return -1;
    long left = s->idle_ms - (now - s->last_input);
    return left > 0 ? (int)(left > 2000000000L ? 2000000000L : left) : 0;
}

void wm_saver_started(wm_saver_state *s, int pid)
{
    if (pid < 0) {
        s->tried = true;
        s->pid = -1;
    } else
        s->pid = pid;
}

bool wm_saver_ended(wm_saver_state *s, int pid, long now)
{
    if (pid < 0 || s->pid != pid)
        return false;
    s->pid = -1;
    s->last_input = now;   // it ended on input, or died: count from here
    return true;
}
