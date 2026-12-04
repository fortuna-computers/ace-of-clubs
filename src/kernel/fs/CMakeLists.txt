# File system: SD card FAT partitions in the VFS (see doc/modules/kernel/filesystem.md).
# fs_mbr.c is plain C with no ESP-IDF calls, so it is also unit-tested on the
# host (`make test`, sources in test/).
idf_component_register(SRCS "fs.c" "fs_disk.c" "fs_mbr.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES sd fatfs vfs log)
