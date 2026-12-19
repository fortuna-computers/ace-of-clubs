// acetest: checks the kernel functions programs get (task 4.1): kill(),
// ace_proc_list, ace_tty_is_shown, the card calls of <ace/fs.h> and
// <ace/sd.h>, <ace/utf8.h>, <ace/path.h>, getentropy. Needs a mounted card at /sd.
// Prints one line per failed check and a summary.
// acetest eject: also ejects and remounts the card, and rewrites its last
// sector with its own bytes while it is unmounted (no file may be open).
// acetest gpu: also puts the graphics card back in terminal mode.
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <ace.h>
#include <ace/fs.h>
#include <ace/gpu.h>
#include <ace/mem.h>
#include <ace/sys.h>
#include <ace/path.h>
#include <ace/proc.h>
#include <ace/sd.h>
#include <ace/tty.h>
#include <ace/utf8.h>

extern char **environ;

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s (errno %d %s)\n", __LINE__,   \
                    #cond, errno, strerror(errno));                         \
        }                                                                   \
    } while (0)

static pid_t spawn_sleeper(void)
{
    char *argv[] = { "sleep", "30", NULL };
    pid_t pid = -1;
    if (posix_spawnp(&pid, "sleep", NULL, NULL, argv, environ) != 0)
        return -1;
    return pid;
}

static const ace_proc_info_t *find(const ace_proc_info_t *list, int n, int pid)
{
    for (int i = 0; i < n; i++)
        if (list[i].pid == pid)
            return &list[i];
    return NULL;
}

static void test_kill(void)
{
    pid_t child = spawn_sleeper();
    CHECK(child > 0);

    ace_proc_info_t list[16];
    int n = ace_proc_list(list, 16);
    CHECK(n >= 3);   // init, sh, this, the sleeper
    const ace_proc_info_t *me = find(list, n, getpid());
    CHECK(me != NULL && strcmp(me->name, "acetest") == 0 && me->state == ACE_PROC_RUNNING);
    CHECK(me != NULL && me->mem_psram > 0);
    const ace_proc_info_t *kid = find(list, n, child);
    CHECK(kid != NULL && kid->parent == getpid());
    CHECK(ace_proc_list(list, 1) == 1);

    CHECK(kill(child, 0) == 0);
    errno = 0;
    CHECK(kill(child, SIGSTOP) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(kill(child, 99) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(kill(-1, SIGTERM) == -1 && errno == EINVAL);
    CHECK(kill(child, SIGCHLD) == 0);   // ignored: still running
    CHECK(kill(child, 0) == 0);
    errno = 0;
    CHECK(kill(1, SIGTERM) == -1 && errno == EPERM);
    CHECK(kill(1, 0) == 0);

    CHECK(kill(child, SIGTERM) == 0);
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 128 + SIGTERM);
    errno = 0;
    CHECK(kill(child, 0) == -1 && errno == ESRCH);
    errno = 0;
    CHECK(kill(-30000, SIGTERM) == -1 && errno == ESRCH);
}

// getentropy (task 8.12a): POSIX's limits, and the bytes look random.
static void test_entropy(void)
{
    unsigned char a[257], b[32];
    CHECK(getentropy(a, 0) == 0);
    CHECK(getentropy(a, 256) == 0);
    errno = 0;
    CHECK(getentropy(a, 257) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(getentropy(NULL, 16) == -1 && errno == EFAULT);
    CHECK(getentropy(a, 32) == 0 && getentropy(b, 32) == 0);
    CHECK(memcmp(a, b, 32) != 0);
    bool all_zero = true;
    for (int i = 0; i < 32; i++)
        if (b[i] != 0)
            all_zero = false;
    CHECK(!all_zero);
}

static void test_tty(void)
{
    CHECK(ace_tty_is_shown(1) == 1);
    errno = 0;
    CHECK(ace_tty_is_shown(9) == -1 && errno == EBADF);
}

static void test_card(void)
{
    ace_mount_t m[8];
    int n = ace_fs_mounts(m, 8);
    int sd = -1, rom = -1;
    for (int i = 0; i < n; i++) {
        if (strcmp(m[i].path, "/sd") == 0)
            sd = i;
        if (strcmp(m[i].path, "/sys") == 0)
            rom = i;
    }
    CHECK(rom >= 0 && m[rom].slot == -1 && strcmp(m[rom].type, "ROM") == 0 && m[rom].read_only);
    CHECK(sd >= 0 && strncmp(m[sd].type, "FAT", 3) == 0 && m[sd].size > 0 && !m[sd].read_only);
    if (sd >= 0)
        printf("/sd: %s, %llu MB, %llu MB free\n", m[sd].type,
               (unsigned long long)(m[sd].size >> 20), (unsigned long long)(m[sd].free >> 20));

    ace_partition_t p[ACE_PARTITION_MAX];
    int np = ace_fs_partitions(p, ACE_PARTITION_MAX);
    CHECK(np == 4 || np == 1);
    CHECK(np > 0 && p[0].skip[0] == '\0' && p[0].count > 0);

    CHECK(ace_sd_present());
    ace_sd_info_t info;
    CHECK(ace_sd_info(&info) == 0 && info.sector_count > 0 && info.year >= 2000);
    printf("card: %s %s, %lu sectors, %d-%02d\n", info.type, info.name,
           (unsigned long)info.sector_count, info.year, info.month);

    static unsigned char sector[ACE_SD_SECTOR_SIZE];
    CHECK(ace_sd_read(0, sector, 1) == 0);
    CHECK(sector[510] == 0x55 && sector[511] == 0xAA);
    errno = 0;
    CHECK(ace_sd_read(info.sector_count, sector, 1) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_sd_write(0, sector, 1) == -1 && errno == EBUSY);   // mounted

    CHECK(ace_fs_open_files() == 0);
    FILE *f = fopen("/sd/acetest.tmp", "w");
    CHECK(f != NULL);
    CHECK(ace_fs_open_files() == 1);
    errno = 0;
    CHECK(ace_fs_eject(false) == -1 && errno == EBUSY);
    if (f != NULL)
        fclose(f);
    remove("/sd/acetest.tmp");
    errno = 0;
    CHECK(ace_fs_mount() == -1 && errno == EBUSY);   // already mounted
}

// Eject, rewrite the last sector with its own bytes, mount again.
static void test_eject(void)
{
    ace_sd_info_t info;
    CHECK(ace_sd_info(&info) == 0);
    uint32_t last = info.sector_count - 1;
    static unsigned char before[ACE_SD_SECTOR_SIZE], after[ACE_SD_SECTOR_SIZE];
    CHECK(ace_sd_read(last, before, 1) == 0);

    CHECK(ace_fs_eject(false) == 0);
    ace_mount_t m[8];
    int n = ace_fs_mounts(m, 8);
    CHECK(n >= 1 && strcmp(m[0].path, "/sys") == 0);   // and /tmp, the RAM drive
    CHECK(n == 1 || (n == 2 && strcmp(m[1].path, "/tmp") == 0 && m[1].slot == -1));
    CHECK(ace_sd_write(last, before, 1) == 0);
    CHECK(ace_sd_read(last, after, 1) == 0 && memcmp(before, after, sizeof before) == 0);
    CHECK(ace_fs_eject(false) == 0);   // nothing mounted: fine
    CHECK(ace_fs_mount() == 0);
    CHECK(ace_fs_mounts(m, 8) >= 2);
}

static void test_utf8_path(void)
{
    ace_utf8_decoder_t d;
    ace_utf8_reset(&d);
    CHECK(ace_utf8_feed(&d, (char)0xC3) == 0);
    CHECK(ace_utf8_feed(&d, (char)0xA9) == 2 && memcmp(d.buf, "\xC3\xA9", 2) == 0);
    CHECK(ace_utf8_feed(&d, 'a') == 1);
    CHECK(ace_utf8_last_start("ca\xC3\xA9", 4) == 2);

    char out[ACE_PATH_SIZE];
    CHECK(ace_path_resolve("/sd/a", "../b/./c/", out, sizeof out) && strcmp(out, "/sd/b/c") == 0);
    CHECK(ace_path_resolve("/sd", "/sys//tests", out, sizeof out) && strcmp(out, "/sys/tests") == 0);
    CHECK(!ace_path_resolve("/", "abcdef", out, 4));
}

static void check_heap(const ace_heap_info_t *h)
{
    CHECK(h->total > 0 && h->free <= h->total);
    CHECK(h->largest <= h->free && h->min_free <= h->free);
}

// free before and after taking a block of size bytes from one heap.
static void check_moves(const char *what, void *(*take)(size_t), size_t size, bool psram)
{
    ace_mem_info_t a, b;
    CHECK(ace_mem_info(&a) == 0);
    void *p = take(size);
    if (p == NULL) {
        printf("acetest: %s allocation refused, skipping its free-memory check\n", what);
        return;
    }
    CHECK(ace_mem_info(&b) == 0);
    size_t before = psram ? a.psram.free : a.internal.free;
    size_t during = psram ? b.psram.free : b.internal.free;
    CHECK(during + size <= before);
    free(p);
    CHECK(ace_mem_info(&b) == 0);
    size_t after = psram ? b.psram.free : b.internal.free;
    CHECK(after + 4096 >= before);   // other tasks allocate meanwhile
}

static void test_sys(void)
{
    errno = 0;
    CHECK(ace_cpu_times(NULL) == -1 && errno == EFAULT);
    errno = 0;
    CHECK(ace_temperature(NULL) == -1 && errno == EFAULT);

    ace_cpu_times_t a, b;
    CHECK(ace_cpu_times(&a) == 0);
    clock_t start = clock();   // busy loop for ~100 ms of CPU time
    while (clock() - start < CLOCKS_PER_SEC / 10)
        ;
    CHECK(ace_cpu_times(&b) == 0);
    bool grew = false;
    for (int c = 0; c < ACE_CPU_CORES; c++) {
        CHECK(b.total_us[c] > a.total_us[c]);
        CHECK(a.busy_us[c] <= a.total_us[c] && b.busy_us[c] <= b.total_us[c]);
        CHECK(b.busy_us[c] >= a.busy_us[c]);
        grew = grew || b.busy_us[c] > a.busy_us[c];
    }
    CHECK(grew);

    int t1 = 0, t2 = 0;
    CHECK(ace_temperature(&t1) == 0);
    CHECK(t1 > 100 && t1 < 900);
    CHECK(ace_temperature(&t2) == 0);
    CHECK(t2 > 100 && t2 < 900);
}

static void test_mem(void)
{
    errno = 0;
    CHECK(ace_mem_info(NULL) == -1 && errno == EFAULT);
    ace_mem_info_t m;
    CHECK(ace_mem_info(&m) == 0);
    check_heap(&m.internal);
    check_heap(&m.psram);
    CHECK(m.psram.total > 4 * 1024 * 1024);
    CHECK(m.internal.total > 100 * 1024);
    check_moves("fast", ace_malloc_fast, 32 * 1024, false);
    check_moves("psram", malloc, 256 * 1024, true);
}

static size_t part_bytes(const ace_mem_part_t *p, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (strcmp(p[i].name, name) == 0)
            return p[i].bytes;
    printf("acetest: no part %s\n", name);
    CHECK(false);
    return 0;
}

static size_t parts_free(int memory)
{
    ace_mem_part_t p[ACE_MEM_PARTS_MAX];
    int n = ace_mem_parts(memory, p, ACE_MEM_PARTS_MAX);
    CHECK(n == 6);
    return part_bytes(p, n, "Fragmentation") + part_bytes(p, n, "Free");
}

static size_t near(size_t a, size_t b)
{
    return a > b ? a - b : b - a;
}

static void test_mem_parts(void)
{
    static const char *const names[3][6] = {
        { "System", "Kernel", "Programs", "Stacks", "Fragmentation", "Free" },
        { "Programs", "Stacks", "RAM drive", "Kernel", "Fragmentation", "Free" },
        { "Boot", "Settings", "Firmware", "Firmware room", "ROM disk", "ROM disk room" },
    };
    ace_mem_part_t p[ACE_MEM_PARTS_MAX];
    for (int m = ACE_MEM_SRAM; m <= ACE_MEM_FLASH; m++) {
        CHECK(ace_mem_parts(m, p, ACE_MEM_PARTS_MAX) == 6);
        for (int i = 0; i < 6; i++)
            CHECK(strcmp(p[i].name, names[m][i]) == 0);
    }
    errno = 0;
    CHECK(ace_mem_parts(99, p, ACE_MEM_PARTS_MAX) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_mem_parts(ACE_MEM_SRAM, NULL, 6) == -1 && errno == EFAULT);
    CHECK(ace_mem_parts(ACE_MEM_SRAM, NULL, 0) == 0);
    CHECK(ace_mem_parts(ACE_MEM_PSRAM, p, 2) == 2 && strcmp(p[1].name, "Stacks") == 0);

    // Fragmentation + Free is the heap's free memory (taken a moment apart).
    ace_mem_info_t info;
    CHECK(ace_mem_info(&info) == 0);
    CHECK(near(parts_free(ACE_MEM_SRAM), info.internal.free) < 64 * 1024);
    CHECK(ace_mem_info(&info) == 0);
    CHECK(near(parts_free(ACE_MEM_PSRAM), info.psram.free) < 64 * 1024);

    // A 1 MB malloc shows in PSRAM's Programs, and leaves it when freed.
    int n = ace_mem_parts(ACE_MEM_PSRAM, p, ACE_MEM_PARTS_MAX);
    size_t before = part_bytes(p, n, "Programs");
    char *volatile big = malloc(1024 * 1024);   // volatile: the compiler may not drop it
    if (big == NULL) {
        printf("acetest: 1 MB malloc refused, skipping the Programs check\n");
    } else {
        n = ace_mem_parts(ACE_MEM_PSRAM, p, ACE_MEM_PARTS_MAX);
        CHECK(part_bytes(p, n, "Programs") >= before + 1024 * 1024);
        free(big);
        n = ace_mem_parts(ACE_MEM_PSRAM, p, ACE_MEM_PARTS_MAX);
        CHECK(near(part_bytes(p, n, "Programs"), before) < 64 * 1024);   // others run meanwhile
    }

    // The RAM drive part is /tmp's size.
    ace_mount_t mounts[8];
    int count = ace_fs_mounts(mounts, 8);
    size_t tmp = 0;
    for (int i = 0; i < count; i++)
        if (strcmp(mounts[i].path, "/tmp") == 0)
            tmp = (size_t)mounts[i].size;
    n = ace_mem_parts(ACE_MEM_PSRAM, p, ACE_MEM_PARTS_MAX);
    CHECK(part_bytes(p, n, "RAM drive") == tmp);

    n = ace_mem_parts(ACE_MEM_FLASH, p, ACE_MEM_PARTS_MAX);
    size_t total = 0;
    for (int i = 0; i < n; i++)
        total += p[i].bytes;
    CHECK(total == 16 * 1024 * 1024);
    CHECK(part_bytes(p, n, "Firmware") > 0 && part_bytes(p, n, "ROM disk") > 0);
    CHECK(p[3].kind == ACE_MEM_FREE && p[5].kind == ACE_MEM_FREE && p[2].kind == ACE_MEM_USED);
}

int main(int argc, char **argv)
{
    test_kill();
    test_mem();
    test_mem_parts();
    test_sys();
    test_tty();
    test_entropy();
    test_card();
    test_utf8_path();
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "eject") == 0)
            test_eject();
        if (strcmp(argv[i], "gpu") == 0)
            CHECK(ace_gpu_terminal_mode() == 0);
    }
    printf("acetest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
