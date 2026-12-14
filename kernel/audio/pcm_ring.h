// A single-producer, single-consumer ring of stereo frames for one PCM stream.
// Pure C (the atomics are GCC builtins), tested on the host
// (audio/test/test_pcm.c). The producer is a writer holding the stream's mutex,
// the consumer is the mixer; neither takes a lock here. Head and tail count
// frames since the start and wrap at 2^32, so the size must be a power of two.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int16_t *buf;        // 2 * frames values, interleaved L,R
    uint32_t frames;     // a power of two
    uint32_t head;       // frames pushed (producer writes)
    uint32_t tail;       // frames popped (consumer writes)
} pcm_ring_t;

// false when frames is not a power of two or buf is NULL.
bool pcm_ring_init(pcm_ring_t *r, int16_t *buf, uint32_t frames);
// Empty it. Only while neither side is using it.
void pcm_ring_reset(pcm_ring_t *r);

size_t pcm_ring_queued(const pcm_ring_t *r);
size_t pcm_ring_space(const pcm_ring_t *r);

// Producer: copies up to n frames, returns how many fit.
size_t pcm_ring_push(pcm_ring_t *r, const int16_t *src, size_t n);
// Consumer: adds (does not overwrite) up to n frames into acc, returns how many
// were there.
size_t pcm_ring_pop_add(pcm_ring_t *r, int32_t *acc, size_t n);
