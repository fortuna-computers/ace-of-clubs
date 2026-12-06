// Flow control for the graphics card link: split a transfer into chunks and
// wait for the card to be ready before each one. Plain C (no ESP-IDF), so
// it is tested on the host with fake pins and a fake bus.
//
// Why chunks: the card raises BUSY at about 75% of its 8 KB receive queue,
// leaving about 2 KB of margin. Checking BUSY only at the start would let a
// long upload overrun the queue; checking every chunk keeps each burst
// inside the margin.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define GPU_CHUNK_BYTES 1024

// What the flow logic drives. Both return 0 on success or an error code,
// which gpu_flow_transfer() passes back unchanged.
typedef struct {
    int (*wait_ready)(void *ctx);   // wait while the card is busy
    // Exchange n bytes (n <= GPU_CHUNK_BYTES); tx or rx may be NULL.
    int (*exchange)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n);
    void *ctx;
} gpu_flow_t;

// Exchange n bytes in chunks, waiting for the card before each. tx or rx
// may be NULL (passed on as NULL). Returns 0, or the first error; *done is
// set to the bytes exchanged either way.
int gpu_flow_transfer(const gpu_flow_t *flow, const uint8_t *tx, uint8_t *rx, size_t n,
                      size_t *done);
