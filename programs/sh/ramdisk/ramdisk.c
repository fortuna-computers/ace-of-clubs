// ramdisk: show, create or delete the RAM drive /tmp (task 14.25a).
//
//   ramdisk                   show the drive, or "no RAM drive"
//   ramdisk create [SIZE]     SIZE is 64K-4M (default 1M)
//   ramdisk delete [-f]       -f closes files still open on it
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ace/fs.h>
#include <size_util.h>

#define DEFAULT_SIZE (1024u * 1024u)

static int usage(void)
{
    fprintf(stderr, "usage: ramdisk [create [SIZE] | delete [-f]]   (SIZE: 64K to 4M)\n");
    return 2;
}

static int show(void)
{
    ace_mount_t list[8];
    int n = ace_fs_mounts(list, 8);
    for (int i = 0; i < n; i++) {
        if (strcmp(list[i].path, "/tmp") == 0) {
            printf("/tmp: %llu KB, %llu KB free\n", (unsigned long long)(list[i].size / 1024),
                   (unsigned long long)(list[i].free / 1024));
            return 0;
        }
    }
    printf("no RAM drive\n");
    return 0;
}

static int create(int argc, char **argv)
{
    uint32_t bytes = DEFAULT_SIZE;
    if (argc > 3)
        return usage();
    if (argc == 3 && size_parse(argv[2], &bytes) != 0) {
        fprintf(stderr, "ramdisk: bad size '%s'\n", argv[2]);
        return usage();
    }
    if (ace_fs_ram_create(bytes) != 0) {
        fprintf(stderr, "ramdisk: create: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

static int delete_drive(int argc, char **argv)
{
    bool force = false;
    if (argc == 3 && strcmp(argv[2], "-f") == 0)
        force = true;
    else if (argc != 2)
        return usage();
    if (ace_fs_ram_delete(force) != 0) {
        if (errno == EBUSY)
            fprintf(stderr, "ramdisk: files are open on /tmp; use -f\n");
        else
            fprintf(stderr, "ramdisk: delete: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1)
        return show();
    if (strcmp(argv[1], "create") == 0)
        return create(argc, argv);
    if (strcmp(argv[1], "delete") == 0)
        return delete_drive(argc, argv);
    return usage();
}
