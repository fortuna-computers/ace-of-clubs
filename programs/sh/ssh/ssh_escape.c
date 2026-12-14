#include "ssh_escape.h"

void ssh_esc_init(ssh_esc_t *e)
{
    e->state = 0;
}

size_t ssh_esc_filter(ssh_esc_t *e, const uint8_t *in, size_t n, uint8_t *out, int *action)
{
    size_t w = 0;
    *action = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = in[i];
        int eol = c == '\r' || c == '\n';
        if (e->state == 1) {
            if (c == '.') {
                *action |= SSH_ESC_DISCONNECT;
                e->state = 0;
                return w;
            }
            if (c == '?') {
                *action |= SSH_ESC_HELP;
                e->state = 0;
                continue;
            }
            out[w++] = '~';
            if (c != '~')
                out[w++] = c;
            e->state = (c != '~' && eol) ? 0 : 2;
        } else if (e->state == 0 && c == '~') {
            e->state = 1;
        } else {
            out[w++] = c;
            e->state = eol ? 0 : 2;
        }
    }
    return w;
}
