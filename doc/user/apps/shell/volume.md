# volume

Shows or sets the master volume.

## Synopsis

```
volume [N|+N|-N]
```

## Description

- `volume`: prints the master volume, 0 to 100.
- `volume N`: sets it to N (0 is silent, 100 is full).
- `volume +N`, `volume -N`: raises or lowers it by N, stopping at 0 and 100.

The new volume applies at once to everything that plays (beep, synthesizer,
PCM streams). It is saved in `/sd/var/volume` about a second after the last
change, and read again at boot; a reboot within that second loses the change.

`volume 101` prints `volume: Invalid argument` and exits with 1; a malformed
argument, or more than one, prints `usage: volume [N|+N|-N]` and exits with 2.
Without audio the error is printed and the exit status is 1.

## Examples

```sh
volume 30
volume +10
volume
```

See also: [ace/audio.h](../../../developer/ace/ace-audio.md).
