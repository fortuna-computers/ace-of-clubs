# Audio

Part of the kernel (roadmap section 11). Sound out of the I2S audio kit: the beep, a 16-channel synthesizer and PCM streams, mixed by the kernel. Not built yet: this file holds the design settled before the driver. The pins and the hardware decision are in [drivers.md](drivers.md) ("Audio hardware and pins", "BEEP pin").

## Hardware

| Part | Pins (module side) | Connection |
| --- | --- | --- |
| PCM5102 DAC (headphones, own 3.5 mm jack) | GND, 3V3, BCK, DIN, LRCK, XSMT | BCK GPIO 40, LRCK GPIO 41, DIN GPIO 42. No SCK pin: runs on its internal clock. XSMT tied to 3V3 (always unmuted). |
| NS4168 amplifier (small speaker), 3V3 only | GND, 3V3, LRCLK, BCLK, DIN, CTRL | Same I2S lines as the DAC. CTRL on GPIO 2: high = amp on, low = speaker muted. |
| BEEP line | ESP32 GPIO 38 <- Pico GPIO 11 | Active high, internal pull-down on the ESP32. |
| Volume knob (future) | rotary encoder on two GPIOs, click = mute | Not on this board; a later board version (14.22). |

Both modules are I2S receivers on one bus, so they play at the same time. No Bluetooth audio: the ESP32-S3 has only Bluetooth Low Energy, and ordinary headphones need classic Bluetooth (A2DP).

## Layers

1. **Driver**: I2S at a fixed rate, fed by DMA.
2. **Mixer**: a kernel task. For each buffer it adds the beep, the synthesizer channels and the PCM streams, applies the master volume, and keeps the sum from clipping (lower the gain or limit).
3. **API**: the calls programs use for the three kinds of sound.

## Decisions

- **2026-12-13, Mixer rate.** The mixer always runs at 44.1 kHz, 16-bit stereo. Why: one fixed output rate keeps the driver simple; other rates are converted on the way in.
- **2026-12-13, First hardware test.** A 440 Hz square wave over I2S at 44.1 kHz, 16-bit stereo, GPIO 2 high, low amplitude. Why: proves the wiring and both modules before the mixer exists.
- **2026-12-13, Output switching is manual.** Headphones and speaker play together; the speaker is muted by software (GPIO 2), not by plugging in headphones. Why: the DAC module has no headphone-detect pin.
- **2026-12-13, BEEP line timing.** The ESP32 plays the beep tone for as long as GPIO 38 is high, so the graphics card sets the duration (e.g. the terminal bell). Active high, compatible with the older board that drives a piezo. Internal pull-down so the line doesn't float while the Pico boots.
- **2026-12-13, Beep.** System-wide: any program and the BEEP line can use it. A sine tone around 880 Hz to 1 kHz for about 100 ms, with a short fade in and out. Why: pleasant, and the fades avoid clicks.
- **2026-12-13, Synthesizer.** 16 channels; each is square, sine, triangle or noise with its own ADSR envelope. Programs play and release notes.
- **2026-12-13, Channel allocation by priority.** Low priority gets only free channels, else an error. High priority takes a free channel, else steals from a low-priority channel, else from the oldest high-priority one. Why: background sound never pushes out foreground sound, and a busy program still gets a channel.
- **2026-12-13, Stolen channels.** A channel is a handle with a generation number. When it is stolen the old handle becomes invalid and the owner's next call on it returns an error; no event is sent. Why: no event plumbing; a stale handle can't touch the new owner's note.
- **2026-12-13, PCM streams.** Up to 2 at once (e.g. a music player in the background). Input rates 11, 22, 44.1 and 48 kHz, converted to 44.1 kHz by linear interpolation; mono or stereo, 8 or 16 bits.
- **2026-12-13, MP3 stays out of the kernel.** Decoding is a library the program links (e.g. minimp3, about 20-30 KB); the kernel only takes PCM. Why: only programs that play MP3 pay for it.
- **2026-12-13, Master volume only.** One software volume (a future encoder would only step it); no per-channel or per-stream volume. Why: the encoder sends only steps, so knob and software never disagree; the ADSR envelope already sets how loud each note is.

## Open questions

- [ ] Exact API names and calls (the 11.3 plan).
- [ ] Move XSMT to a free GPIO so the OS can mute the headphones and avoid pops?
- [ ] Add a headphone-detect switch later?
- [ ] Rotary encoder (future, 14.22): which two GPIOs plus the click (free today: 1, 39, 47, maybe 15/16).
