# Kernel drivers

The drivers, one page per driver header. Each driver has a public header in
`kernel/drivers/` and its sources in `kernel/drivers/<driver>/`.

- [tty.h](drv-tty.md): the terminal on UART0 and the line discipline
- [pty.h](drv-pty.md): pseudo-terminals
- [sd.h](drv-sd.md): the SD card (SPI3)
- [gpu.h](drv-gpu.md): the link to the graphics card (SPI2)
- [ds1307.h](drv-ds1307.md): the real-time clock
- [i2c.h](drv-i2c.md): the I2C bus
- [temp.h](drv-temp.md): the die temperature sensor
- [i2s_out.h](drv-i2s_out.md): the I2S audio output (headphones and speaker)
