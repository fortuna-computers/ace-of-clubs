# Ace of Clubs headers

The system's own calls, beyond standard C and POSIX. Every name starts with
`ace_`, and each area has its own header, `<ace/AREA.h>`, which a program
includes when it uses it. The core is `<ace.h>`. Each page has one section per
function, with its C prototype and, where a Lua binding exists, its Lua
prototype ([Lua modules](../lua/README.md)).

- [ace.h](ace.md): fast memory, kshell, the API version
- [ace/audio.h](ace-audio.md): sound (the beep)
- [ace/config.h](ace-config.md): the settings
- [ace/fs.h](ace-fs.md): volumes, mounting, the SD card's partitions
- [ace/gpu.h](ace-gpu.md): the graphics card
- [ace/i2c.h](ace-i2c.md): the I2C bus
- [ace/mem.h](ace-mem.md): the system memory
- [ace/ntp.h](ace-ntp.md): the network clock
- [ace/path.h](ace-path.md): path resolution
- [ace/proc.h](ace-proc.md): the process list, reboot and halt
- [ace/sd.h](ace-sd.md): raw SD card sectors
- [ace/sys.h](ace-sys.md): CPU load and temperature
- [ace/tls.h](ace-tls.md): TLS on a socket
- [ace/tty.h](ace-tty.md): terminals
- [ace/utf8.h](ace-utf8.md): UTF-8 decoding
- [ace/wifi.h](ace-wifi.md): Wi-Fi
