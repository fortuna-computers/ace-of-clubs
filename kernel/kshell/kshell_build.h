// When the firmware was built, for kshell's boot banner.
#pragma once

// Local time of the last build, "YYYY-MM-DD HH:MM". Defined in a file that
// main/build_time.cmake regenerates on every build: ESP-IDF's own stamp
// (esp_app_desc_t date/time) changes only when its source file recompiles.
extern const char kshell_build_time[];
