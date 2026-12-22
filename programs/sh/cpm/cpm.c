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

// Drives A: to D: are the ROM disk (read-only): A: CP/M's tools, B: languages, C: applications,
// D: games. E: to P: are folders on the SD card: E: (/sd/cpm/E) is created on the first run and is
// the start drive; F: to P: exist when their folder /sd/cpm/<X> does.
#define ROM_DRIVES 4
#define SD_ROOT "/sd/cpm"
#define SD_FIRST ROM_DRIVES       // E:
#define SD_USER_DRIVES_FIRST 5    // F:

// -m MHZ: every (MHZ * this) instructions RunCPM sleeps out its 10 ms slice. The sleep ends on
// a FreeRTOS tick, so a slice lasts 20 ms here: measured with a Z80 loop of known T-states
// (6.5 per instruction), 3000 makes -m the speed of a real Z80. 60000 must fit uint16.
#define INSTRUCTIONS_PER_SLICE_PER_MHZ 3000
#define MHZ_MAX 20

const char *cpm_drive_root[CPM_DRIVES];
uint16 cpm_ro_drives;

static char rom_root[ROM_DRIVES][12];      // "/sys/cpm/A"
static char sd_root[CPM_DRIVES][16];       // "/sd/cpm/E"

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int make_dir(const char *path) {
    if (!is_dir(path) && mkdir(path, 0777) != 0) {
        fprintf(stderr, "cpm: cannot create %s\n", path);
        return -1;
    }
    return 0;
}

// Drive `d`'s folder on the SD card with its user 0 folder, created when missing.
static int make_sd_drive(int d) {
    char user0[24];
    snprintf(user0, sizeof user0, "%s/0", sd_root[d]);
    return make_dir(sd_root[d]) == 0 && make_dir(user0) == 0 ? 0 : -1;
}

// The SD card's drives: E: always (created), and F: to P: where their folder exists.
// Returns 0 when E: is usable.
static int setup_sd_drives(void) {
    for (int d = SD_FIRST; d < CPM_DRIVES; d++)
        snprintf(sd_root[d], sizeof sd_root[d], SD_ROOT "/%c", 'A' + d);
    if (make_dir(SD_ROOT) != 0)
        return -1;
    // Before 18.8 B: was the SD drive: carry its files over to E: once.
    if (is_dir(SD_ROOT "/B") && !is_dir(sd_root[SD_FIRST])) {
        if (rename(SD_ROOT "/B", sd_root[SD_FIRST]) == 0)
            printf("cpm: moved " SD_ROOT "/B to %s (drive E:)\n", sd_root[SD_FIRST]);
        else
            fprintf(stderr, "cpm: cannot move " SD_ROOT "/B to %s\n", sd_root[SD_FIRST]);
    }
    if (make_sd_drive(SD_FIRST) != 0)
        return -1;
    cpm_drive_root[SD_FIRST] = sd_root[SD_FIRST];
    for (int d = SD_USER_DRIVES_FIRST; d < CPM_DRIVES; d++) {
        if (is_dir(sd_root[d]) && make_sd_drive(d) == 0)
            cpm_drive_root[d] = sd_root[d];
    }
    return 0;
}

// The MHZ of "cpm [-m MHZ]", 0 without the option, -1 on a bad command line.
static int parse_mhz(int argc, char **argv) {
    if (argc == 1)
        return 0;
    if (argc != 3 || strcmp(argv[1], "-m") != 0)
        return -1;
    char *end;
    long mhz = strtol(argv[2], &end, 10);
    if (end == argv[2] || *end != '\0' || mhz < 1 || mhz > MHZ_MAX)
        return -1;
    return (int)mhz;
}

int main(int argc, char **argv) {
    int mhz = parse_mhz(argc, argv);
    if (mhz < 0) {
        fprintf(stderr, "usage: cpm [-m MHZ]\n");
        return 2;
    }
    for (int d = 0; d < ROM_DRIVES; d++) {
        snprintf(rom_root[d], sizeof rom_root[d], "/sys/cpm/%c", 'A' + d);
        if (is_dir(rom_root[d])) {
            cpm_drive_root[d] = rom_root[d];
            cpm_ro_drives |= 1 << d;   // a write gives CP/M's "Bdos Err on A: R/O"
        } else if (d == 0) {
            fprintf(stderr, "cpm: drive A: %s not found\n", rom_root[d]);
            return 1;
        }
    }
    currentDrive = 0;                  // the start drive: A: unless the SD card brings E:
    if (is_dir("/sd") && setup_sd_drives() == 0)
        currentDrive = SD_FIRST;
    else
        fprintf(stderr, "cpm: no SD card, drive E: unavailable\n");
    mask8bit = 0xff;                   // all 8 bits reach the console: CP437 (18.8.5)
    cpuDelayInstructions = mhz * INSTRUCTIONS_PER_SLICE_PER_MHZ;   // 0: flat out
    return runcpm_main(argc, argv);
}
