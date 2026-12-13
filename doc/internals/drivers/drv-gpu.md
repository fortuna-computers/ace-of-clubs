# gpu.h (driver)

Graphics card link: the byte pipe to the Fortuna Graphics Card.

SPI2 in mode 3 (pins in .claude/modules/kernel/drivers.md) plus the card's
side pins: IRQ (low = events waiting), BUSY (high = the card's receive
queue is nearly full, or it is defragmenting) and RESYNC (a low pulse
makes the card drop every unrun byte). Mechanism only: what the bytes
mean (opcodes, events) is the card's protocol, documented in the
fortuna-graphics-card project, and belongs to the module above this one.

SPI is full duplex: for every byte sent, the card sends one back. Those
bytes are its event stream, 0xFF when it has nothing to say.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`gpu_init`](#gpu_init)
- [`gpu_transfer`](#gpu_transfer)
- [`gpu_wait_irq`](#gpu_wait_irq)
- [`gpu_resync`](#gpu_resync)
- [`gpu_set_clock`](#gpu_set_clock)
- [`gpu_clock`](#gpu_clock)

## Types and constants

SPI clock at boot: the Pico 2's advertised maximum (info query).

```c fragment
#define GPU_DEFAULT_CLOCK_KHZ 1200
```

Pin levels, read now. Both false before gpu_init().

```c fragment
bool gpu_irq(void);    // the card has events waiting (IRQ low)
bool gpu_busy(void);   // the card can't take more bytes yet (BUSY high)
```

## gpu_init

### Synopsis

```c fragment
esp_err_t gpu_init(void);
```

### Description

Set up SPI2 and the side pins. Call once at boot. Sends nothing, so the
board boots the same with or without a card.

## gpu_transfer

### Synopsis

```c fragment
esp_err_t gpu_transfer(const void *tx, void *rx, size_t n);
```

### Description

Exchange n bytes: send tx, receive into rx. tx NULL sends 0xFF (no-op)
bytes, for reading events; rx NULL drops what comes back. Honors BUSY
as flow control: before each chunk of up to 1 KB it waits while BUSY is
high, and gives ESP_ERR_TIMEOUT if it stays high for 2 s (with no card
BUSY reads high, so this is also the "no card" error). Bytes sent before
a failure are not taken back: resync before sending more. One transfer
at a time; other callers wait. ESP_ERR_INVALID_STATE before gpu_init().

## gpu_wait_irq

### Synopsis

```c fragment
esp_err_t gpu_wait_irq(uint32_t timeout_ms);
```

### Description

Sleep until the card has events waiting (returns at once if it already
has). ESP_ERR_TIMEOUT after timeout_ms; 0 only checks. One waiting task
at a time.

## gpu_resync

### Synopsis

```c fragment
esp_err_t gpu_resync(void);
```

### Description

Pulse RESYNC: the card drops all unrun bytes received so far, including
a half command, and waits for a new opcode. Waits for a transfer in
progress to end first.

## gpu_set_clock

### Synopsis

```c fragment
esp_err_t gpu_set_clock(uint32_t khz);
```

### Description

Change the SPI clock, e.g. to the card's maximum from the info query.
ESP_ERR_INVALID_ARG outside 100..80000 kHz.

## gpu_clock

### Synopsis

```c fragment
uint32_t gpu_clock(void);
```

### Description

The SPI clock in use, in kHz (the nearest the chip can make to the one
asked for). 0 before gpu_init().
