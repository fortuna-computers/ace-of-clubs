# kshell

kshell is the computer's built-in monitor. It's what you get when the
computer starts:

    Welcome to kshell!
    >

Type a command and press Enter. `help` lists the commands.

All numbers are **hexadecimal**; the `0x` prefix is optional, so `42` and
`0x42` are the same.

## Looking at memory: `ram`

    ram ADDR          shows 640 bytes (40 lines) starting at ADDR
    ram START..END    shows memory from START to END, END included

Each line shows the address, 16 bytes in hex, and the same bytes as text
(`.` for bytes that aren't printable):

    > ram 3FC88000..3FC8801F
    3FC88000  04 06 03 00 0C 08 7C FB  00 08 40 B0 B0 91 46 00  |......|...@...F.|
    3FC88010  00 0C 0B 82 C8 E0 80 80  60 00 18 40 00 99 A1 B0  |........`..@....|

Addresses are the processor's real addresses. Internal RAM starts at
`3FC88000`. Addresses that aren't memory, such as `0`, are refused:

    > ram 0
    ram: 00000000 is not readable memory

A long range can't be stopped once started, so keep ranges short.

## Changing memory: `wram`

    wram ADDR BYTE...  writes the bytes to memory, starting at ADDR

    > wram 3FCF0000 48 69 21 00
    > ram 3FCF0000..3FCF0003
    3FCF0000  48 69 21 00                                       |Hi!.|

`wram` prints nothing when it works. If any byte is wrong (not hex, or more
than `FF`), nothing is written. Be careful: writing over memory the kernel
is using can crash the computer.
