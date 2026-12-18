// JPEGDEC (sdk/jpegdec/jpeg.inl, upstream unchanged) built as C for our programs
// (task 16.50a). Upstream's own C API is chosen by __LINUX__ (memory and stdio
// readers, JPEG_* functions); the SIMD paths are for other chips. See README.ace.
#define __LINUX__ 1
#define NO_SIMD 1
// Warnings silenced (upstream stays unchanged): the (int)(int64_t) pointer casts
// that align a buffer (fine on 32-bit), a shift of -1, and the file/flash
// readers we do not use.
#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#pragma GCC diagnostic ignored "-Wshift-negative-value"
#pragma GCC diagnostic ignored "-Wunused-function"
#include "JPEGDEC.h"
// The header turns NEON on by itself on arm64 (a host build on a Pi), whatever NO_SIMD says.
#undef HAS_NEON
#include "jpeg.inl"
