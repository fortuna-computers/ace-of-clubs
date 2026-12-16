// ide_seq.h -- a run's commands (task 14.24e): Play of Lua, Check and Build to Lua are one command,
// Play of Teal two (build, play), a Git item up to three (add, commit, push). The next one starts only when the one before exited 0; the result
// line says how the run ended. Pure: no spawning here (ide_run.c does that).
#ifndef IDE_SEQ_H
#define IDE_SEQ_H
#include <stdbool.h>
#include <stddef.h>

#define IDE_SEQ_MAX 3        // commands in one run
#define IDE_SEQ_ARGS 40      // arguments of one command, argv[0] included
#define IDE_SEQ_STEP 16      // a step's name ("commit"), with its NUL

typedef enum {
    IDE_SEQ_PLAY,            // "[exited N]"; "[build failed]" when the step named "build" fails (5.4k)
    IDE_SEQ_GIT,             // "[git failed: STEP, exit N]" at the first failure, else "[exited 0]"
    IDE_SEQ_CHECK,           // tl check: "[check passed]" on 0, else "[check failed]"
    IDE_SEQ_BUILD,           // tl_build.lua --all: "[build done]" on 0, else "[build failed]"
} ide_seq_kind;

typedef struct {
    ide_seq_kind kind;
    bool teal;               // Play of a Teal project: its commands run with LUA_PATH on .compiled/
    int n, cur;              // commands queued; the one running (or next to run)
    char step[IDE_SEQ_MAX][IDE_SEQ_STEP];
    char *argv[IDE_SEQ_MAX][IDE_SEQ_ARGS + 1];   // each NULL-ended, the strings owned
} ide_seq;

void ide_seq_init(ide_seq *s, ide_seq_kind kind);
// Queue a command (argv NULL-ended, copied); step names it in the failure line.
// 0, or -1 and errno: ENOSPC (IDE_SEQ_MAX queued), E2BIG (too many arguments),
// EINVAL (empty argv or step), ENOMEM.
int ide_seq_push(ide_seq *s, const char *step, char *const argv[]);
// The command to run now (NULL: none left); *step its name if step isn't NULL.
char *const *ide_seq_current(const ide_seq *s, const char **step);
// The current command exited with code: true when the next command should start (code 0
// and one is left); false when the run is over, with its result line in line ("" none).
bool ide_seq_exited(ide_seq *s, int code, char *line, size_t size);
void ide_seq_free(ide_seq *s);   // the strings; s is empty after, of the same kind

#endif
