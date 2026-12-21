# Calculator

## What it does

A pocket calculator and a programmer's calculator in one window. Open it from
the Start menu: **Accessories**, **Calculator**. The **View** menu switches
between the two.

`calc [-p]` starts the calculator; with `-p` in Programmer mode.

## How to use it

### Standard

Works like a pocket calculator: each operator is carried out as soon as the
next one is pressed, from left to right, with no precedence. `2 + 3 * 4 =` is
20, not 14.

- Digits and one decimal point, up to 16 digits.
- `+`, `-`, `*`, `/`, `=`. Pressing `=` again repeats the last operation:
  `2 + 3 = =` gives 8. After `=` a digit starts a new calculation and an
  operator continues from the result.
- `%`: after `+` or `-` it is a share of the first number (`200 + 10 %` shows
  20, then `=` gives 220); after `*` or `/` or alone it divides by 100.
- `sqrt`, `1/x` and `+/-` act on the number shown.
- `CE` clears the number being typed, `C` everything, `<-` the last digit.
- A division by zero, `1/x` of 0 or the square root of a negative number shows
  `Error`; press `C` or `CE` to go on.

### Programmer

Whole numbers of 8, 16, 32 or 64 bits, signed or unsigned. It takes complete
expressions with the precedence of C and parentheses (up to 16 deep, 64
numbers and operators in all):

```
highest   NOT   unary minus (+/-)
          *  /  MOD
          +  -
          <<  >>
          AND
          XOR
lowest    OR
```

- **Width**, **Sign** and **Base** (HEX, DEC, OCT, BIN) are chosen with the
  radio buttons at the left. Digits that are not valid in the base are greyed.
  A digit that would make the number too big for the width is ignored.
- The value is always shown in all four bases (a 64-bit binary number takes
  two lines). The line above the main display shows the expression so far.
- Results wrap like C: with 8 bits unsigned `255 + 1` is 0, signed `127 + 1`
  is -128. Changing the width cuts the numbers to it; changing the sign only
  changes how the same bits are read.
- `>>` keeps the sign when the number is signed and fills with zeros when it is
  unsigned. A shift by the width or more gives 0 (or -1 for a negative signed
  number).
- `=` closes open parentheses, shows the result, and a following operator
  continues from it. `MOD` is the remainder. A division or remainder by zero
  shows `Error`; press `CLR` or `CE`.
- `NOT` on a number inverts its bits; before a number or a parenthesis it
  applies to what follows.

## Keys

| Key | Does |
|---|---|
| `0`-`9`, `.` | digits (Standard also `,` for the point) |
| `+ - * /`, `%` | operators; `%` is percent in Standard, remainder in Programmer |
| Enter, `=` | equals |
| Backspace | remove the last digit |
| Delete | `CE` |
| Esc | `C` |
| `A`-`F`, `( )`, `&`, `\|`, `^`, `~`, `<`, `>` | Programmer only |
