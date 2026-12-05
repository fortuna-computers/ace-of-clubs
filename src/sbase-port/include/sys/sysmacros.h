// newlib has no <sys/sysmacros.h>; sbase's ls reads device numbers with these.
// FAT has no device files, so any layout works. This is the Linux one.
#pragma once

#define major(dev) ((unsigned)(((dev) >> 8) & 0xfff))
#define minor(dev) ((unsigned)(((dev) & 0xff) | (((dev) >> 12) & 0xfff00)))
