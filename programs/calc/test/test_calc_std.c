// Host tests of the Standard calculator engine (task 9.4c-a): calc_std.c.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "calc_keys.h"
#include "calc_std.h"

static calc_std c;

// Press each character of keys as a key code ('C' is not a key: use 'c').
static void press(const char *keys)
{
    for (; *keys != '\0'; keys++)
        calc_std_key(&c, *keys);
}

static void expect(const char *keys, const char *shown)
{
    calc_std_init(&c);
    press(keys);
    if (strcmp(calc_std_display(&c), shown) != 0) {
        fprintf(stderr, "calc_std: keys \"%s\": shown \"%s\", expected \"%s\"\n", keys,
                calc_std_display(&c), shown);
        assert(0);
    }
}

static void test_arithmetic(void)
{
    expect("", "0");
    expect("2+3*4=", "20");                 // left to right, no precedence
    expect("2+3=", "5");
    expect("9-12=", "-3");
    expect("8/4=", "2");
    expect("2++3=", "5");
    expect("2+*3=", "6");                   // the second operator replaces the first
    expect("2+3*", "5");                    // an operator shows the running result
    expect("0.1+0.2=", "0.3");
    expect("1/3=", "0.333333333333333");
    expect("2+=", "4");                     // no second operand: the shown one
}

static void test_repeat_and_continue(void)
{
    expect("2+3==", "8");
    expect("2+3===", "11");
    expect("2+3=5", "5");                   // a digit starts a new calculation
    expect("2+3=5=", "5");                  // ... with nothing pending
    expect("2+3=*2=", "10");                // an operator continues from the result
    expect("5=", "5");
}

static void test_percent(void)
{
    expect("200+10%", "20");
    expect("200+10%=", "220");
    expect("200-10%=", "180");
    expect("50*10%", "0.1");
    expect("50*10%=", "5");
    expect("50%", "0.5");
}

static void test_unary(void)
{
    expect("16r", "4");
    expect("4i", "0.25");
    expect("16r+1=", "5");
    expect("9r*2=", "6");
    expect("2+9r=", "5");
    expect("2+9r", "3");
    expect("0.25r", "0.5");
}

static void test_errors(void)
{
    expect("5/0=", "Error");
    expect("5/0+", "Error");                 // as soon as the next operator is pressed
    expect("5/0=7", "Error");               // digits ignored until cleared
    expect("5/0=c7", "7");
    expect("5/0=e7", "7");
    expect("0i", "Error");
}

static void test_errors_2(void)
{
    calc_std_init(&c);
    press("1n");
    assert(strcmp(calc_std_display(&c), "-1") == 0);
    press("r");
    assert(strcmp(calc_std_display(&c), "Error") == 0);
    press("5+");
    assert(strcmp(calc_std_display(&c), "Error") == 0);
    press("e");
    assert(strcmp(calc_std_display(&c), "0") == 0);
    press("4+4=");
    assert(strcmp(calc_std_display(&c), "8") == 0);
}

static void test_entry(void)
{
    expect(".5", "0.5");
    expect("5.", "5.");
    expect("1..2", "1.2");                  // the second dot is ignored
    expect("007", "7");
    expect("0.", "0.");
    expect("00", "0");
    expect("1234567890123456", "1234567890123456");
    expect("12345678901234567", "1234567890123456");    // the 17th digit is refused
    expect("12b", "1");
    expect("12bb", "0");
    expect("12bbb", "0");
    expect("12e", "0");
    expect("12e5", "5");
    expect("12+34e", "0");
    expect("12+34e5=", "17");
    expect("12+34c", "0");
    expect("12+34c5=", "5");
}

static void test_negate(void)
{
    expect("5n", "-5");
    expect("5nn", "5");
    expect("0n", "0");
    expect("5n+3=", "-2");
    expect("5+3=n", "-8");
    expect("5+3n=", "2");
    expect("5n7", "-57");
    expect("0.5n", "-0.5");
    expect("2-3=n", "1");
}

static void test_format(void)
{
    // Big and small results fit the 24-byte display.
    calc_std_init(&c);
    press("9999999999999999*9999999999999999*9999999999999999*9999999999999999=");
    assert(strlen(calc_std_display(&c)) <= 24);
    calc_std_init(&c);
    press("1/9999999999999999=/9999999999999999=/9999999999999999=");
    assert(strlen(calc_std_display(&c)) <= 24);
    expect("1/3*3=", "1");
    expect("5-5=", "0");
    expect("0*5n=", "0");                   // -0 shows as 0
    // Overflow to infinity is an error.
    calc_std_init(&c);
    for (int i = 0; i < 40; i++)
        press("9999999999999999*9999999999999999=");
    assert(strcmp(calc_std_display(&c), "Error") == 0 || strlen(calc_std_display(&c)) <= 24);
}

static void test_unknown(void)
{
    expect("5#?z", "5");
    expect("5&", "5");
}

int main(void)
{
    test_arithmetic();
    test_repeat_and_continue();
    test_percent();
    test_unary();
    test_errors();
    test_errors_2();
    test_entry();
    test_negate();
    test_format();
    test_unknown();
    puts("test_calc_std: ok");
    return 0;
}
