# math.h

Floating-point mathematics, in `double`. The CPU has no floating-point unit for `double`; the compiler's helper library does the arithmetic (it is linked into each program).

## Functions

**Supported:** `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sqrt`, `pow`, `exp`, `log`, `log10`, `floor`, `ceil`, `fabs`, `fmod`, `frexp`, `ldexp`

**Not supported:** `sinh`, `cosh`, `tanh`, `round`, `lround`, `trunc`, `fmin`, `fmax`, `cbrt`, `hypot`, `isnan`, `sinf`, `cosf`, `sqrtf`, `fabsf`, `expm1`, `log2`, `modf`
