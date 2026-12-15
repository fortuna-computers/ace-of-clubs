// Lending the graphics card: the rules (wm_lend.h, task 9.17d).
#include "wm_lend.h"

#include <errno.h>

int wm_lend_ask(wm_lend_state *s, uint32_t client, bool win_owned, bool win_focused,
                bool shot_running)
{
    if (s->kind != WM_LEND_NONE)
        return EBUSY;
    if (!win_owned || !win_focused)
        return EPERM;
    if (shot_running)
        return EBUSY;
    *s = (wm_lend_state){ .kind = WM_LEND_LENT, .client = client };
    return 0;
}

int wm_lend_give_back(wm_lend_state *s, uint32_t client, long now)
{
    if (s->kind != WM_LEND_LENT || s->client != client)
        return EINVAL;
    *s = (wm_lend_state){ .kind = WM_LEND_RETAKING, .since = now, .next = now };
    return 0;
}

bool wm_lend_retake_due(const wm_lend_state *s, long now)
{
    return s->kind == WM_LEND_RETAKING && now >= s->next;
}

int wm_lend_timeout(const wm_lend_state *s, long now)
{
    if (s->kind != WM_LEND_RETAKING)
        return -1;
    return s->next > now ? (int)(s->next - now) : 0;
}

bool wm_lend_retake_result(wm_lend_state *s, bool ok, long now)
{
    if (s->kind != WM_LEND_RETAKING)
        return false;
    if (ok) {
        *s = (wm_lend_state){ 0 };
        return false;
    }
    if (now - s->since < WM_LEND_SLOW_MS) {
        s->next = now + WM_LEND_RETRY_MS;
        return false;
    }
    s->next = now + WM_LEND_SLOW_MS;
    bool first = !s->slow;
    s->slow = true;
    return first;
}
