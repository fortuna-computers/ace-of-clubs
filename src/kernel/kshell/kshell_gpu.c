#include "kshell_gpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drivers/gpu.h"
#include "kshell_files.h"
#include "kshell_parse.h"

#define BYTES_PER_LINE 16

static void show_state(tty_t *tty)
{
    kshell_print(tty, "Link:   SPI2, mode 3, %lu kHz\n", (unsigned long)gpu_clock());
    kshell_print(tty, "IRQ:    %s\n", gpu_irq() ? "low (events waiting)" : "high (no events)");
    kshell_print(tty, "BUSY:   %s\n", gpu_busy() ? "high (busy, or no card)" : "low (ready)");
}

// Print bytes in hex, BYTES_PER_LINE to a line.
static void print_bytes(tty_t *tty, const uint8_t *bytes, size_t n)
{
    for (size_t start = 0; start < n; start += BYTES_PER_LINE) {
        char line[BYTES_PER_LINE * 3 + 2];
        size_t len = 0;
        for (size_t i = start; i < n && i < start + BYTES_PER_LINE; i++)
            len += (size_t)snprintf(line + len, sizeof line - len, " %02X", bytes[i]);
        kshell_print(tty, "%s\n", line);
    }
}

static void send(tty_t *tty, int count, char **words)
{
    uint8_t out[64], in[64];
    if (count == 0 || count > (int)sizeof out) {
        kshell_print(tty, "usage: gpu send BYTE...  (1 to %u hex bytes)\n", (unsigned)sizeof out);
        return;
    }
    for (int i = 0; i < count; i++) {
        uint32_t value;
        if (!kshell_parse_hex(words[i], &value) || value > 0xFF) {
            kshell_print(tty, "gpu: %s: bad byte (expected hex 0..FF)\n", words[i]);
            return;
        }
        out[i] = (uint8_t)value;
    }
    esp_err_t err = gpu_transfer(out, in, (size_t)count);
    if (err == ESP_ERR_TIMEOUT) {
        kshell_print(tty, "gpu: card stayed busy (is it connected?)\n");
        return;
    }
    if (err != ESP_OK) {
        kshell_print(tty, "gpu: transfer failed: %s\n", esp_err_to_name(err));
        return;
    }
    kshell_print(tty, "Received:\n");
    print_bytes(tty, in, (size_t)count);
}

static void set_clock(tty_t *tty, const char *text)
{
    char *end;
    unsigned long khz = strtoul(text, &end, 10);
    if (*text == '\0' || *end != '\0') {
        kshell_print(tty, "gpu: %s: bad clock (expected kHz in decimal, e.g. 1200)\n", text);
        return;
    }
    esp_err_t err = gpu_set_clock((uint32_t)khz);
    if (err == ESP_ERR_INVALID_ARG) {
        kshell_print(tty, "gpu: %s kHz: out of range (100..80000)\n", text);
        return;
    }
    if (err != ESP_OK) {
        kshell_print(tty, "gpu: clock change failed: %s\n", esp_err_to_name(err));
        return;
    }
    kshell_print(tty, "Clock: %lu kHz\n", (unsigned long)gpu_clock());
}

void kshell_cmd_gpu(tty_t *tty, int argc, char **argv)
{
    if (gpu_clock() == 0) {
        kshell_print(tty, "gpu: link not set up (see the debug console)\n");
        return;
    }
    if (argc == 1) {
        show_state(tty);
    } else if (strcmp(argv[1], "send") == 0) {
        send(tty, argc - 2, argv + 2);
    } else if (strcmp(argv[1], "resync") == 0 && argc == 2) {
        gpu_resync();
        kshell_print(tty, "Resync pulse sent.\n");
    } else if (strcmp(argv[1], "clock") == 0 && argc == 3) {
        set_clock(tty, argv[2]);
    } else {
        kshell_print(tty, "usage: gpu [send BYTE... | resync | clock KHZ]\n");
    }
}
