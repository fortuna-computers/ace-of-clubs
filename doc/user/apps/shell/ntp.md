# ntp

The network clock.

## Synopsis

```
ntp
ntp sync
```

## Description

`ntp` shows the state, the server, the offset and the last sync. `ntp sync`
rereads the settings, asks the server now and waits up to 10 seconds for the
answer.

NTP gives UTC; the computer's clock holds local time, so set `clock.utc_offset`
first (`config set clock.utc_offset -03:00`). With no offset set, NTP does
nothing. The clock chip is corrected too. Settings: `ntp.enabled`,
`ntp.server`, `ntp.interval` (see [Configuration](../../configuration.md)).

## Examples

```sh
config set clock.utc_offset +01:00
ntp sync
date
```

## Oddities

No daylight saving: change the offset yourself. A step backwards is not
checked.
