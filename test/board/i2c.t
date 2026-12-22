# I2C bus (task 10.1): the i2c command over <ace/i2c.h>. The DS1307 (0x68)
# is the only device on the bus, and it is the kernel's: programs may read it
# and write its RAM (18.20.2), which is how a successful transfer is checked.

# --- the scan finds the clock and nothing else (by majority, 18.20.1); programs
# read all of it and write only its RAM, at 100 kHz at most.
$ i2c scan
68
$ i2c read 0x68 0 7
~ ([0-9a-f]{2} ){6}[0-9a-f]{2}
$ i2c write 0x68 0x08 0xa5
$ i2c read 0x68 0x08 1
a5
$ i2c write 0x68 0x08 0x5a
$ i2c read 0x68 0x08 1
5a
$ i2c write 0x68 0 0
i2c: 0x68: Permission denied
? 1
$ i2c write 0x68 0x3f 1 2
i2c: 0x68: Permission denied
? 1
$ i2c read -s 400000 0x68 0 1
i2c: 0x68: Invalid argument
? 1

# --- no device answers: reads, writes, any speed
$ i2c read 0x40 1
i2c: 0x40: No such device or address
? 1
$ i2c read -s 400000 0x40 0 4
i2c: 0x40: No such device or address
? 1
$ i2c write -s 10000 0x40 1 2 3
i2c: 0x40: No such device or address
? 1

# --- the standard's reserved addresses, bad speeds and counts
$ i2c read 0x00 1
i2c: 0x00: Invalid argument
? 1
$ i2c write 0x78 1
i2c: 0x78: Invalid argument
? 1
$ i2c read -s 500000 0x40 1
i2c: 500000: not a speed in 10000..400000 Hz
usage: i2c scan
       i2c read [-s HZ] ADDR [REG] COUNT
       i2c write [-s HZ] ADDR BYTE...
? 2
$ i2c read 0x40 1025
i2c: 1025: not a count in 1..1024
? 2
$ i2c write 0x40 256
i2c: 256: not a byte
? 2
$ i2c read 0x80 1
i2c: 0x80: not an address in 0x00..0x7f
usage: i2c scan
       i2c read [-s HZ] ADDR [REG] COUNT
       i2c write [-s HZ] ADDR BYTE...
? 2

# --- the clock still works through the shared bus: set to its own time
# (writes the DS1307), so the board keeps the right time
$ lua -e 'P = require("posix") print(P.clock_settime((P.clock_gettime())))'
true
$ date +%Y
~ 20\d\d
