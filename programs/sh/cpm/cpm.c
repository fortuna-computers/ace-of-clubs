// cpm: CP/M 2.2 on RunCPM (task 14.26b). RunCPM's own main() runs the emulator; this file
// is the program around it: the table of drives and the checks before it starts.
// Behavior: doc/user/apps/shell/cpm.md. Design: .claude/modules/apps/cpm.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define ACE_OS 1                  // RunCPM's main.c then includes our host layer
#define main runcpm_main
#include "runcpm/main.c"
#undef main

// Drive A: is the ROM disk (14.26c); CPM_A names another folder, for the tests that
// run before it exists (14.26b step 3).
#define ROM_DRIVE_A "/sys/cpm/A"
#define SD_DRIVE_B "/sd/cpm/B"

const char *cpm_drive_root[CPM_DRIVES];
uint16 cpm_ro_drives;

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// mkdir -p for "/sd/cpm/B/0": B: is created on first run.
static int make_drive_b(void) {
    static const char *const steps[] = {"/sd/cpm", SD_DRIVE_B, SD_DRIVE_B "/0"};
    for (size_t i = 0; i < sizeof steps / sizeof steps[0]; i++) {
        if (!is_dir(steps[i]) && mkdir(steps[i], 0777) != 0) {
            fprintf(stderr, "cpm: cannot create %s\n", steps[i]);
            return -1;
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: cpm\n");
        return 2;
    }
    const char *a = getenv("CPM_A");
    cpm_drive_root[0] = a != NULL ? a : ROM_DRIVE_A;
    cpm_ro_drives = 1 << 0;   // A: is read-only: a write gives CP/M's "Bdos Err on A: R/O"
    if (!is_dir(cpm_drive_root[0])) {
        fprintf(stderr, "cpm: drive A: %s not found\n", cpm_drive_root[0]);
        return 1;
    }
    if (is_dir("/sd") && make_drive_b() == 0)
        cpm_drive_root[1] = SD_DRIVE_B;
    else
        fprintf(stderr, "cpm: no SD card, drive B: unavailable\n");
    return runcpm_main(argc, argv);
}
