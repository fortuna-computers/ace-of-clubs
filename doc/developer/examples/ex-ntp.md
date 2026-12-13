# Example: network time

Ask for an NTP sync and wait for the answer. The clock holds local time, so
`clock.utc_offset` must be set first (`config set clock.utc_offset -03:00`);
without it NTP does nothing and the state says so. See
[ace/ntp.h](../ace/ace-ntp.md).

## Example

C:

```c
#include <ace/ntp.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    if (ace_ntp_sync() < 0) {
        perror("ntp");
        return 1;
    }
    ace_ntp_status_t st;
    for (int i = 0; i < 10; i++) {
        ace_ntp_status(&st);
        if (st.state != ACE_NTP_WAITING)
            break;
        sleep(1);
    }
    switch (st.state) {
    case ACE_NTP_SYNCED:
        printf("synced with %s, last sync at %lld\n", st.server, st.last_sync);
        break;
    case ACE_NTP_OFF:
        printf("NTP is off\n");
        break;
    case ACE_NTP_NO_OFFSET:
        printf("set clock.utc_offset first (%s)\n", st.last_error);
        break;
    default:
        printf("no answer yet: %s\n", st.last_error);
    }
    return 0;
}
```

Lua:

```lua
local ace = require "ace"
local posix = require "posix"

assert(ace.ntp_sync())
local st
for _ = 1, 10 do
  st = ace.ntp_status()
  if st.state ~= "waiting" then break end
  posix.sleep(1)
end
print(st.state, st.server, st.last_error)
```
