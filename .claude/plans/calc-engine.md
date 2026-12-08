# Plan: calculator engines (task 9.4c-a)

First of two tasks. 9.4c-b (`calc-ui.md`) builds the window on these engines.
Decisions: DECISIONS "Calculator (9.4c)" (Andre, 2026-12-08). Read them first.

## Goal

Two pure C modules, no GUI and no syscalls beyond libc, in `programs/calc/`:
`calc_std` (pocket calculator over `double`) and `calc_prog` (programmer
calculator over a 64-bit integer, with width, sign, base and whole
expressions). Both are driven by key codes and read back as text. Host-tested
in `make test` (pattern: `programs/wificonf/wificonf_text.c` +
`test/test_wificonf.c`, rule in `kernel/Makefile`).

## Interface (Andre approves it before DEVELOP starts: module boundary)

`programs/calc/calc_keys.h`, shared by both:

```c
enum calc_key {
    CK_0 = '0', /* ... CK_9 = '9', */ CK_A = 'A', /* ... CK_F = 'F' */
    CK_DOT = '.', CK_ADD = '+', CK_SUB = '-', CK_MUL = '*', CK_DIV = '/',
    CK_EQ = '=', CK_PCT = '%',          // Standard: percent; Programmer: remainder
    CK_LPAREN = '(', CK_RPAREN = ')',
    CK_AND = '&', CK_OR = '|', CK_XOR = '^', CK_NOT = '~',
    CK_SHL = '<', CK_SHR = '>',
    CK_NEG = 'n',                       // +/-
    CK_SQRT = 'r', CK_RECIP = 'i',      // Standard only
    CK_CLEAR = 'C', CK_CLEAR_ENTRY = 'e', CK_BACK = 'b',
};
```
(Letters for the non-printing keys are internal: the UI maps keyboard and
buttons to these. Values only need to be distinct.)

`calc_std.h`:
```c
typedef struct calc_std calc_std;           // plain struct, caller allocates
void        calc_std_init(calc_std *c);
void        calc_std_key(calc_std *c, int key);   // unknown keys ignored
const char *calc_std_display(const calc_std *c);  // the main display text
```

`calc_prog.h`:
```c
typedef struct calc_prog calc_prog;
void        calc_prog_init(calc_prog *c);          // 64 bits, signed, DEC
void        calc_prog_key(calc_prog *c, int key);
void        calc_prog_set_bits(calc_prog *c, int bits);      // 8, 16, 32, 64
void        calc_prog_set_signed(calc_prog *c, bool is_signed);
void        calc_prog_set_base(calc_prog *c, int base);      // 2, 8, 10, 16
bool        calc_prog_key_enabled(const calc_prog *c, int key); // digit valid in the base
const char *calc_prog_display(const calc_prog *c);   // main display, current base
const char *calc_prog_expr(const calc_prog *c);      // the expression line
// The current value in any base (HEX, DEC, OCT, BIN labels). Writes a string
// ending in NUL, never more than n bytes; BIN grouped by 4 with spaces.
void        calc_prog_text(const calc_prog *c, int base, char *buf, size_t n);
```

## Standard (`calc_std.c`): behavior

A regular pocket calculator: **immediate evaluation, left to right, no
parentheses, no precedence** (`2 + 3 × 4 =` is 20).
- Entry: digits and one `.`; up to 16 digits; leading zeros collapse; `CK_BACK`
  removes the last typed char; `CK_CLEAR_ENTRY` clears the entry; `CK_CLEAR`
  everything. `CK_NEG` flips the sign of the entry (or of the result shown).
- An operator applies the pending operation, shows the result, and becomes
  pending; two operators in a row: the second replaces the first.
- `CK_EQ` applies the pending operation. Pressing `=` again repeats the last
  operation with the last operand (`2 + 3 = = ` gives 8): provisional.
- After `=`, a digit starts a new calculation; an operator continues from the
  result.
- `%` (pocket rule): with a pending `+`/`-`, the entry becomes `first × entry / 100`
  (`200 + 10 %` shows 20, `=` gives 220); with `×`/`÷`, `entry / 100`
  (`50 × 10 %` is 5); with none, `entry / 100`.
- `CK_SQRT`, `CK_RECIP` apply to the entry (or to the result shown).
- Errors: `/ 0`, `1/x` of 0, `√` of a negative: display `Error`; every key but
  `C`/`CE` is ignored until cleared (provisional).
- Format: `%.15g`, then trailing zeros dropped (done by `%g`); an exponent form
  is fine when long. `-0` shows `0`. The display text is at most 24 bytes.

## Programmer (`calc_prog.c`): behavior

- Values are 64-bit patterns masked to the chosen width; signed means
  sign-extended from the width when read (arithmetic, `>>`, DEC display,
  comparisons are not needed). Every operation's result is masked to the width
  (wraps like C; `INT_MIN / -1` wraps to `INT_MIN`, no error).
- Entry in the current base; digits not valid in the base are refused
  (`calc_prog_key_enabled` says which). A digit that would make the number
  exceed the width (unsigned maximum; signed: the magnitude limit, DEC only)
  is refused, as Windows does (provisional).
- **Whole expression with C's precedence**, highest first: unary `NOT`, unary
  minus (`CK_NEG` on the entry) → `× ÷ %` → `+ −` → `<< >>` → `AND` → `XOR` →
  `OR`. Left to right inside a level. Parentheses nest (depth up to 16).
  Evaluate with a small shunting-yard (or recursive descent) over a token
  array (at most 64 tokens; a full array refuses the key, shown as a beep-less
  no-op, provisional).
- `CK_EQ` closes open parentheses implicitly, evaluates, shows the result and
  keeps it as the first operand: a following operator continues from it, a
  following digit starts afresh. `CK_RPAREN` only when depth > 0 and an operand
  or `)` came last; `CK_LPAREN` only where an operand is expected.
- Shifts: the count is the right operand as an unsigned number; a count ≥ width
  gives 0 (`>>` signed: 0 or all ones by the sign). `>>` is arithmetic when
  signed, logical when unsigned.
- `/` and `%` by zero: display `Error`; as in Standard, only `C`/`CE` leave it,
  other keys are ignored.
- `CK_CLEAR` clears everything; `CK_CLEAR_ENTRY` the entry; `CK_BACK` removes
  the last digit.
- Changing width, sign or base re-masks every stored operand and the entry to the
  new width and re-renders them in the new base (provisional: stored numbers
  keep their bit pattern; the expression line shows them in the current base).
- Display of a value: DEC signed negative → `-` and the magnitude;
  HEX/OCT/BIN → the masked bit pattern, no leading zeros (`0` for zero), HEX in
  upper case. `calc_prog_text(.., 2, ..)` groups nibbles with a space.
- Expression line: tokens joined by spaces, operators as `+ - × ÷ % AND OR XOR
  NOT << >> ( )` (UTF-8 `×`, `÷` are not in the built-in fonts: use `*` and `/`).

## Steps

1. `.claude/modules/apps/calc.md`: new module file with the Code map (below) and
   the behavior notes above; add to `design.md`'s module index.
2. `programs/calc/calc_keys.h`, `calc_std.[ch]`, `calc_prog.[ch]`.
3. `programs/calc/test/test_calc_std.c`, `test_calc_prog.c`; Makefile rules in
   `kernel/Makefile` (copy the wificonf pattern).
4. Update `.claude/COVERAGE.md` (host tests are listed there too: check how
   `wificonf` is entered) and `TASKS.md` (9.4c-a done; mention the plan).
5. Commit, with `Decisions:` and `Open questions:`; delete this plan file.

Code map for `modules/apps/calc.md`:
- `programs/calc/calc_keys.h`: key codes shared by both engines.
- `programs/calc/calc_std.[ch]`: pocket calculator over `double`.
- `programs/calc/calc_prog.[ch]`: programmer calculator (width, sign, base, expressions).
- `programs/calc/test/test_calc_*.c`: host tests.

## Tests (host)

Standard: `2+3×4=` → 20; `=` repeated; operator replaced (`2 + × 3 =` → 6);
`200 + 10 %` → 20 then `=` 220; `50 × 10 %` → 5; `5 ÷ 0` → Error, only `C`
recovers; `√` of 16 → 4, of -1 → Error; `1/x` of 4 → 0.25; `0.1 + 0.2 =` shows
0.3; `.5`, `5.`, `1..2` (second dot ignored); 17th digit refused; `±` on entry and
on result; Backspace to empty shows 0; CE vs C; digit after `=` starts anew,
operator continues; 1e20 style results don't overflow the 24-byte buffer.

Programmer: precedence (`2+3*4=` 14, `1<<2+1=` 8, `6&3|8=` 10, `1|2^3&4`),
parentheses (`(2+3)*4=` 20, nested, `)` with no `(` refused, `=` closes
`(2+3` → 5, `(` after an operand refused), 8-bit wrap (`255+1` unsigned → 0;
signed `127+1` → -128), signed vs unsigned `>>` (`-8 >> 1` → -4 vs 0x7C for
unsigned 8-bit of 0xF8), shift count ≥ width, `÷`/`%` by zero → Error,
`INT_MIN ÷ -1`, NOT per width (`~0` → FF at 8 bits, FFFF… at 64), `±` on
unsigned (two's complement), base switch re-renders, key_enabled per base
(`A` off in DEC, `2` off in BIN, `8` off in OCT), over-width digit refused
(`256` in unsigned 8-bit DEC), changing width truncates (`0x1FF` to 8 → FF) and
changes the signed DEC reading (FF signed 8 → -1), text in all four bases
including 64-bit BIN with the buffer exactly full, DEC of 64-bit unsigned
max (18446744073709551615) and signed min, token array full, paren depth 16.

## Open (record in OPEN_QUESTIONS when developed)

Repeat-`=`; `Error` recovery rule; `%` pocket rule in Standard; refusing
over-width digits; 64-token limit; stored operands keeping their bit pattern on
a width change.
