// Graphics card link: the byte pipe to the Fortuna Graphics Card.
//
// SPI2 in mode 3 (pins in .claude/modules/kernel/drivers.md) plus the card's
// side pins: IRQ (low = events waiting), BUSY (high = the card's receive
// queue is nearly full, or it is defragmenting) and RESYNC (a low pulse
// makes the card drop every unrun byte). Mechanism only: what the bytes
// mean (opcodes, events) is the card's protocol, documented in the
// fortuna-graphics-card project, and belongs to the module above this one.
//
// SPI is full duplex: for every byte sent, the card sends one back. Those
// bytes are its event stream, 0xFF when it has nothing to say.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// SPI clock at boot: the Pico 2's advertised maximum (info query).
#define GPU_DEFAULT_CLOCK_KHZ 1200

// Set up SPI2 and the side pins. Call once at boot. Sends nothing, so the
// board boots the same with or without a card.
esp_err_t gpu_init(void);

// Exchange n bytes: send tx, receive into rx. tx NULL sends 0xFF (no-op)
// bytes, for reading events; rx NULL drops what comes back. Honors BUSY
// as flow control: before each chunk of up to 1 KB it waits while BUSY is
// high, and gives ESP_ERR_TIMEOUT if it stays high for 2 s (with no card
// BUSY reads high, so this is also the "no card" error). Bytes sent before
// a failure are not taken back: resync before sending more. One transfer
// at a time; other callers wait. ESP_ERR_INVALID_STATE before gpu_init().
esp_err_t gpu_transfer(const void *tx, void *rx, size_t n);

// Pin levels, read now. Both false before gpu_init().
bool gpu_irq(void);    // the card has events waiting (IRQ low)
bool gpu_busy(void);   // the card can't take more bytes yet (BUSY high)

// Sleep until the card has events waiting (returns at once if it already
// has). ESP_ERR_TIMEOUT after timeout_ms; 0 only checks. One waiting task
// at a time.
esp_err_t gpu_wait_irq(uint32_t timeout_ms);

// Pulse RESYNC: the card drops all unrun bytes received so far, including
// a half command, and waits for a new opcode. Waits for a transfer in
// progress to end first.
esp_err_t gpu_resync(void);

// Change the SPI clock, e.g. to the card's maximum from the info query.
// ESP_ERR_INVALID_ARG outside 100..80000 kHz.
esp_err_t gpu_set_clock(uint32_t khz);

// The SPI clock in use, in kHz (the nearest the chip can make to the one
// asked for). 0 before gpu_init().
uint32_t gpu_clock(void);

// Put the card in terminal mode, where it shows the UART terminal: resync
// (dropping any half command), send the mode switch, then give the card
// 100 ms to start its terminal (text sent before that is lost). Used at
// boot and when kshell takes the screen, whatever mode a program left.
// ESP_ERR_INVALID_STATE when BUSY stays high after the resync (no card, or
// a stuck one), or gpu_transfer's errors. These protocol bytes move to the
// gpu protocol module (task 9.0.1).
esp_err_t gpu_terminal_mode(void);
