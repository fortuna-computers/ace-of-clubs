# config

Show and change the system's settings.

## Synopsis

```
config
config get SECTION.KEY
config set SECTION.KEY VALUE
config unset SECTION.KEY
```

## Description

- `config`: every setting and where it comes from (built in or your file).
- `config get`: one value; exit status 1 if it is not set.
- `config set`: set it in `/sd/etc/system.conf` (needs the SD card).
- `config unset`: remove it from that file; the built-in value counts again.

See [Configuration](../../configuration.md) for the settings.

## Examples

```sh
config set clock.utc_offset -03:00
config get wifi.hostname
```
