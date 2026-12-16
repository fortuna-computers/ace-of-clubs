// libxm's load.c, unchanged, with our build options (xm_config.h). One wrapper per
// upstream file: xm_internal.h has no include guard, so they cannot share a file.
#include "xm_config.h"
// upstream compares an int with a uint32_t inside an assert (a no-op here)
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "src/load.c"
