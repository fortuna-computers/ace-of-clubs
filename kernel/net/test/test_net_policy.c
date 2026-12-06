// Host unit tests for the Wi-Fi module's rules. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "net_policy.h"

static void test_reasons(void)
{
    assert(strcmp(net_reason_text(202), "wrong password") == 0);
    assert(strcmp(net_reason_text(15), "wrong password") == 0);
    assert(strcmp(net_reason_text(201), "network not found") == 0);
    assert(strcmp(net_reason_text(9999), "disconnected") == 0);
    assert(strcmp(net_reason_text(0), "disconnected") == 0);

    assert(net_reason_action(202) == NET_REASON_GIVE_UP);
    assert(net_reason_action(204) == NET_REASON_GIVE_UP);
    assert(net_reason_action(15) == NET_REASON_GIVE_UP);
    assert(net_reason_action(8) == NET_REASON_OURS);
    assert(net_reason_action(200) == NET_REASON_RETRY);
    assert(net_reason_action(201) == NET_REASON_RETRY);
    assert(net_reason_action(9999) == NET_REASON_RETRY);   // unknown: keep trying
}

static void test_retry(void)
{
    int seen[10];
    int s = 0;
    for (int i = 0; i < 10; i++)
        seen[i] = s = net_retry_next(s);
    const int expected[10] = { 1, 2, 4, 8, 16, 32, 60, 60, 60, 60 };
    for (int i = 0; i < 10; i++)
        assert(seen[i] == expected[i]);
    assert(net_retry_next(-5) == NET_RETRY_FIRST_S);
    assert(net_retry_next(30) == 60);
    assert(net_retry_next(29) == 58);
    assert(net_retry_next(1000) == NET_RETRY_MAX_S);
}

int main(void)
{
    test_reasons();
    test_retry();
    printf("test_net_policy: ok\n");
    return 0;
}
