// libxm's play.c, unchanged, with our build options (xm_config.h). One wrapper per
// upstream file: xm_internal.h has no include guard, so they cannot share a file.
#include "xm_config.h"
#include "src/play.c"

// Ours (18.4.1), not upstream: steps the song one frame at a time like
// xm_generate_samples() but without mixing the channels, until it loops or `max`
// frames; returns the frames before the loop. The song's flow (rows, loops) depends
// only on the ticks, so this finds a length far faster than playing the song.
uint64_t xm_count_frames(xm_context_t* ctx, uint64_t max) {
	uint64_t n = 0;
	while(n < max) {
		if(ckd_sub(&ctx->remaining_samples_in_tick,
		           ctx->remaining_samples_in_tick, TICK_SUBSAMPLES)) {
			xm_tick(ctx);
		}
		if(LOOP_COUNT(ctx) > 0) break;   // that frame was the first of the repeat
		n++;
	}
	return n;
}
