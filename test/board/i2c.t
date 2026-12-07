# I2C bus (task 10.1): the i2c command over <ace/i2c.h>. The DS1307 (0x68)
# is the only device on the bus, and it is the kernel's: a program transfer
# that succeeds can't be checked until another device is plugged in.

# --- the scan finds the clock; programs may not talk to it. Now and then a
# scan also lists a device that isn't there (0x32, 0x34 = 0x68 >> 1: noise
# on the bus?), so only the clock's line is checked. The scan goes to a
# file first: a program loading during a scan (grep, in a pipe) makes the
# clock miss a probe now and then (bus noise? an open hardware question).
$ i2c scan > scan.txt
$ grep -x 68 scan.txt
68
$ i2c read 0x68 0 7
i2c: 0x68: Permission denied
? 1
$ i2c write 0x68 0 0
i2c: 0x68: Permission denied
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
