#include "kshell_gpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drivers/gpu.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "kshell_files.h"
#include "kshell_parse.h"

#define BYTES_PER_LINE 16

// Card commands used by the demo (fortuna-graphics-card doc/protocol.md).
// A bench test only: the real protocol module will own these.
#define OP_MODE        0x01
#define OP_CLEAR       0x20
#define OP_LINE        0x24
#define OP_CIRCLE      0x26
#define OP_RECT        0x27
#define OP_TEXT        0x28
#define MODE_TERMINAL  0x00
#define MODE_320X240   0x12   // graphics, single buffer, 320x240
#define FONT_7X14      0
#define TRANSPARENT    255
// Colors are the card's resistor DAC pins: bit 3 red, bits 2..1 green, bit 0 blue.
#define BLUE           1
#define RED            8
#define YELLOW         14
#define WHITE          15
#define DEMO_SECONDS   5

// A command being built: bytes appended in the card's order, 16-bit
// values little endian.
typedef struct {
    uint8_t bytes[128];
    size_t len;
} cmd_buf_t;

static void put8(cmd_buf_t *b, uint8_t v)
{
    if (b->len < sizeof b->bytes)
        b->bytes[b->len++] = v;
}

static void put16(cmd_buf_t *b, int v)
{
    put8(b, (uint8_t)(v & 0xFF));
    put8(b, (uint8_t)((unsigned)v >> 8 & 0xFF));
}

static void put_text(cmd_buf_t *b, int x, int y, uint8_t color, const char *text)
{
    size_t len = strlen(text);
    put8(b, OP_TEXT);
    put16(b, x);
    put16(b, y);
    put16(b, FONT_7X14);   // slot numbers are 16 bits in every command
    put8(b, color);
    put8(b, TRANSPARENT);
    put16(b, (int)len);
    for (size_t i = 0; i < len; i++)
        put8(b, (uint8_t)text[i]);
}

static bool send_or_say(tty_t *tty, const cmd_buf_t *b, const char *what)
{
    esp_err_t err = gpu_transfer(b->bytes, NULL, b->len);
    if (err == ESP_OK)
        return true;
    kshell_print(tty, "gpu: %s failed: %s\n", what,
                 err == ESP_ERR_TIMEOUT ? "card stayed busy (is it connected?)"
                                        : esp_err_to_name(err));
    return false;
}

// Switch to graphics, draw a simple picture, hold it, switch back.
static void demo(tty_t *tty)
{
    cmd_buf_t b = { .len = 0 };
    put8(&b, OP_MODE);
    put8(&b, MODE_320X240);
    put8(&b, OP_CLEAR);
    put8(&b, BLUE);
    put8(&b, OP_RECT);                   // white frame
    put16(&b, 20); put16(&b, 20); put16(&b, 280); put16(&b, 200);
    put8(&b, WHITE); put8(&b, 0);
    put8(&b, OP_CIRCLE);                 // red ball
    put16(&b, 160); put16(&b, 105); put16(&b, 50);
    put8(&b, RED); put8(&b, 1);
    put8(&b, OP_LINE);                   // yellow underline
    put16(&b, 40); put16(&b, 205); put16(&b, 280); put16(&b, 205);
    put8(&b, YELLOW);
    put_text(&b, 118, 180, WHITE, "Ace of Clubs");   // 12 chars x 7 px, centered
    if (!send_or_say(tty, &b, "drawing"))
        return;

    kshell_print(tty, "Drawing shown; back to terminal mode in %d s.\n", DEMO_SECONDS);
    vTaskDelay(pdMS_TO_TICKS(DEMO_SECONDS * 1000));

    b.len = 0;
    put8(&b, OP_MODE);
    put8(&b, MODE_TERMINAL);
    if (send_or_say(tty, &b, "return to terminal mode"))
        kshell_print(tty, "Back in terminal mode.\n");
}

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
    } else if (strcmp(argv[1], "demo") == 0 && argc == 2) {
        demo(tty);
    } else if (strcmp(argv[1], "resync") == 0 && argc == 2) {
        gpu_resync();
        kshell_print(tty, "Resync pulse sent.\n");
    } else if (strcmp(argv[1], "clock") == 0 && argc == 3) {
        set_clock(tty, argv[2]);
    } else {
        kshell_print(tty, "usage: gpu [send BYTE... | demo | resync | clock KHZ]\n");
    }
}
