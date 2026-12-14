// Ace of Clubs: CPU load and chip temperature (task 9.18a), for system
// monitors such as the window manager's panel.
#pragma once

#include <stdint.h>

#define ACE_CPU_CORES 2

// Microseconds since boot, per core. busy_us is the time the core spent
// outside its idle task. The load over an interval is
// (busy2 - busy1) / (total2 - total1): keep the previous sample.
typedef struct {
    uint64_t busy_us[ACE_CPU_CORES];
    uint64_t total_us[ACE_CPU_CORES];
} ace_cpu_times_t;

// Fill *out. -1 and EFAULT when out is NULL.
int ace_cpu_times(ace_cpu_times_t *out);

// The chip's die temperature in tenths of a degree Celsius (415 = 41.5 C).
// It reads warmer than the room, about +-2 C. -1 and EFAULT when tenths_c is
// NULL, EIO when the sensor fails.
int ace_temperature(int *tenths_c);
