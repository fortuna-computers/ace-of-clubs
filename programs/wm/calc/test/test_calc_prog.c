// Host tests of the Programmer calculator engine (task 9.4c-a): calc_prog.c.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "calc_keys.h"
#include "calc_prog.h"

static calc_prog c;

// Press each character as a key code (lower-case letters are the non-printing
// keys: c clear, e CE, b back, n +/-).
static void press(const char *keys)
{
    for (; *keys != '\0'; keys++)
        calc_prog_key(&c, *keys);
}

static void fresh(int bits, bool is_signed, int base)
{
    calc_prog_init(&c);
    calc_prog_set_bits(&c, bits);
    calc_prog_set_signed(&c, is_signed);
    calc_prog_set_base(&c, base);
}

static void check(const char *what, const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "calc_prog: %s: got \"%s\", expected \"%s\"\n", what, got, want);
        assert(0);
    }
}

// Run keys on a 64-bit signed DEC calculator and check the main display.
static void dec(const char *keys, const char *shown)
{
    fresh(64, true, 10);
    press(keys);
    check(keys, calc_prog_display(&c), shown);
}

static void with(int bits, bool is_signed, int base, const char *keys, const char *shown)
{
    fresh(bits, is_signed, base);
    press(keys);
    check(keys, calc_prog_display(&c), shown);
}

static void test_precedence(void)
{
    dec("2+3*4=", "14");
    dec("1<2+1=", "8");                     // + binds tighter than <<
    dec("6&3|8=", "10");
    dec("1|2^3&4=", "3");                   // & over ^ over |: 1 | (2 ^ (3 & 4)) = 3
    dec("2*3+4*5=", "26");
    dec("8-3-2=", "3");                     // left to right
    dec("100/5/2=", "10");
    dec("7%4=", "3");
    dec("1<1<1=", "4");
    dec("2+3&1=", "1");                     // + before &
    dec("5-2*2=", "1");
}

static void test_parentheses(void)
{
    dec("(2+3)*4=", "20");
    dec("2*(3+(4-1))=", "12");
    dec("(2+3=", "5");                      // = closes them
    dec("((2+3", "3");                      // not yet evaluated
    dec(")", "0");                          // no "(" open: refused
    dec("2)", "2");
    dec("2(", "2");                         // "(" after an operand: refused
    dec("(2+3)(", "3");
    dec("(2+3)4", "3");                     // no number straight after ")"
    dec("(2+3)*(1+1)=", "10");
    dec("(7)=", "7");
    dec("()", "0");
    fresh(64, true, 10);
    press("((((((((((((((((");              // depth 16, the 17th is refused
    press("(1");
    check("depth", calc_prog_expr(&c), "( ( ( ( ( ( ( ( ( ( ( ( ( ( ( (");
    press("))))))))))))))))");
    press(")");                             // nothing left to close
    press("=");
    check("closed", calc_prog_display(&c), "1");
}

static void test_not_and_neg(void)
{
    with(8, false, 10, "0~", "255");
    with(64, false, 16, "0~", "FFFFFFFFFFFFFFFF");
    with(64, true, 10, "0~", "-1");
    with(8, true, 10, "5~", "-6");
    with(8, false, 10, "5n", "251");        // two's complement on unsigned
    with(8, true, 10, "5n", "-5");
    with(32, true, 10, "5n+7=", "2");
    with(8, true, 10, "~(5)=", "-6");
    with(8, true, 10, "~~5=", "5");
    with(8, false, 16, "~(F0)&FF=", "F");
}

static void test_wrap_and_width(void)
{
    with(8, false, 10, "255+1=", "0");
    with(8, true, 10, "127+1=", "-128");
    with(8, true, 10, "0-1=", "-1");
    with(8, false, 10, "0-1=", "255");
    with(8, true, 10, "100*3=", "44");      // 300 wraps to 44
    with(16, false, 10, "65535+1=", "0");
    with(32, true, 10, "2147483647+1=", "-2147483648");
    with(64, true, 10, "9223372036854775807+1=", "-9223372036854775808");
    with(64, false, 10, "0-1=", "18446744073709551615");
}

static void test_shifts(void)
{
    with(8, true, 10, "8n>1=", "-4");       // arithmetic
    with(8, false, 16, "F8>1=", "7C");      // logical
    with(8, false, 10, "1<8=", "0");        // count >= width
    with(8, false, 10, "255>8=", "0");
    with(8, true, 10, "8n>9=", "-1");       // signed, count >= width
    with(8, true, 10, "5>9=", "0");
    with(8, false, 10, "1<7=", "128");
    with(8, true, 10, "1<7=", "-128");
    with(64, false, 10, "1<63=", "9223372036854775808");
    with(64, false, 10, "1<64=", "0");
    with(8, true, 10, "1<1n=", "0");        // a negative count is huge
}

static void test_division(void)
{
    with(64, true, 10, "5/0=", "Error");
    with(64, true, 10, "5%0=", "Error");
    with(64, true, 10, "5/0=7", "Error");
    with(64, true, 10, "5/0=c7", "7");
    with(64, true, 10, "5/0=e7", "7");
    with(8, true, 10, "7n/2=", "-3");       // truncates toward zero
    with(8, true, 10, "7n%2=", "-1");
    with(8, false, 10, "9/2=", "4");
    with(8, true, 10, "127n-1=/1n=", "-128"); // INT_MIN / -1 wraps
    with(8, true, 10, "127n-1=%1n=", "0");
    with(64, true, 10, "9223372036854775807n-1=/1n=", "-9223372036854775808");
    with(8, false, 10, "200/10=", "20");
}

static void test_entry_and_keys(void)
{
    fresh(64, true, 10);
    assert(calc_prog_key_enabled(&c, '9'));
    assert(!calc_prog_key_enabled(&c, 'A'));
    assert(calc_prog_key_enabled(&c, '+'));
    calc_prog_set_base(&c, 16);
    assert(calc_prog_key_enabled(&c, 'A') && calc_prog_key_enabled(&c, 'F'));
    calc_prog_set_base(&c, 2);
    assert(calc_prog_key_enabled(&c, '1') && !calc_prog_key_enabled(&c, '2'));
    calc_prog_set_base(&c, 8);
    assert(calc_prog_key_enabled(&c, '7') && !calc_prog_key_enabled(&c, '8'));
    // Refused digits do nothing.
    fresh(64, true, 2);
    press("1239");
    check("bin", calc_prog_display(&c), "1");
    fresh(64, true, 8);
    press("789");
    check("oct", calc_prog_display(&c), "7");
    fresh(64, true, 10);
    press("AF");
    check("dec", calc_prog_display(&c), "0");
    // Over the width.
    with(8, false, 10, "256", "25");
    with(8, false, 10, "255", "255");
    with(8, true, 10, "128", "12");         // the signed positive limit is 127
    with(8, true, 10, "127", "127");
    with(8, true, 16, "FF", "FF");          // any pattern in HEX
    with(8, true, 16, "FFF", "FF");
    with(64, false, 10, "18446744073709551615", "18446744073709551615");
    with(64, false, 10, "18446744073709551616", "1844674407370955161");
    with(64, true, 10, "9223372036854775808", "922337203685477580");
    // Backspace, CE, C.
    with(64, true, 10, "123b", "12");
    with(64, true, 10, "1b", "0");
    with(64, true, 10, "12e", "0");
    with(64, true, 10, "12+34e", "0");
    with(64, true, 10, "12+34e5=", "17");
    with(64, true, 10, "12+34c", "0");
    with(64, true, 16, "FFb", "F");
    // After =, a digit starts afresh and an operator continues.
    with(64, true, 10, "2+3=4", "4");
    with(64, true, 10, "2+3=*4=", "20");
    with(64, true, 10, "2+3=n", "-5");
    // Two operators in a row, and an operator first.
    with(64, true, 10, "2+*3=", "6");
    with(64, true, 10, "+5=", "5");
    with(64, true, 10, "5+=", "10");        // the shown value as the second operand
    with(64, true, 10, "5+(", "5");         // an operator before "(" stays
    with(64, true, 10, "(+", "0");          // no operand: refused
}

static void test_expr_line(void)
{
    fresh(64, true, 10);
    check("empty", calc_prog_expr(&c), "");
    press("2+3*");
    check("expr", calc_prog_expr(&c), "2 + 3 *");
    press("(4");
    check("paren", calc_prog_expr(&c), "2 + 3 * (");
    press("&1<2|3^~(5)");
    press("");
    check("ops", calc_prog_expr(&c), "2 + 3 * ( 4 AND 1 << 2 OR 3 XOR NOT ( 5 )");
    fresh(64, true, 10);
    press("1&");
    press("2^");
    press("3<");
    press("4>");
    press("5%");
    press("6/");
    press("7-");
    check("names", calc_prog_expr(&c), "1 AND 2 XOR 3 << 4 >> 5 % 6 / 7 -");
    press("=");
    check("after =", calc_prog_expr(&c), "");
    fresh(8, false, 16);
    press("FF+A");
    press("*");
    check("hex", calc_prog_expr(&c), "FF + A *");
    calc_prog_set_base(&c, 10);
    check("re-rendered", calc_prog_expr(&c), "255 + 10 *");
}

static void test_settings_change(void)
{
    // Changing the width truncates the pattern; the signed reading follows.
    fresh(16, false, 16);
    press("1FF");
    check("0x1FF", calc_prog_display(&c), "1FF");
    calc_prog_set_bits(&c, 8);
    check("truncated", calc_prog_display(&c), "FF");
    calc_prog_set_base(&c, 10);
    calc_prog_set_signed(&c, true);
    check("FF signed 8", calc_prog_display(&c), "-1");
    calc_prog_set_signed(&c, false);
    check("FF unsigned 8", calc_prog_display(&c), "255");
    calc_prog_set_bits(&c, 16);
    check("widened keeps the pattern", calc_prog_display(&c), "255");
    // Stored operands are cut too.
    fresh(16, false, 10);
    press("300+1");
    calc_prog_set_bits(&c, 8);
    press("=");
    check("operand cut", calc_prog_display(&c), "45");    // (300 & FF = 44) + 1
    // Base switch re-renders the entry.
    fresh(64, true, 10);
    press("255");
    calc_prog_set_base(&c, 16);
    check("hex", calc_prog_display(&c), "FF");
    calc_prog_set_base(&c, 8);
    check("oct", calc_prog_display(&c), "377");
    calc_prog_set_base(&c, 2);
    check("bin", calc_prog_display(&c), "1111 1111");
    // Bad values are ignored.
    calc_prog_set_bits(&c, 12);
    calc_prog_set_base(&c, 3);
    assert(c.bits == 64 && c.base == 2);
    // C keeps the settings.
    calc_prog_set_bits(&c, 32);
    press("1c");
    assert(c.bits == 32 && c.base == 2 && c.is_signed);
}

static void test_text(void)
{
    char buf[96];
    fresh(64, false, 10);
    press("0~");
    calc_prog_text(&c, 16, buf, sizeof buf);
    check("hex", buf, "FFFFFFFFFFFFFFFF");
    calc_prog_text(&c, 10, buf, sizeof buf);
    check("dec", buf, "18446744073709551615");
    calc_prog_text(&c, 8, buf, sizeof buf);
    check("oct", buf, "1777777777777777777777");
    calc_prog_text(&c, 2, buf, 80);          // 64 digits + 15 spaces + NUL: exactly full
    assert(strlen(buf) == 79);
    assert(strncmp(buf, "1111 1111 1111 1111 ", 20) == 0 && buf[78] == '1');
    calc_prog_text(&c, 2, buf, 79);          // one byte short: cut, NUL-ended
    assert(strlen(buf) == 78);
    calc_prog_text(&c, 2, buf, 1);
    check("n=1", buf, "");
    memset(buf, 'x', sizeof buf);
    calc_prog_text(&c, 2, buf, 0);           // n = 0: untouched
    assert(buf[0] == 'x');
    // Signed: DEC with a sign, the others the pattern.
    fresh(64, true, 10);
    press("0~");
    calc_prog_text(&c, 10, buf, sizeof buf);
    check("-1", buf, "-1");
    calc_prog_text(&c, 16, buf, sizeof buf);
    check("-1 hex", buf, "FFFFFFFFFFFFFFFF");
    fresh(64, true, 10);
    press("9223372036854775807n-1=");
    calc_prog_text(&c, 10, buf, sizeof buf);
    check("min", buf, "-9223372036854775808");
    fresh(8, true, 10);
    press("127n-1=");
    calc_prog_text(&c, 10, buf, sizeof buf);
    check("min8", buf, "-128");
    calc_prog_text(&c, 16, buf, sizeof buf);
    check("min8 hex", buf, "80");
    calc_prog_text(&c, 2, buf, sizeof buf);
    check("min8 bin", buf, "1000 0000");
    fresh(64, true, 10);
    calc_prog_text(&c, 2, buf, sizeof buf);
    check("zero", buf, "0");
    fresh(16, false, 2);
    press("101");
    calc_prog_text(&c, 2, buf, sizeof buf);
    check("short bin", buf, "101");
    press("1111");
    calc_prog_text(&c, 2, buf, sizeof buf);
    check("grouped", buf, "101 1111");
}

static void test_limits(void)
{
    // The token array: 31 pairs fit and "=" still works; the 32nd is refused.
    fresh(64, true, 10);
    for (int i = 0; i < 31; i++)
        press("1+");
    assert(c.ntoks == 62);
    press("1+");
    assert(c.ntoks == 62);
    press("=");
    check("sum", calc_prog_display(&c), "32");
    fresh(64, true, 10);
    for (int i = 0; i < 40; i++)
        press("(");
    assert(c.depth == CALC_PROG_DEPTH);
    // Long expression line keeps its tail and stays NUL-ended.
    fresh(64, false, 2);
    for (int i = 0; i < 20; i++)
        press("1111111111111111111111111111111111111111111111111111111111111111+");
    const char *e = calc_prog_expr(&c);
    assert(strlen(e) < sizeof c.expr);
    assert(e[strlen(e) - 1] == '+');
    // Unknown keys.
    fresh(64, true, 10);
    press("5#?zri.");
    check("unknown", calc_prog_display(&c), "5");
}

static void test_error_recovery(void)
{
    // An error drops the expression; CE and "=" repeated never overrun the tokens.
    fresh(64, true, 10);
    press("1/0=");
    assert(c.error && c.ntoks == 0);
    press("e");
    assert(!c.error);
    for (int i = 0; i < 200; i++)
        press("=");
    assert(c.ntoks <= CALC_PROG_TOKENS);
    press("2+3=");
    check("after error", calc_prog_display(&c), "5");
}

int main(void)
{
    test_precedence();
    test_parentheses();
    test_not_and_neg();
    test_wrap_and_width();
    test_shifts();
    test_division();
    test_entry_and_keys();
    test_expr_line();
    test_settings_change();
    test_text();
    test_limits();
    test_error_recovery();
    puts("test_calc_prog: ok");
    return 0;
}
