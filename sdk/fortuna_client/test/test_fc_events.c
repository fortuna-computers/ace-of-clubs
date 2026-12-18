// Host test of the vendored card client's event parser: event 12 (aspect
// changed, protocol 7) between two other events must not put it out of step.
#include <stdio.h>

#include "fortuna_client.h"

static int checks, failures;
#define CHECK(cond) do {                                                      \
        checks++;                                                             \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                     \
    } while (0)

int main(void)
{
    // echo 0x55, aspect changed to 16:9, echo 0x66, aspect changed to 4:3
    const uint8_t in[] = { FC_EV_ECHO, 0, 0x55, FC_EV_ASPECT_CHANGED, 0, 1,
                           FC_EV_ECHO, 0, 0x66, FC_EV_ASPECT_CHANGED, 0, 0 };
    FcParser p;
    fc_parser_init(&p);
    FcEvent ev[8];
    int n = 0;
    for (size_t i = 0; i < sizeof in; i++)
        if (fc_parser_feed(&p, in[i], &ev[n]) && n < 7)
            n++;
    CHECK(FC_PROTOCOL_VERSION >= 7);
    CHECK(n == 4);
    CHECK(ev[0].type == FC_EV_ECHO && ev[0].echo == 0x55);
    CHECK(ev[1].type == FC_EV_ASPECT_CHANGED && ev[1].aspect == FC_ASPECT_16_9);
    CHECK(ev[2].type == FC_EV_ECHO && ev[2].echo == 0x66);
    CHECK(ev[3].type == FC_EV_ASPECT_CHANGED && ev[3].aspect == FC_ASPECT_4_3);
    printf("test_fc_events: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
