#include "gpu_flow.h"

int gpu_flow_transfer(const gpu_flow_t *flow, const uint8_t *tx, uint8_t *rx, size_t n,
                      size_t *done)
{
    size_t sent = 0;
    int err = 0;
    while (sent < n) {
        err = flow->wait_ready(flow->ctx);
        if (err != 0)
            break;
        size_t chunk = n - sent < GPU_CHUNK_BYTES ? n - sent : GPU_CHUNK_BYTES;
        err = flow->exchange(flow->ctx, tx ? tx + sent : NULL, rx ? rx + sent : NULL, chunk);
        if (err != 0)
            break;
        sent += chunk;
    }
    *done = sent;
    return err;
}
