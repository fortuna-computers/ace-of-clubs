// Host unit tests for the graphics card link's flow control (gpu_flow.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "gpu_flow.h"

#define ERR_TIMEOUT 0x107
#define ERR_BUS     0x105
#define CALLS_MAX   16

// A fake card: records every call in order, and can fail the Nth wait or
// exchange. Echoes each sent byte back plus one, so rx shows the pairing.
typedef struct {
    char calls[CALLS_MAX];        // 'w' = wait_ready, 'x' = exchange
    size_t sizes[CALLS_MAX];      // exchange sizes, by call index
    int ncalls;
    int fail_wait_at;             // call index to fail, or -1
    int fail_exchange_at;
    const uint8_t *last_tx;
    uint8_t *last_rx;
} fake_t;

static int fake_wait(void *ctx)
{
    fake_t *f = ctx;
    int i = f->ncalls++;
    assert(i < CALLS_MAX);
    f->calls[i] = 'w';
    return i == f->fail_wait_at ? ERR_TIMEOUT : 0;
}

static int fake_exchange(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n)
{
    fake_t *f = ctx;
    int i = f->ncalls++;
    assert(i < CALLS_MAX);
    assert(n > 0 && n <= GPU_CHUNK_BYTES);
    f->calls[i] = 'x';
    f->sizes[i] = n;
    f->last_tx = tx;
    f->last_rx = rx;
    if (i == f->fail_exchange_at)
        return ERR_BUS;
    for (size_t k = 0; rx && k < n; k++)
        rx[k] = (uint8_t)((tx ? tx[k] : 0xFF) + 1);
    return 0;
}

static fake_t fake(void)
{
    return (fake_t){ .fail_wait_at = -1, .fail_exchange_at = -1 };
}

static gpu_flow_t flow_for(fake_t *f)
{
    return (gpu_flow_t){ .wait_ready = fake_wait, .exchange = fake_exchange, .ctx = f };
}

static uint8_t tx[3 * GPU_CHUNK_BYTES], rx[3 * GPU_CHUNK_BYTES];

static void test_zero_bytes_does_nothing(void)
{
    fake_t f = fake();
    gpu_flow_t flow = flow_for(&f);
    size_t done = 99;
    assert(gpu_flow_transfer(&flow, tx, rx, 0, &done) == 0);
    assert(done == 0 && f.ncalls == 0);
}

static void test_short_transfer_waits_once(void)
{
    fake_t f = fake();
    gpu_flow_t flow = flow_for(&f);
    const uint8_t out[3] = { 0xF3, 0x2A, 0xFF };
    uint8_t in[3] = { 0 };
    size_t done;
    assert(gpu_flow_transfer(&flow, out, in, 3, &done) == 0);
    assert(done == 3);
    assert(f.ncalls == 2 && memcmp(f.calls, "wx", 2) == 0 && f.sizes[1] == 3);
    assert(in[0] == 0xF4 && in[1] == 0x2B && in[2] == 0x00);
}

static void test_exactly_one_chunk(void)
{
    fake_t f = fake();
    gpu_flow_t flow = flow_for(&f);
    size_t done;
    assert(gpu_flow_transfer(&flow, tx, rx, GPU_CHUNK_BYTES, &done) == 0);
    assert(done == GPU_CHUNK_BYTES && f.ncalls == 2);
}

// One byte past a chunk: a second wait, then a 1-byte chunk at the right offset.
static void test_chunk_plus_one(void)
{
    fake_t f = fake();
    gpu_flow_t flow = flow_for(&f);
    for (size_t i = 0; i < sizeof tx; i++)
        tx[i] = (uint8_t)i;
    size_t done;
    assert(gpu_flow_transfer(&flow, tx, rx, GPU_CHUNK_BYTES + 1, &done) == 0);
    assert(done == GPU_CHUNK_BYTES + 1);
    assert(f.ncalls == 4 && memcmp(f.calls, "wxwx", 4) == 0);
    assert(f.sizes[1] == GPU_CHUNK_BYTES && f.sizes[3] == 1);
    assert(f.last_tx == tx + GPU_CHUNK_BYTES && f.last_rx == rx + GPU_CHUNK_BYTES);
    assert(rx[GPU_CHUNK_BYTES] == (uint8_t)(GPU_CHUNK_BYTES + 1));
}

static void test_null_buffers_stay_null(void)
{
    fake_t f = fake();
    gpu_flow_t flow = flow_for(&f);
    size_t done;
    assert(gpu_flow_transfer(&flow, NULL, rx, GPU_CHUNK_BYTES + 5, &done) == 0);
    assert(f.last_tx == NULL && f.last_rx == rx + GPU_CHUNK_BYTES);
    assert(rx[0] == 0x00);   // 0xFF + 1: the fake saw "send idle bytes"

    f = fake();
    assert(gpu_flow_transfer(&flow, tx, NULL, GPU_CHUNK_BYTES + 5, &done) == 0);
    assert(f.last_tx == tx + GPU_CHUNK_BYTES && f.last_rx == NULL);
    assert(done == GPU_CHUNK_BYTES + 5);
}

// The card stays busy before the second chunk: stop there, report the
// first chunk as sent and pass the error back.
static void test_busy_timeout_midway(void)
{
    fake_t f = fake();
    f.fail_wait_at = 2;
    gpu_flow_t flow = flow_for(&f);
    size_t done;
    assert(gpu_flow_transfer(&flow, tx, rx, 3 * GPU_CHUNK_BYTES, &done) == ERR_TIMEOUT);
    assert(done == GPU_CHUNK_BYTES);
    assert(f.ncalls == 3 && memcmp(f.calls, "wxw", 3) == 0);
}

// No card: BUSY never drops, nothing is sent.
static void test_busy_from_the_start(void)
{
    fake_t f = fake();
    f.fail_wait_at = 0;
    gpu_flow_t flow = flow_for(&f);
    size_t done = 99;
    assert(gpu_flow_transfer(&flow, tx, rx, 10, &done) == ERR_TIMEOUT);
    assert(done == 0 && f.ncalls == 1);
}

// A bus error in a chunk doesn't count that chunk as sent.
static void test_exchange_error(void)
{
    fake_t f = fake();
    f.fail_exchange_at = 3;
    gpu_flow_t flow = flow_for(&f);
    size_t done;
    assert(gpu_flow_transfer(&flow, tx, rx, 3 * GPU_CHUNK_BYTES, &done) == ERR_BUS);
    assert(done == GPU_CHUNK_BYTES && f.ncalls == 4);
}

int main(void)
{
    test_zero_bytes_does_nothing();
    test_short_transfer_waits_once();
    test_exactly_one_chunk();
    test_chunk_plus_one();
    test_null_buffers_stay_null();
    test_busy_timeout_midway();
    test_busy_from_the_start();
    test_exchange_error();
    printf("gpu flow tests passed\n");
    return 0;
}
