// zos_misc: the rest of Frotz's OS layer for the window (14.28d): the story file and the names
// derived from it, the save file dialog, warnings, fatal errors and the end of the story.
#include "zos.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "zmap.h"
#include "zui.h"
#include "../../sh/dfrotz/dblorb.h"

char zos_story_path[256];

bool quiet_mode = TRUE;         // dblorb.c's
extern bb_result_t blorb_res;
bb_err_t dumb_blorb_init(char *filename);

static char *dup_cat(const char *a, const char *b)
{
    size_t n = strlen(a) + strlen(b) + 1;
    char *s = malloc(n);
    if (s == NULL) {
        fprintf(stderr, "frotz: out of memory\n");
        exit(1);
    }
    snprintf(s, n, "%s%s", a, b);
    return s;
}

// argv[1] is the story (frotz.c checked that it opens).
void os_process_arguments(int argc, char *argv[])
{
    (void)argc;
    f_setup.story_file = strdup(argv[1]);
    const char *slash = strrchr(argv[1], '/');
    f_setup.story_name = strdup(slash ? slash + 1 : argv[1]);
    char *dot = strrchr(f_setup.story_name, '.');
    if (dot != NULL)
        *dot = '\0';
    f_setup.script_name = dup_cat(f_setup.story_name, EXT_SCRIPT);
    f_setup.command_name = dup_cat(f_setup.story_name, EXT_COMMAND);
    f_setup.save_name = dup_cat(f_setup.story_name, EXT_SAVE);
    f_setup.aux_name = dup_cat(f_setup.story_name, EXT_AUX);
}

FILE *os_load_story(void)
{
    FILE *fp;
    if (dumb_blorb_init(f_setup.story_file) == bb_err_Format)
        fprintf(stderr, "frotz: %s: a Blorb file with no usable map\n", f_setup.story_file);
    fp = fopen(f_setup.story_file, "rb");
    if (fp != NULL && f_setup.exec_in_blorb)
        fseek(fp, blorb_res.data.startpos, SEEK_SET);
    return fp;
}

int os_storyfile_seek(FILE *fp, long offset, int whence)
{
    if (f_setup.exec_in_blorb) {
        switch (whence) {
        case SEEK_END:
            return fseek(fp, blorb_res.data.startpos + blorb_res.length + offset, SEEK_SET);
        case SEEK_CUR:
            return fseek(fp, offset, SEEK_CUR);
        default:
            return fseek(fp, blorb_res.data.startpos + offset, SEEK_SET);
        }
    }
    return fseek(fp, offset, whence);
}

int os_storyfile_tell(FILE *fp)
{
    if (f_setup.exec_in_blorb)
        return ftell(fp) - blorb_res.data.startpos;
    return ftell(fp);
}

int os_random_seed(void)
{
    return (int)((time(NULL) ^ (clock() << 4)) & 0x7fff);
}

// ---- Files ---------------------------------------------------------------------------------------

// The folder for saves under $HOME (made on first use); /sd when there is no home folder.
static const char *saves_home(void)
{
    static char home[200];
    const char *h = getenv("HOME");
    if (h != NULL && h[0] != '\0') {
        snprintf(home, sizeof home, "%s/zsaves", h);
        if (mkdir(home, 0777) == 0 || errno == EEXIST)
            return h;
    }
    mkdir("/sd/zsaves", 0777);
    return "/sd";
}

char *os_read_file_name(const char *default_name, int flag)
{
    const char *ext, *title, *filter;
    int save = 0;
    switch (flag) {
    case FILE_SAVE:     ext = EXT_SAVE; title = "Save Game"; filter = "Saved games|*.qzl|All files|*"; save = 1; break;
    case FILE_RESTORE:  ext = EXT_SAVE; title = "Restore Game"; filter = "Saved games|*.qzl|All files|*"; break;
    case FILE_SCRIPT:   ext = ".txt"; title = "Transcript"; filter = "Text files|*.txt|All files|*"; save = 1; break;
    case FILE_RECORD:   ext = ".rec"; title = "Record Commands"; filter = "Command files|*.rec|All files|*"; save = 1; break;
    case FILE_PLAYBACK: ext = ".rec"; title = "Play Back Commands"; filter = "Command files|*.rec|All files|*"; break;
    default:
        return NULL;            // the game's preferences file: not kept
    }
    zos_flush();
    zos_commit_input();
    char path[256];
    if (zm_save_path(path, sizeof path, saves_home(), default_name, ext) != 0) {
        fprintf(stderr, "frotz: save file name too long: %s\n", default_name);
        return NULL;
    }
    if (!zui_file_dialog(save, title, filter, path, sizeof path))
        return NULL;
    return strdup(path);
}

// ---- Warnings, errors and the end ----------------------------------------------------------------

void os_warn(const char *s, ...)
{
    va_list m;
    va_start(m, s);
    fprintf(stderr, "frotz: warning: ");
    vfprintf(stderr, s, m);
    fprintf(stderr, "\n");
    va_end(m);
}

void os_fatal(const char *s, ...)
{
    char msg[300];
    va_list m;
    va_start(m, s);
    vsnprintf(msg, sizeof msg, s, m);
    va_end(m);
    zos_flush();
    fprintf(stderr, "frotz: fatal error: %s\n", msg);
    char box[340];
    snprintf(box, sizeof box, "Fatal error: %s", msg);
    zui_message(box, 1);
    zui_close();
    exit(1);
}

void os_quit(int status)
{
    if (status == 0) {
        zos_flush();
        static const char bye[] = "\n[The story has ended. Close the window to leave.]\n";
        zos_echo(bye, sizeof bye - 1);
        zos_run_until_closed();
    }
    zui_close();
    exit(status);
}
