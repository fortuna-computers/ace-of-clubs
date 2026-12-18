// JPEGDEC's C API (JPEG_openRAM, JPEG_decode, ...) as built by jpegdec.c: upstream's
// header picks it by __LINUX__, so a program includes this, not JPEGDEC.h.
#ifndef ACE_JPEGDEC_H
#define ACE_JPEGDEC_H
#define __LINUX__ 1
#include "JPEGDEC.h"
#endif
