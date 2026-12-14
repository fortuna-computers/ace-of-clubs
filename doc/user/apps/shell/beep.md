# beep

Plays the system beep.

## Synopsis

```
beep
```

## Description

Plays a short tone (880 Hz, 100 ms) through the audio output and returns at
once. The master volume applies (see `volume`). It takes no arguments: any
argument prints `usage: beep` and exits with 2. Without audio it prints the
error and exits with 1.

The same beep sounds when a program writes the BEL character (`printf '\a'`)
in the [terminal](../gui/term.md) window, and when the graphics card's own
terminal shows a bell (if the card's Bell setting is audible).

See also: [ace/audio.h](../../../developer/ace/ace-audio.md).
