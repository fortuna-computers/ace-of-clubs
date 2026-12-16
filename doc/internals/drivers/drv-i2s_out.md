# i2s_out.h (driver)

I2S audio output: the PCM5102 DAC (headphones) and the NS4168 amplifier
(speaker), which share one I2S output.

Fixed 44.1 kHz, 16-bit Philips data. The slot width follows the speaker
setting (16.39b): speaker on = 16-bit slots (the NS4168 is clean there and
silent at 32), speaker off = 32-bit slots (the only width the PCM5102 plays
clean). So the headphones play only with the speaker off. The clocks run from i2s_out_init() on and the
DMA sends silence when nobody writes, so the DAC never sees the clocks stop
(that is what pops). Mechanism only: mixing and volume belong to the audio
module above this one.

The output is mono. The callers write stereo frames, and the driver sends
(L+R)/2 in both slots, because the left slot of the audio kit is dead on
the hardware. If it gets fixed, real stereo is a change inside the driver.
Pins: BCK GPIO 40, LRCK GPIO 41, DIN GPIO 42, speaker CTRL GPIO 2.

On the wire the data is Philips I2S in 16-bit slots (speaker on, BCK 32 times the rate) or 32-bit slots (speaker off, BCK 64 times the rate): no single width suits both outputs.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error), as each description says.

## Functions

- [`i2s_out_init`](#i2s_out_init)
- [`i2s_out_write`](#i2s_out_write)
- [`i2s_out_speaker`](#i2s_out_speaker)
- [`i2s_out_speaker_on`](#i2s_out_speaker_on)
- [`i2s_out_stats`](#i2s_out_stats)

## Types and constants

The output rate, in frames a second.

```c fragment
#define I2S_OUT_RATE 44100
```

Counters, as i2s_out_stats() reports them.

```c fragment
typedef struct {
    uint64_t frames;     // frames written since boot
    uint32_t timeouts;   // writes that gave up after 1 s
    uint32_t slot_bits;  // the I2S slot width on the wire
    uint32_t rate;       // frames a second
} i2s_out_stats_t;
```

## i2s_out_init

### Synopsis

```c fragment
esp_err_t i2s_out_init(void);
```

### Description

Start the I2S output and the clocks, and turn the speaker on. Call once
at boot. ESP_OK, or the failing ESP-IDF call's error (logged by name);
after a failure every other call gives ESP_ERR_INVALID_STATE.

## i2s_out_write

### Synopsis

```c fragment
esp_err_t i2s_out_write(const int16_t *frames, size_t nframes);
```

### Description

Queue nframes of interleaved 16-bit L,R samples. Blocks until the DMA ring
has room (about 35 ms are buffered), so a caller that writes in a loop is
paced at the output rate. nframes 0 is ESP_OK. ESP_ERR_INVALID_STATE before
i2s_out_init(); ESP_ERR_INVALID_ARG for frames NULL with nframes above 0;
ESP_ERR_TIMEOUT if the ring has not drained in 1 s (counted in the stats).
One writer is the design; two writers' blocks stay whole.

## i2s_out_speaker

### Synopsis

```c fragment
void i2s_out_speaker(bool on);
```

### Description

Switch between the speaker (on, the default) and the headphones (off): the
amplifier's CTRL pin and the slot width (see the top). Setting the state it
already has does nothing. The clocks restart for a few ms, so the headphones
click when this toggles. If the format change fails it is logged and the old
setting stays.

## i2s_out_speaker_on

### Synopsis

```c fragment
bool i2s_out_speaker_on(void);
```

### Description

Whether the speaker amplifier is on. False before i2s_out_init().

## i2s_out_stats

### Synopsis

```c fragment
void i2s_out_stats(i2s_out_stats_t *out);
```

### Description

Copy the counters out. All zero before i2s_out_init(). out NULL does nothing.
