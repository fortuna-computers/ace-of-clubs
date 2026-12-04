#include "ds1307_regs.h"

#define CH_BIT      0x80   // seconds register: oscillator halted
#define MODE_12H    0x40   // hours register: 12-hour mode
#define PM_BIT      0x20   // hours register, 12-hour mode: PM

// BCD byte to a number; -1 if either digit is not 0..9.
static int from_bcd(uint8_t b)
{
    int high = b >> 4, low = b & 0x0F;
    if (high > 9 || low > 9)
        return -1;
    return high * 10 + low;
}

static uint8_t to_bcd(int n)
{
    return (uint8_t)((n / 10) << 4 | n % 10);
}

static bool leap_year(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

static int days_in_month(int year, int month)   // month 1..12
{
    static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return month == 2 && leap_year(year) ? 29 : days[month - 1];
}

static bool valid_date(int year, int month, int day)
{
    return year >= DS1307_YEAR_MIN && year <= DS1307_YEAR_MAX && month >= 1 && month <= 12
           && day >= 1 && day <= days_in_month(year, month);
}

// Day of the week, 0 = Sunday (Sakamoto's method).
static int weekday(int year, int month, int day)
{
    static const int offset[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (month < 3)
        year--;
    return (year + year / 4 - year / 100 + year / 400 + offset[month - 1] + day) % 7;
}

// The hours register in either mode, as 0..23; -1 if invalid.
static int decode_hours(uint8_t reg)
{
    if (!(reg & MODE_12H))
        return from_bcd(reg & 0x3F);
    int hour = from_bcd(reg & 0x1F);
    if (hour < 1 || hour > 12)
        return -1;
    return hour % 12 + (reg & PM_BIT ? 12 : 0);
}

bool ds1307_regs_decode(const uint8_t regs[DS1307_REG_COUNT], struct tm *t)
{
    if (regs[0] & CH_BIT)
        return false;
    int sec = from_bcd(regs[0]);
    int min = from_bcd(regs[1]);
    int hour = decode_hours(regs[2]);
    int wday = from_bcd(regs[3]);
    int day = from_bcd(regs[4]);
    int month = from_bcd(regs[5]);
    int year = from_bcd(regs[6]);
    if (sec < 0 || sec > 59 || min < 0 || min > 59 || hour < 0 || hour > 23
        || wday < 1 || wday > 7 || year < 0 || !valid_date(2000 + year, month, day))
        return false;

    *t = (struct tm){
        .tm_year = 2000 + year - 1900,
        .tm_mon = month - 1,
        .tm_mday = day,
        .tm_hour = hour,
        .tm_min = min,
        .tm_sec = sec,
        .tm_wday = wday - 1,
        .tm_isdst = 0,
    };
    return true;
}

bool ds1307_regs_encode(const struct tm *t, uint8_t regs[DS1307_REG_COUNT])
{
    int year = t->tm_year + 1900, month = t->tm_mon + 1, day = t->tm_mday;
    if (!valid_date(year, month, day) || t->tm_hour < 0 || t->tm_hour > 23
        || t->tm_min < 0 || t->tm_min > 59 || t->tm_sec < 0 || t->tm_sec > 59)
        return false;

    regs[0] = to_bcd(t->tm_sec);   // CH clear: the clock runs
    regs[1] = to_bcd(t->tm_min);
    regs[2] = to_bcd(t->tm_hour);  // 24-hour mode
    regs[3] = (uint8_t)(weekday(year, month, day) + 1);
    regs[4] = to_bcd(day);
    regs[5] = to_bcd(month);
    regs[6] = to_bcd(year - 2000);
    return true;
}
