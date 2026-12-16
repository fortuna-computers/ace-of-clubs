// libxm's build options (what its CMake passes as -D flags, 16.39c) and the
// shims for the math our ABI lacks. Included by libxm.c before the upstream
// sources, and by xmfile.c, because xm.h reads XM_SAMPLE_RATE and XM_LOOPING_TYPE.
#pragma once

// Upstream's release setting: its asserts become hints to the compiler (the ABI has no
// __assert_func).
#define NDEBUG 1

#define XM_VERBOSE 0
#define XM_LINEAR_INTERPOLATION 1
#define XM_RAMPING 1
#define XM_LIBXM_DELTA_SAMPLES 1
#define XM_STRINGS 1
#define XM_TIMING_FUNCTIONS 0
#define XM_MUTING_FUNCTIONS 0
#define XM_SAMPLE_RATE 0        // set at run time with xm_set_sample_rate()
#define XM_MICROSTEP_BITS 12
#define XM_PANNING_TYPE 8       // full stereo panning
#define XM_LOOPING_TYPE 2       // set at run time with xm_set_max_loop_count()
#define XM_DISABLED_EFFECTS 0ULL
#define XM_DISABLED_VOLUME_EFFECTS 0ULL
#define XM_DISABLED_FEATURES 0ULL

// The float math libxm calls, mapped to the double functions in sdk/symbols.txt
// (the ABI has no exp2f/log2f/sqrtf). They run once per note or per tick, not
// per sample, so the double cost does not matter. After <math.h>, so its
// prototypes are not rewritten.
#include <math.h>

#define exp2f(x) ((float)exp((double)(x) * 0.69314718055994531))
#define log2f(x) ((float)(log((double)(x)) * 1.4426950408889634))
#define sqrtf(x) ((float)sqrt((double)(x)))

// newlib's <assert.h> comes in with <math.h> and <string.h> and defines assert;
// drop it so upstream's own definition (xm_internal.h) is not a redefinition.
#include <string.h>
#undef assert
