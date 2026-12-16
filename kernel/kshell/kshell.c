// kshell: command loop, command table and the commands themselves.
// Line editing lives in kshell_line.c; parsing and formatting in
// kshell_parse.c and kshell_format.c; the file commands in kshell_files.c;
// the console in kshell_con.c; freezing the computer in kshell_freeze.c.
#include "kshell_session.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "clock.h"
#include "config.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "fs.h"
#include "kshell_banner.h"
#include "kshell_con.h"
#include "kshell_edit.h"
#include "kshell_build.h"
#include "kshell_files.h"
#include "kshell_format.h"
#include "kshell_audio.h"
#include "kshell_gpu.h"
#include "kshell_line.h"
#include "kshell_mem.h"
#include "kshell_parse.h"
#include "kshell_proc.h"
#include "kshell_sys.h"
#include "drivers/sd.h"

static const char *TAG = "kshell";

#define ARGS_MAX 64

static void cmd_ram(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: ram ADDR  or  ram START..END\n");
        return;
    }
    uint32_t start, end, bad;
    const char *error = kshell_parse_range(argv[1], &start, &end);
    if (error != NULL) {
        kshell_print("ram: %s: %s\n", argv[1], error);
        return;
    }
    if (!kshell_mem_readable(start, end, &bad)) {
        kshell_print("ram: %08lX is not readable memory (see mmap)\n", (unsigned long)bad);
        return;
    }

    uint64_t remaining = (uint64_t)end - start + 1;
    uint32_t addr = start;
    while (remaining > 0 && !kshell_interrupted()) {
        uint8_t bytes[KSHELL_HEXDUMP_BYTES];
        size_t count = remaining < KSHELL_HEXDUMP_BYTES ? (size_t)remaining : KSHELL_HEXDUMP_BYTES;
        for (size_t i = 0; i < count; i++)
            bytes[i] = kshell_mem_read(addr + (uint32_t)i);

        char line[KSHELL_HEXDUMP_LINE];
        size_t len = kshell_hexdump_line(line, addr, bytes, count);
        line[len++] = '\n';   // the buffer has room: lines are at most 78 chars
        kshell_write(line, len);

        remaining -= count;
        addr += (uint32_t)count;
    }
}

static void cmd_wram(int argc, char **argv)
{
    if (argc < 3) {
        kshell_print("usage: wram ADDR BYTE...\n");
        return;
    }
    uint32_t addr, bad;
    if (!kshell_parse_hex(argv[1], &addr)) {
        kshell_print("wram: %s: bad address (expected hex, e.g. 3FC88000)\n", argv[1]);
        return;
    }

    // Parse every byte before writing any, so a typo writes nothing.
    uint8_t bytes[ARGS_MAX];
    size_t count = (size_t)argc - 2;
    for (size_t i = 0; i < count; i++) {
        uint32_t value;
        if (!kshell_parse_hex(argv[i + 2], &value) || value > 0xFF) {
            kshell_print("wram: %s: bad byte (expected hex 0..FF)\n", argv[i + 2]);
            return;
        }
        bytes[i] = (uint8_t)value;
    }
    if (count - 1 > UINT32_MAX - addr) {
        kshell_print("wram: bytes run past the end of the address space\n");
        return;
    }
    if (!kshell_mem_writable(addr, addr + (uint32_t)(count - 1), &bad)) {
        kshell_print("wram: %08lX is not writable memory (see mmap)\n", (unsigned long)bad);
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

static void cmd_mmap(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: mmap\n");
        return;
    }
    char size[KSHELL_SIZE_TEXT];
    kshell_print("Region      Start     End       Size  Access\n");
    for (size_t i = 0; i < kshell_region_count; i++) {
        const kshell_region_t *r = &kshell_regions[i];
        kshell_format_size(size, (uint64_t)r->end - r->start + 1);
        kshell_print("%-10s  %08lX  %08lX  %-4s  %s\n", r->name, (unsigned long)r->start,
              (unsigned long)r->end, size, access_text(r->access));
    }

    kshell_mapping_t maps[32];
    size_t count = kshell_mem_mappings(maps, sizeof maps / sizeof maps[0]);
    kshell_print("Mapped now:\n");
    for (size_t i = 0; i < count; i++) {
        kshell_format_size(size, (uint64_t)maps[i].end - maps[i].start + 1);
        kshell_print("            %08lX  %08lX  %-4s  %s %s at %08lX\n",
              (unsigned long)maps[i].start, (unsigned long)maps[i].end, size,
              maps[i].psram ? "rw" : "r ", maps[i].psram ? "PSRAM" : "flash",
              (unsigned long)maps[i].phys);
    }
    if (count == sizeof maps / sizeof maps[0])
        kshell_print("            (list cut at %u blocks)\n", (unsigned)count);
    kshell_print("Both windows share one MMU table: the same offset in each shows the same memory.\n");
}

static void cmd_sd(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: sd\n");
        return;
    }
    // A mounted card is already started; restarting it under FatFs is not.
    esp_err_t err = fs_sd_mounted() ? ESP_OK : sd_start();
    if (err == ESP_ERR_NOT_FOUND) {
        kshell_print("sd: no card in the slot\n");
        return;
    }
    if (err != ESP_OK) {
        kshell_print("sd: card did not start: %s\n", esp_err_to_name(err));
        return;
    }
    sd_info_t info;
    if (sd_info(&info) != ESP_OK) {
        kshell_print("sd: no card info\n");
        return;
    }
    kshell_print("Type:          %s\n", info.type);
    kshell_print("Capacity:      %lu sectors (%lu MiB)\n", (unsigned long)info.sector_count,
          (unsigned long)(info.sector_count / (1024 * 1024 / SD_SECTOR_SIZE)));
    kshell_print("Name:          %s\n", info.name);
    kshell_print("Manufacturer:  %02X, OEM %s\n", info.manufacturer, info.oem);
    kshell_print("Revision:      %u.%u\n", info.revision >> 4, info.revision & 0xF);
    kshell_print("Serial:        %08lX\n", (unsigned long)info.serial);
    kshell_print("Made:          %04u-%02u\n", info.year, info.month);
    kshell_print("Bus clock:     %lu kHz\n", (unsigned long)info.freq_khz);
}

static void cmd_sdr(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: sdr SECTOR\n");
        return;
    }
    uint32_t sector;
    if (!kshell_parse_hex(argv[1], &sector)) {
        kshell_print("sdr: %s: bad sector (expected hex, e.g. 0)\n", argv[1]);
        return;
    }
    static uint8_t data[SD_SECTOR_SIZE];   // static: keeps the task stack small
    esp_err_t err = sd_read(sector, data, 1);
    if (err == ESP_ERR_INVALID_STATE) {
        kshell_print("sdr: no card started (run sd first)\n");
        return;
    }
    if (err == ESP_ERR_INVALID_SIZE) {
        kshell_print("sdr: sector %lX is past the end of the card\n", (unsigned long)sector);
        return;
    }
    if (err != ESP_OK) {
        kshell_print("sdr: reading sector %lX failed: %s\n", (unsigned long)sector,
              esp_err_to_name(err));
        return;
    }
    // The address column is the offset inside the sector.
    for (size_t offset = 0; offset < SD_SECTOR_SIZE; offset += KSHELL_HEXDUMP_BYTES) {
        char line[KSHELL_HEXDUMP_LINE];
        size_t len = kshell_hexdump_line(line, (uint32_t)offset, data + offset,
                                         KSHELL_HEXDUMP_BYTES);
        line[len++] = '\n';
        kshell_write(line, len);
    }
}

static void show_date(void)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (tm.tm_year + 1900 < 2000) {   // still counting from 1970: never set
        kshell_print("The clock is not set.\n");
        return;
    }
    char text[32];
    strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S (%a)", &tm);
    kshell_print("%s\n", text);
}

// testmode: show or set the board test battery's flag (config.h, task 16.43).
static void cmd_testmode(int argc, char **argv)
{
    bool on = argc == 2 && strcmp(argv[1], "on") == 0;
    if (argc > 2 || (argc == 2 && !on && strcmp(argv[1], "off") != 0)) {
        kshell_print("usage: testmode [on|off]\n");
        return;
    }
    if (argc == 2) {
        esp_err_t err = config_test_mode_set(on);
        if (err != ESP_OK) {
            kshell_print("testmode: %s\n", esp_err_to_name(err));
            return;
        }
        kshell_print("test mode will be %s after the next reset\n", on ? "on" : "off");
        return;
    }
    kshell_print("test mode is %s\n", config_test_mode() ? "on" : "off");
}

// date: show the date and time; date YYYY-MM-DD HH:MM[:SS]: set them.
static void cmd_date(int argc, char **argv)
{
    if (argc == 1) {
        show_date();
        return;
    }
    if (argc != 3) {
        kshell_print("usage: date [YYYY-MM-DD HH:MM[:SS]]\n");
        return;
    }
    struct tm tm;
    const char *error = kshell_parse_datetime(argv[1], argv[2], &tm);
    if (error != NULL) {
        kshell_print("date: %s\n", error);
        return;
    }
    // Local time everywhere, no time zone: mktime is the plain conversion.
    esp_err_t err = clock_set(mktime(&tm));
    if (err == ESP_ERR_INVALID_ARG) {
        kshell_print("date: the clock can't hold that time\n");
        return;
    }
    if (err != ESP_OK)
        kshell_print("date: the real-time clock was not set (%s); the system clock was\n",
                     esp_err_to_name(err));
    show_date();
}

static bool exit_asked;   // set by exit; kshell_session returns

static void cmd_exit(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: exit\n");
        return;
    }
    exit_asked = true;
}

static void cmd_help(int argc, char **argv);

// The command table: help is generated from it.
typedef struct {
    const char *name;
    const char *section;   // a name in sections[]
    void (*run)(int argc, char **argv);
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
      "  kill PID           stop a process when kshell exits (PID in decimal, see ps)\n" },
    { "tasks", "process", kshell_cmd_tasks,
      "  tasks              list the FreeRTOS tasks: state, priority, core, stack, CPU\n" },
    { "gpu", "graphics", kshell_cmd_gpu,
      "  gpu                show the link: clock, IRQ and BUSY pins\n"
      "  gpu send BYTE...   send bytes, show the bytes the card sent back\n"
      "  gpu demo           draw a test picture for 5 s, then back to text\n"
      "  gpu resync         pulse RESYNC: the card drops unrun bytes\n"
      "  gpu clock KHZ      set the SPI clock (decimal kHz, e.g. 1200)\n" },
    { "audio", "audio", kshell_cmd_audio,
      "  audio              show the I2S output: rate, frames written, timeouts, speaker\n"
      "  audio tone HZ MS   a square wave (HZ 20..20000, decimal) for MS ms (1..10000)\n"
      "  audio speaker on|off  switch the speaker amplifier (the headphones stay on)\n"
      "  audio mixtest      arm a 1 s tone in the mixer; it plays after kshell exits\n"
      "  audio synthtest    arm a synth note; it plays after kshell exits\n"
      "  audio pcmtest      queue 0.5 s of PCM on a stream; it plays after kshell exits\n"
      "  audio beep         arm the system beep; it plays after kshell exits\n"
      "  audio volume [N]   show or set the master volume (0..100, saved)\n" },
    { "edit", "files", kshell_cmd_edit,
      "  edit FILE          edit a text file on a full screen (Ctrl-S save, Ctrl-Q quit)\n" },
    { "date", "system", cmd_date,
      "  date               show the date and time\n"
      "  date YYYY-MM-DD HH:MM[:SS]  set them\n" },
    { "testmode", "system", cmd_testmode,
      "  testmode [on|off]  show or set test mode (settings in RAM, /sd/etc/system.conf\n"
      "                     ignored) for the board tests; applies after the next reset\n" },
    { "exit", "system", cmd_exit,
      "  exit               leave kshell; the computer goes on where it stopped\n" },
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
      "Nothing runs while kshell is up: processes stay where they were until exit.\n" },
    { "graphics", "Graphics card link (SPI2) commands (bytes are hex):\n",
      "With no card, BUSY reads high and gpu send fails after 2 s.\n" },
    { "audio", "Audio output (I2S) commands (numbers are decimal):\n",
      "The output is mono. Ctrl-C stops a long tone. The mixer is frozen while kshell runs.\n" },
    { "system", "Other commands:\n", "" },
};

#define SECTION_COUNT (sizeof sections / sizeof sections[0])

// One line: the section name, then its command names.
static void help_list_section(const section_t *section)
{
    kshell_print("  %-10s", section->name);
    bool any = false;
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(commands[i].section, section->name) == 0) {
            kshell_print(" %s", commands[i].name);
            any = true;
        }
    }
    kshell_print(any ? "\n" : " (none)\n");
}

static void help_explain_section(const section_t *section)
{
    kshell_print("%s", section->intro);
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        if (strcmp(commands[i].section, section->name) == 0)
            kshell_write(commands[i].help, strlen(commands[i].help));
    kshell_print("%s", section->outro);
}

static void cmd_help(int argc, char **argv)
{
    if (argc > 2) {
        kshell_print("usage: help [SECTION | COMMAND]\n");
        return;
    }
    if (argc == 1) {
        kshell_print("Commands by section (help NAME explains a section or command):\n");
        for (size_t i = 0; i < SECTION_COUNT; i++)
            help_list_section(&sections[i]);
        return;
    }
    for (size_t i = 0; i < SECTION_COUNT; i++) {
        if (strcmp(argv[1], sections[i].name) == 0) {
            help_explain_section(&sections[i]);
            return;
        }
    }
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(argv[1], commands[i].name) == 0) {
            kshell_write(commands[i].help, strlen(commands[i].help));
            return;
        }
    }
    kshell_print("help: no section or command %s (try help)\n", argv[1]);
}

static void execute(char *line)
{
    char *argv[ARGS_MAX];
    int argc = kshell_split(line, argv, ARGS_MAX);
    if (argc < 0) {
        kshell_print("too many words (at most %d)\n", ARGS_MAX);
        return;
    }
    if (argc == 0)
        return;
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(argv[0], commands[i].name) == 0) {
            commands[i].run(argc, argv);
            return;
        }
    }
    kshell_print("%s: no such command (try help)\n", argv[0]);
}

static void echo(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    kshell_write(text, len);
}

// The prompt shows the current directory, like "/sd/docs> ".
static void print_prompt(void)
{
    kshell_print("%s> ", kshell_cwd());
}

// Memory line for the banner: "RAM     312K free of 410K".
static void memory_line(char *out, size_t size, const char *name, uint32_t caps)
{
    snprintf(out, size, "%-8s%uK free of %uK", name,
             (unsigned)(heap_caps_get_free_size(caps) / 1024),
             (unsigned)(heap_caps_get_total_size(caps) / 1024));
}

static void print_banner(void)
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
    kshell_banner(info, sizeof info / sizeof info[0], echo, NULL);
    kshell_print("\n");
}

void kshell_session(void)
{
    static kshell_line_t editor;   // static: the history is too big for the stack
    static bool editor_ready;      // the history stays from one session to the next
    if (!editor_ready) {
        kshell_line_init(&editor, echo, NULL);
        editor_ready = true;
    }

    exit_asked = false;
    print_banner();
    print_prompt();
    char line[KSHELL_LINE_MAX + 1];
    while (!exit_asked) {
        if (!kshell_line_input(&editor, (char)kshell_getc(), line))
            continue;
        execute(line);
        if (!exit_asked)
            print_prompt();
    }
}
