// libspng (sdk/spng/spng.c, upstream unchanged) built for our programs (task
// 16.50a) on our zlib: no SIMD paths (they are for x86 and arm64), no threads.
#define SPNG_DISABLE_OPT 1
// The ABI has pow but not powf; libspng uses powf only to build its gamma tables.
#include <math.h>
#define powf(x, y) ((float)pow((x), (y)))
#include "spng.c"
