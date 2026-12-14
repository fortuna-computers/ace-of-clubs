// Host unit tests for the window manager's clipboard store (wm_clip.c,
// task 9.2.13). Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wm.h"

static int set_text(const char *s)
{
    return clip_set(WM_CLIP_TEXT, (const uint8_t *)s, strlen(s));
}

static void test_set_replace_clear(void)
{
    assert(clip_take() == NULL);   // empty at start
    assert(set_text("héllo") == 0);
    clip_buf *b = clip_take();
    assert(b != NULL && b->type == WM_CLIP_TEXT && b->len == 6);
    assert(memcmp(b->bytes, "héllo", 6) == 0);
    clip_drop(b);

    assert(set_text("world") == 0);   // replaced
    b = clip_take();
    assert(b->len == 5 && memcmp(b->bytes, "world", 5) == 0);
    clip_drop(b);

    assert(clip_set(WM_CLIP_TEXT, NULL, 0) == 0);   // cleared
    assert(clip_take() == NULL);
}

static void test_refusals(void)
{
    assert(set_text("kept") == 0);
    static uint8_t big[WM_CLIP_MAX + 1];
    memset(big, 'a', sizeof big);
    assert(clip_set(WM_CLIP_TEXT, big, sizeof big) == EFBIG);
    assert(clip_set(1, (const uint8_t *)"x", 1) == EINVAL);
    assert(clip_set(256, (const uint8_t *)"x", 1) == EINVAL);
    static const char *bad[] = { "\xff", "a\xc3", "\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80",
                                 "\xe2\x82" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        assert(set_text(bad[i]) == EILSEQ);
    clip_buf *b = clip_take();   // unchanged by the refusals
    assert(b->len == 4 && memcmp(b->bytes, "kept", 4) == 0);
    clip_drop(b);

    assert(clip_set(WM_CLIP_TEXT, big, WM_CLIP_MAX) == 0);   // exactly the limit
    assert(set_text("€ 𝄞") == 0);
}

// A reference taken (a CLIP_GET streaming) keeps its bytes across a replace.
static void test_refs_across_replace(void)
{
    assert(set_text("first") == 0);
    clip_buf *stream = clip_take();
    assert(set_text("second") == 0);
    assert(stream->len == 5 && memcmp(stream->bytes, "first", 5) == 0);
    clip_buf *now = clip_take();
    assert(now != stream && now->len == 6);
    assert(clip_set(WM_CLIP_TEXT, NULL, 0) == 0);
    assert(memcmp(now->bytes, "second", 6) == 0);   // still held
    clip_drop(stream);
    clip_drop(now);
    clip_drop(NULL);   // harmless
}

int main(void)
{
    test_set_replace_clear();
    test_refusals();
    test_refs_across_replace();
    printf("test_wm_clip: all passed\n");
    return 0;
}
