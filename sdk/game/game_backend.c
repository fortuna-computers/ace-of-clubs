// The game library's backend switch (game_backend.h): the gb_* calls go to
// the backend game_open selected, and the clock is shared.
#include "game_backend.h"

static const gbackend *cur = &gb_window;

void gb_select(const gbackend *b) { cur = b; }
bool gb_paced(void) { return cur->paced; }

int gb_open(const char *title, int w, int h) { return cur->open(title, w, h); }
void gb_close(void) { cur->close(); }
int gb_draw(const uint8_t *bytes, size_t n) { return cur->draw(bytes, n); }
int gb_frame_end(void) { return cur->frame_end ? cur->frame_end() : 0; }
int gb_image_alloc(void) { return cur->image_alloc(); }
int gb_image_free(int slot) { return cur->image_free(slot); }
int gb_upload(int slot, const void *fvb, size_t n) { return cur->upload(slot, fvb, n); }
int gb_event_next(wm_event *ev, int timeout_ms) { return cur->event_next(ev, timeout_ms); }
