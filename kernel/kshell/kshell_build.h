// When the firmware was built, for kshell's boot banner.
#pragma once

// Local time of the last build, "YYYY-MM-DD HH:MM". Defined in a file that
// main/build_time.cmake regenerates on every build: ESP-IDF's own stamp
// (esp_app_desc_t date/time) changes only when its source file recompiles.
extern const char kshell_build_time[];

// The git short hash of the build ("a1b2c3d", "-dirty" appended when the tree
// had changes, "unknown" outside a git tree), for uname(). Same file, same
// refresh: a commit that changes no kernel source leaves the old hash.
extern const char kshell_git_hash[];
