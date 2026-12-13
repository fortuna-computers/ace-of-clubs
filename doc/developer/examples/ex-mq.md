# Example: a message queue

Send a message through a queue and receive it. Here one process does both; two
programs would open the same name. The queues that exist are listed in `/mq`. See
[mqueue.h](../posix/mqueue.md) and the [`mq`](../../user/apps/shell/mq.md) command.

## Example

C:

```c
#include <fcntl.h>
#include <mqueue.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    struct mq_attr attr = { .mq_maxmsg = 4, .mq_msgsize = 64 };
    mqd_t q = mq_open("/example", O_CREAT | O_RDWR, 0666, &attr);
    if (q == (mqd_t)-1) {
        perror("mq_open");
        return 1;
    }
    const char *text = "hello through a queue";
    mq_send(q, text, strlen(text) + 1, 0);

    char buf[64];
    ssize_t n = mq_receive(q, buf, sizeof buf, NULL);
    if (n >= 0)
        printf("received %zd bytes: %s\n", n, buf);
    mq_close(q);
    mq_unlink("/example");
    return 0;
}
```

Lua:

```lua
local posix = require "posix"

local q = assert(posix.mq_open("/example", "rwc"))
assert(posix.mq_send(q, "hello through a queue"))
print(posix.mq_receive(q))
q:close()
posix.mq_unlink("/example")
```
