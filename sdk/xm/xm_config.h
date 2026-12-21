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

// The float math libxm calls. The ABI has no exp2f/log2f/sqrtf, and going through the
// double functions cost 0.75 ms per tick for 32 channels (18.4.1: a 466 s song took 17 s
// to measure), because exp2f runs per channel per tick for the pitch and sqrtf for the
// panning. So exp2f and sqrtf are single-precision here (error under 1e-5, far below
// what a pitch or a pan can show); log2f runs once per sample at load, so it stays a
// shim through double. After <math.h>, so its prototypes are not rewritten.
#include <math.h>
#include <stdint.h>
#include <string.h>

static inline float xm_exp2f(float x)
{
    if (x < -126.f) return 0.f;
    if (x > 126.f) x = 126.f;
    float fl = (float)(int)x;
    if (fl > x) fl -= 1.f;                  // floor
    float f = x - fl;                       // 0 <= f < 1
    float p = 1.f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f
              + f * (0.00961813f + f * (0.00133336f + f * 0.00015404f)))));
    uint32_t bits = (uint32_t)((int)fl + 127) << 23;   // 2^fl
    float scale;
    memcpy(&scale, &bits, sizeof scale);
    return p * scale;
}

static inline float xm_sqrtf(float x)
{
    if (!(x > 0.f)) return 0.f;
    uint32_t i;
    memcpy(&i, &x, sizeof i);
    i = (i >> 1) + 0x1fbd1df5;              // first guess within 4%
    float y;
    memcpy(&y, &i, sizeof y);
    y = .5f * (y + x / y);                  // three Newton steps: full float precision
    y = .5f * (y + x / y);
    return .5f * (y + x / y);
}

#define exp2f(x) xm_exp2f(x)
#define log2f(x) ((float)(log((double)(x)) * 1.4426950408889634))
#define sqrtf(x) xm_sqrtf(x)

// newlib's <assert.h> comes in with <math.h> and <string.h> and defines assert;
// drop it so upstream's own definition (xm_internal.h) is not a redefinition.
#include <string.h>
#undef assert
