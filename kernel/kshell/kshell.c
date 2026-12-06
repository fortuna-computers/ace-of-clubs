// kshell: command loop, command table and the commands themselves.
// Line editing lives in kshell_line.c; parsing and formatting in
// kshell_parse.c and kshell_format.c; the file commands in kshell_files.c.
#include "kshell.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "clock.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "fs.h"
#include "kshell_banner.h"
#include "kshell_build.h"
#include "kshell_files.h"
#include "kshell_format.h"
#include "kshell_gpu.h"
#include "kshell_line.h"
#include "kshell_mem.h"
#include "kshell_parse.h"
#include "kshell_proc.h"
#include "kshell_sys.h"
#include "drivers/sd.h"

static const char *TAG = "kshell";

#define ARGS_MAX 64

void kshell_print(tty_t *tty, const char *fmt, ...)
{
    char buf[160];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    if (n < 0)
        return;
    tty_write(tty, buf, (size_t)n < sizeof buf ? (size_t)n : sizeof buf - 1);
}

#define KEY_INTERRUPT 0x03   // Ctrl-C

bool kshell_interrupted(tty_t *tty)
{
    // The TTY is in raw mode with no foreground group while kshell runs a
    // command, so Ctrl-C reaches us as a plain byte.
    bool interrupted = false;
    char typed[32];
    ssize_t n;
    while ((n = tty_read(tty, typed, sizeof typed, 0)) > 0)
        if (memchr(typed, KEY_INTERRUPT, (size_t)n) != NULL)
            interrupted = true;
    if (interrupted)
        kshell_print(tty, "^C\n");
    return interrupted;
}

static void cmd_ram(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: ram ADDR  or  ram START..END\n");
        return;
    }
    uint32_t start, end, bad;
    const char *error = kshell_parse_range(argv[1], &start, &end);
    if (error != NULL) {
        kshell_print(tty, "ram: %s: %s\n", argv[1], error);
        return;
    }
    if (!kshell_mem_readable(start, end, &bad)) {
        kshell_print(tty, "ram: %08lX is not readable memory (see mmap)\n", (unsigned long)bad);
        return;
    }

    uint64_t remaining = (uint64_t)end - start + 1;
    uint32_t addr = start;
    while (remaining > 0 && !kshell_interrupted(tty)) {
        uint8_t bytes[KSHELL_HEXDUMP_BYTES];
        size_t count = remaining < KSHELL_HEXDUMP_BYTES ? (size_t)remaining : KSHELL_HEXDUMP_BYTES;
        for (size_t i = 0; i < count; i++)
            bytes[i] = kshell_mem_read(addr + (uint32_t)i);

        char line[KSHELL_HEXDUMP_LINE];
        size_t len = kshell_hexdump_line(line, addr, bytes, count);
        line[len++] = '\n';   // the buffer has room: lines are at most 78 chars
        tty_write(tty, line, len);

        remaining -= count;
        addr += (uint32_t)count;
    }
}

static void cmd_wram(tty_t *tty, int argc, char **argv)
{
    if (argc < 3) {
        kshell_print(tty, "usage: wram ADDR BYTE...\n");
        return;
    }
    uint32_t addr, bad;
    if (!kshell_parse_hex(argv[1], &addr)) {
        kshell_print(tty, "wram: %s: bad address (expected hex, e.g. 3FC88000)\n", argv[1]);
        return;
    }

    // Parse every byte before writing any, so a typo writes nothing.
    uint8_t bytes[ARGS_MAX];
    size_t count = (size_t)argc - 2;
    for (size_t i = 0; i < count; i++) {
        uint32_t value;
        if (!kshell_parse_hex(argv[i + 2], &value) || value > 0xFF) {
            kshell_print(tty, "wram: %s: bad byte (expected hex 0..FF)\n", argv[i + 2]);
            return;
        }
        bytes[i] = (uint8_t)value;
    }
    if (count - 1 > UINT32_MAX - addr) {
        kshell_print(tty, "wram: bytes run past the end of the address space\n");
        return;
    }
    if (!kshell_mem_writable(addr, addr + (uint32_t)(count - 1), &bad)) {
        kshell_print(tty, "wram: %08lX is not writable memory (see mmap)\n", (unsigned long)bad);
        return;
    }

    ESP_LOGI(TAG, "wram: %u bytes at %08lX", (unsigned)count, (unsigned long)addr);
    for (size_t i = 0; i < count; i++)
        kshell_mem_write(addr + (uint32_t)i, bytes[i]);
}

static const char *access_text(kshell_access_t access)
{
    switch (access) {
    case MEM_READ:       return "r";
    case MEM_READ_WRITE: return "rw";
    case MEM_MAPPED:     return "mapped (below)";
    default:             return "-";
    }
}

static void cmd_mmap(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: mmap\n");
        return;
    }
    char size[KSHELL_SIZE_TEXT];
    kshell_print(tty, "Region      Start     End       Size  Access\n");
    for (size_t i = 0; i < kshell_region_count; i++) {
        const kshell_region_t *r = &kshell_regions[i];
        kshell_format_size(size, (uint64_t)r->end - r->start + 1);
        kshell_print(tty, "%-10s  %08lX  %08lX  %-4s  %s\n", r->name, (unsigned long)r->start,
              (unsigned long)r->end, size, access_text(r->access));
    }

    kshell_mapping_t maps[32];
    size_t count = kshell_mem_mappings(maps, sizeof maps / sizeof maps[0]);
    kshell_print(tty, "Mapped now:\n");
    for (size_t i = 0; i < count; i++) {
        kshell_format_size(size, (uint64_t)maps[i].end - maps[i].start + 1);
        kshell_print(tty, "            %08lX  %08lX  %-4s  %s %s at %08lX\n",
              (unsigned long)maps[i].start, (unsigned long)maps[i].end, size,
              maps[i].psram ? "rw" : "r ", maps[i].psram ? "PSRAM" : "flash",
              (unsigned long)maps[i].phys);
    }
    if (count == sizeof maps / sizeof maps[0])
        kshell_print(tty, "            (list cut at %u blocks)\n", (unsigned)count);
    kshell_print(tty, "Both windows share one MMU table: the same offset in each shows the same memory.\n");
}

static void cmd_sd(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: sd\n");
        return;
    }
    // A mounted card is already started; restarting it under FatFs is not.
    esp_err_t err = fs_sd_mounted() ? ESP_OK : sd_start();
    if (err == ESP_ERR_NOT_FOUND) {
        kshell_print(tty, "sd: no card in the slot\n");
        return;
    }
    if (err != ESP_OK) {
        kshell_print(tty, "sd: card did not start: %s\n", esp_err_to_name(err));
        return;
    }
    sd_info_t info;
    if (sd_info(&info) != ESP_OK) {
        kshell_print(tty, "sd: no card info\n");
        return;
    }
    kshell_print(tty, "Type:          %s\n", info.type);
    kshell_print(tty, "Capacity:      %lu sectors (%lu MiB)\n", (unsigned long)info.sector_count,
          (unsigned long)(info.sector_count / (1024 * 1024 / SD_SECTOR_SIZE)));
    kshell_print(tty, "Name:          %s\n", info.name);
    kshell_print(tty, "Manufacturer:  %02X, OEM %s\n", info.manufacturer, info.oem);
    kshell_print(tty, "Revision:      %u.%u\n", info.revision >> 4, info.revision & 0xF);
    kshell_print(tty, "Serial:        %08lX\n", (unsigned long)info.serial);
    kshell_print(tty, "Made:          %04u-%02u\n", info.year, info.month);
    kshell_print(tty, "Bus clock:     %lu kHz\n", (unsigned long)info.freq_khz);
}

static void cmd_sdr(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: sdr SECTOR\n");
        return;
    }
    uint32_t sector;
    if (!kshell_parse_hex(argv[1], &sector)) {
        kshell_print(tty, "sdr: %s: bad sector (expected hex, e.g. 0)\n", argv[1]);
        return;
    }
    static uint8_t data[SD_SECTOR_SIZE];   // static: keeps the task stack small
    esp_err_t err = sd_read(sector, data, 1);
    if (err == ESP_ERR_INVALID_STATE) {
        kshell_print(tty, "sdr: no card started (run sd first)\n");
        return;
    }
    if (err == ESP_ERR_INVALID_SIZE) {
        kshell_print(tty, "sdr: sector %lX is past the end of the card\n", (unsigned long)sector);
        return;
    }
    if (err != ESP_OK) {
        kshell_print(tty, "sdr: reading sector %lX failed: %s\n", (unsigned long)sector,
              esp_err_to_name(err));
        return;
    }
    // The address column is the offset inside the sector.
    for (size_t offset = 0; offset < SD_SECTOR_SIZE; offset += KSHELL_HEXDUMP_BYTES) {
        char line[KSHELL_HEXDUMP_LINE];
        size_t len = kshell_hexdump_line(line, (uint32_t)offset, data + offset,
                                         KSHELL_HEXDUMP_BYTES);
        line[len++] = '\n';
        tty_write(tty, line, len);
    }
}

// Show the date and time, then ask for new ones (an empty line keeps them).
// clock_ask() prints the outcome itself.
static void cmd_date(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: date\n");
        return;
    }
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (tm.tm_year + 1900 < 2000) {   // still counting from 1970: never set
        kshell_print(tty, "The clock is not set.\n");
    } else {
        char text[32];
        strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S (%a)", &tm);
        kshell_print(tty, "Now: %s\n", text);
    }
    clock_ask(tty);
}

static bool exit_asked;   // set by exit; kshell_run returns

static void cmd_exit(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: exit\n");
        return;
    }
    exit_asked = true;
}

static void cmd_help(tty_t *tty, int argc, char **argv);

// The command table: help is generated from it.
typedef struct {
    const char *name;
    const char *section;   // a name in sections[]
    void (*run)(tty_t *tty, int argc, char **argv);
    const char *help;   // usage lines, each "  usage   what it does\n"
} command_t;

static const command_t commands[] = {
    { "ram", "memory", cmd_ram,
      "  ram ADDR           show 256 bytes of memory starting at ADDR\n"
      "  ram START..END     show memory from START to END, both included\n" },
    { "wram", "memory", cmd_wram,
      "  wram ADDR BYTE...  write the bytes to memory starting at ADDR\n" },
    { "mmap", "memory", cmd_mmap,
      "  mmap               show the memory map: what ram and wram can reach\n" },
    { "heap", "memory", kshell_cmd_heap,
      "  heap               show the heaps: total, free, largest block, lowest free\n" },
    { "sd", "disk", cmd_sd,
      "  sd                 start the SD card and show its info\n" },
    { "sdr", "disk", cmd_sdr,
      "  sdr SECTOR         show one 512-byte sector of the SD card\n" },
    { "ls", "files", kshell_cmd_ls,
      "  ls [PATH]          list a directory (/ lists the mounted volumes)\n" },
    { "cat", "files", kshell_cmd_cat,
      "  cat FILE           print a file\n" },
    { "catb", "files", kshell_cmd_catb,
      "  catb FILE          show a file as hex and text, like ram\n" },
    { "cd", "files", kshell_cmd_cd,
      "  cd [DIR]           change the current directory (no DIR: /)\n" },
    { "pwd", "files", kshell_cmd_pwd,
      "  pwd                show the current directory\n" },
    { "mkdir", "files", kshell_cmd_mkdir,
      "  mkdir DIR          make a directory\n" },
    { "rm", "files", kshell_cmd_rm,
      "  rm FILE            delete a file\n" },
    { "rmdir", "files", kshell_cmd_rmdir,
      "  rmdir DIR          delete an empty directory\n" },
    { "cp", "files", kshell_cmd_cp,
      "  cp FILE NEWFILE    copy a file (asks before replacing one)\n" },
    { "mv", "files", kshell_cmd_mv,
      "  mv PATH NEWPATH    rename or move a file or directory on one volume\n" },
    { "write", "files", kshell_cmd_write,
      "  write FILE         type lines into FILE (replaces it); an empty line ends\n" },
    { "mount", "disk", kshell_cmd_mount,
      "  mount              mount the SD card if needed, list what is mounted\n" },
    { "eject", "disk", kshell_cmd_eject,
      "  eject [-f]         unmount the SD card so it can be removed\n"
      "                     (-f: even with files open; closes them)\n" },
    { "part", "disk", kshell_cmd_part,
      "  part               show the SD card's partition table\n" },
    { "format", "disk", kshell_cmd_format,
      "  format             erase the SD card: one FAT32 partition (asks first)\n" },
    { "ps", "process", kshell_cmd_ps,
      "  ps                 list the processes\n" },
    { "kill", "process", kshell_cmd_kill,
      "  kill PID           stop a process (PID in decimal, as ps shows it)\n" },
    { "tasks", "process", kshell_cmd_tasks,
      "  tasks              list the FreeRTOS tasks: state, priority, core, stack, CPU\n" },
    { "gpu", "graphics", kshell_cmd_gpu,
      "  gpu                show the link: clock, IRQ and BUSY pins\n"
      "  gpu send BYTE...   send bytes, show the bytes the card sent back\n"
      "  gpu demo           draw a test picture for 5 s, then back to text\n"
      "  gpu resync         pulse RESYNC: the card drops unrun bytes\n"
      "  gpu clock KHZ      set the SPI clock (decimal kHz, e.g. 1200)\n" },
    { "date", "system", cmd_date,
      "  date               show the date and time, and set them\n" },
    { "exit", "system", cmd_exit,
      "  exit               leave kshell; the terminal goes back to the shell\n" },
    { "help", "system", cmd_help,
      "  help [NAME]        list the commands, or explain a section or command\n" },
};

#define COMMAND_COUNT (sizeof commands / sizeof commands[0])

// Help sections, in the order help lists them.
typedef struct {
    const char *name;
    const char *intro;   // printed before the section's commands
    const char *outro;   // printed after them (may be "")
} section_t;

static const section_t sections[] = {
    { "files", "File commands:\n", "Ctrl-C stops a long ls, cat or catb.\n" },
    { "disk", "SD card commands (numbers are hex; 0x is optional):\n", "" },
    { "memory", "Memory commands (numbers are hex; 0x is optional):\n",
      "Internal RAM starts at 3FC88000, e.g. ram 3FC88000. Ctrl-C stops a long ram.\n" },
    { "process", "Process commands:\n",
      "Run a program by its file name: cd /rom/tests, then hello (or /rom/tests/hello from\n"
      "anywhere). End the line with & to run it in the background.\n" },
    { "graphics", "Graphics card link (SPI2) commands (bytes are hex):\n",
      "With no card, BUSY reads high and gpu send fails after 2 s.\n" },
    { "system", "Other commands:\n", "" },
};

#define SECTION_COUNT (sizeof sections / sizeof sections[0])

// One line: the section name, then its command names.
static void help_list_section(tty_t *tty, const section_t *section)
{
    kshell_print(tty, "  %-10s", section->name);
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        if (strcmp(commands[i].section, section->name) == 0)
            kshell_print(tty, " %s", commands[i].name);
    kshell_print(tty, "\n");
}

static void help_explain_section(tty_t *tty, const section_t *section)
{
    kshell_print(tty, "%s", section->intro);
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        if (strcmp(commands[i].section, section->name) == 0)
            tty_write(tty, commands[i].help, strlen(commands[i].help));
    kshell_print(tty, "%s", section->outro);
}

static void cmd_help(tty_t *tty, int argc, char **argv)
{
    if (argc > 2) {
        kshell_print(tty, "usage: help [SECTION | COMMAND]\n");
        return;
    }
    if (argc == 1) {
        kshell_print(tty, "Commands by section (help NAME explains a section or command):\n");
        for (size_t i = 0; i < SECTION_COUNT; i++)
            help_list_section(tty, &sections[i]);
        return;
    }
    for (size_t i = 0; i < SECTION_COUNT; i++) {
        if (strcmp(argv[1], sections[i].name) == 0) {
            help_explain_section(tty, &sections[i]);
            return;
        }
    }
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(argv[1], commands[i].name) == 0) {
            tty_write(tty, commands[i].help, strlen(commands[i].help));
            return;
        }
    }
    kshell_print(tty, "help: no section or command %s (try help)\n", argv[1]);
}

static void execute(tty_t *tty, char *line)
{
    char *argv[ARGS_MAX];
    int argc = kshell_split(line, argv, ARGS_MAX);
    if (argc < 0) {
        kshell_print(tty, "too many words (at most %d)\n", ARGS_MAX);
        return;
    }
    if (argc == 0)
        return;
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(argv[0], commands[i].name) == 0) {
            commands[i].run(tty, argc, argv);
            return;
        }
    }
    kshell_run_program(tty, argc, argv);
}

static void echo_to_tty(void *ctx, const char *text, size_t len)
{
    tty_write(ctx, text, len);
}

// The prompt shows the current directory, like "/sd/docs> ".
static void print_prompt(tty_t *tty)
{
    kshell_print(tty, "%s> ", kshell_cwd());
}

// Memory line for the banner: "RAM     312K free of 410K".
static void memory_line(char *out, size_t size, const char *name, uint32_t caps)
{
    snprintf(out, size, "%-8s%uK free of %uK", name,
             (unsigned)(heap_caps_get_free_size(caps) / 1024),
             (unsigned)(heap_caps_get_total_size(caps) / 1024));
}

static void print_banner(tty_t *tty)
{
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash_bytes = 0;
    if (esp_flash_get_size(NULL, &flash_bytes) != ESP_OK)
        ESP_LOGE(TAG, "could not read the flash size");

    char title[48], chip_line[80], flash_line[48], ram_line[48], psram_line[48], built[80];
    snprintf(title, sizeof title, "Ace of Clubs %s", app->version);
    snprintf(chip_line, sizeof chip_line, "Chip    %s rev %u.%u, %u cores @ %u MHz",
             chip.model == CHIP_ESP32S3 ? "ESP32-S3" : CONFIG_IDF_TARGET,
             chip.revision / 100, chip.revision % 100, chip.cores,
             (unsigned)esp_rom_get_cpu_ticks_per_us());
    snprintf(flash_line, sizeof flash_line, "Flash   %uM", (unsigned)(flash_bytes / (1024 * 1024)));
    memory_line(ram_line, sizeof ram_line, "RAM", MALLOC_CAP_INTERNAL);
    memory_line(psram_line, sizeof psram_line, "PSRAM", MALLOC_CAP_SPIRAM);
    snprintf(built, sizeof built, "Built   %s, ESP-IDF %s", kshell_build_time, app->idf_ver);

    const char *info[] = {
        title, "----------------", chip_line, flash_line, ram_line, psram_line, built,
        "", "Type help for the commands.",
    };
    kshell_banner(info, sizeof info / sizeof info[0], echo_to_tty, tty);
    kshell_print(tty, "\n");
}

void kshell_run(tty_t *tty)
{
    // kshell edits lines itself (for the history), so the TTY passes every
    // byte through untouched.
    if (tty_set_mode(tty, 0) != ESP_OK)
        ESP_LOGE(TAG, "could not switch the TTY to raw mode");

    static kshell_line_t editor;   // static: the history is too big for the stack
    static bool editor_ready;      // the history stays from one run to the next
    if (!editor_ready) {
        kshell_line_init(&editor, echo_to_tty, tty);
        editor_ready = true;
    }

    exit_asked = false;
    print_banner(tty);
    print_prompt(tty);
    char line[KSHELL_LINE_MAX + 1];
    while (!exit_asked) {
        char typed[32];
        ssize_t n = tty_read(tty, typed, sizeof typed, portMAX_DELAY);
        for (ssize_t i = 0; i < n; i++) {
            if (kshell_line_input(&editor, typed[i], line)) {
                execute(tty, line);
                kshell_reap_jobs(tty);
                if (exit_asked)
                    break;
                print_prompt(tty);
            }
        }
    }
}
