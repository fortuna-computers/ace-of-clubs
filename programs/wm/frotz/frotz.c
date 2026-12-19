// frotz: the Z-machine player (task 14.28). A window with its own screen widget (zscreen) on
// the vendored Frotz core (programs/lib/frotz/); the core's os_* functions are zos_*.c.
//
//   frotz [STORY|DIR]
//
// STORY is a Z-code file (versions 1-5, 7, 8; .zblorb too). With none, a list of the stories in
// /sys/zcode asks for one; a DIR lists that folder's stories instead. The core's own main is renamed (-Dmain=frotz_core_main in rom.cmake) because
// it parses the command line, sets up the screen and runs the whole game.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "zui.h"

#undef main
int frotz_core_main(int argc, char **argv);
void zos_resized(void);                 // zos_screen.c (its header needs the core's, not ours)
extern char zos_story_path[256];        // zos_misc.c

// Reads the story's first byte: its version for a plain file. Fills why on failure.
static int check_story(const char *path, char *why, size_t size)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        snprintf(why, size, "can't open %s: %s", path, strerror(errno));
        return -1;
    }
    unsigned char head[4];
    size_t n = fread(head, 1, sizeof head, f);
    int err = ferror(f) ? errno : 0;
    fclose(f);
    if (err != 0) {
        snprintf(why, size, "can't read %s: %s", path, strerror(err));
        return -1;
    }
    if (n < 4) {
        snprintf(why, size, "%s is not a story file (too short)", path);
        return -1;
    }
    if (head[0] == 6) {
        snprintf(why, size, "%s: version 6 stories are not supported", path);
        return -1;
    }
    return 0;
}

// The window title: the file's name without folder or extension.
static void title_of(const char *path, char *out, size_t size)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char name[200];
    snprintf(name, sizeof name, "%s", base);
    char *dot = strrchr(name, '.');
    if (dot != NULL && dot != name)
        *dot = '\0';
    snprintf(out, size, "Frotz - %s", name);
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: frotz [STORY|DIR]\n");
        return 2;
    }
    char why[320];
    struct stat st;
    // No argument, or a folder: the picker lists its stories.
    const char *pick_dir = argc == 1 ? "/sys/zcode" : NULL;
    if (argc == 2 && stat(argv[1], &st) == 0 && S_ISDIR(st.st_mode))
        pick_dir = argv[1];
    if (argc == 2 && pick_dir == NULL) {
        snprintf(zos_story_path, sizeof zos_story_path, "%s", argv[1]);
        if (check_story(zos_story_path, why, sizeof why) != 0) {
            fprintf(stderr, "frotz: %s\n", why);
            if (zui_open("Frotz") == 0) {
                zui_message(why, 1);
                zui_close();
            }
            return 1;
        }
    }
    char title[256] = "Frotz";
    if (argc == 2 && pick_dir == NULL)
        title_of(zos_story_path, title, sizeof title);
    if (zui_open(title) != 0)
        return 1;
    if (pick_dir != NULL) {
        if (!zui_pick_list(pick_dir, zos_story_path, sizeof zos_story_path)) {
            zui_close();
            return 0;
        }
        if (check_story(zos_story_path, why, sizeof why) != 0) {
            fprintf(stderr, "frotz: %s\n", why);
            zui_message(why, 1);
            zui_close();
            return 1;
        }
        title_of(zos_story_path, title, sizeof title);
        zui_set_title(title);
    }
    zui_on_resize(zos_resized);
    char *args[] = { "frotz", zos_story_path, NULL };
    return frotz_core_main(2, args);
}
