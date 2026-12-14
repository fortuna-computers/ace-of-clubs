# ace/audio.h

Sound. The kernel mixes every source into one output (the headphone jack and the speaker), so programs never fight over it; the master volume applies to all of them. Only the system beep is available so far. Every call returns -1 and sets `errno` on failure.

See also the [`beep`](../../user/apps/shell/beep.md) command.

## Functions

- [`ace_beep`](#ace_beep)

## ace_beep

### Synopsis

```c fragment
int ace_beep(void);
```

### Description

Plays the system beep and returns at once: an 880 Hz tone of 100 ms with short fades, so it does not click. A beep requested while one plays starts it over; beeps do not queue. The master volume applies.

### Return value

0, or -1 with `ENODEV` (there is no audio: the mixer did not start at boot).

### Notes

Lua has no binding for this function yet.
