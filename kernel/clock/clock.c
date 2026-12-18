// Clock: the system clock and the real-time clock chip. The parsing of
// typed dates, the zone string and the UTC conversion are in clock_parse.c.
#include "clock.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "clock_parse.h"
#include "config.h"
#include "drivers/ds1307.h"
#include "esp_log.h"

static const char *TAG = "clock";

#define ANSWER_MAX 40

static void print(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
}

// Zone: TZ is the fixed offset of clock.utc_offset as a POSIX string, set in
// the kernel's own environment. Programs' localtime_r/mktime are newlib's,
// which read it from there (they do not use the program's environment).
void clock_apply_zone(void)
{
    char value[CONFIG_VALUE_MAX + 1];
    int minutes = 0;
    if (config_get("clock", "utc_offset", "", value, sizeof value) == ESP_OK && value[0] != '\0') {
        const char *why = clock_parse_utc_offset(value, &minutes);
        if (why != NULL) {
            ESP_LOGW(TAG, "clock.utc_offset \"%.60s\": %s; using UTC", value, why);
            minutes = 0;
        }
    }
    char tz[CLOCK_TZ_MAX];
    clock_tz_string(minutes, tz);
    setenv("TZ", tz, 1);
    tzset();
    ESP_LOGI(TAG, "time zone %s", tz);
}

// seconds is UTC. The chip holds UTC fields too.
static esp_err_t set_system_clock(time_t seconds)
{
    struct timeval now = { .tv_sec = seconds, .tv_usec = 0 };
    if (settimeofday(&now, NULL) != 0) {
        ESP_LOGE(TAG, "settimeofday failed");
        return ESP_FAIL;
    }
    struct tm t;
    gmtime_r(&seconds, &t);
    ESP_LOGI(TAG, "system clock set to %04d-%02d-%02d %02d:%02d:%02d UTC", t.tm_year + 1900,
             t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    return ESP_OK;
}

esp_err_t clock_load(void)
{
    struct tm t;
    esp_err_t err = ds1307_get(&t);
    if (err != ESP_OK)
        return err;
    return set_system_clock(clock_timegm(&t));
}

// The chip first: it refuses a year it cannot store before anything has
// changed.
esp_err_t clock_set(time_t seconds)
{
    struct tm t;
    if (gmtime_r(&seconds, &t) == NULL)
        return ESP_ERR_INVALID_ARG;
    esp_err_t rtc_err = ds1307_set(&t);
    if (rtc_err == ESP_ERR_INVALID_ARG)
        return rtc_err;
    esp_err_t err = set_system_clock(seconds);
    if (err != ESP_OK)
        return err;
    if (rtc_err != ESP_OK)
        ESP_LOGW(TAG, "system clock set, but the real-time clock was not: %s",
                 esp_err_to_name(rtc_err));
    return rtc_err;
}

// Read one line (canonical mode) into buf, without the '\n'. A line that
// does not fit is read to its end and given back cut, which the parsers
// reject. Ctrl-D on an empty line is an empty answer; after text, the text.
static void read_answer(tty_t *tty, char *buf, size_t size)
{
    ssize_t len = tty_read(tty, buf, size - 1, portMAX_DELAY);
    if (len <= 0) {
        buf[0] = '\0';
        return;
    }
    bool cut = (size_t)len == size - 1 && buf[len - 1] != '\n';
    if (buf[len - 1] == '\n')
        len--;
    while (cut) {
        char rest[16];
        ssize_t n = tty_read(tty, rest, sizeof rest, portMAX_DELAY);
        cut = (size_t)n == sizeof rest && rest[n - 1] != '\n';
    }
    buf[len] = '\0';
}

// Ask until the answer parses or is empty. False on an empty answer.
static bool ask(tty_t *tty, const char *prompt,
                const char *(*parse)(const char *text, struct tm *t), struct tm *t)
{
    for (;;) {
        char answer[ANSWER_MAX];
        print(tty, prompt);
        read_answer(tty, answer, sizeof answer);
        if (answer[strspn(answer, " \t")] == '\0')
            return false;
        const char *error = parse(answer, t);
        if (error == NULL)
            return true;
        char message[ANSWER_MAX + 80];
        snprintf(message, sizeof message, "%s: %s\n", answer, error);
        print(tty, message);
    }
}

static esp_err_t ask_and_set(tty_t *tty)
{
    print(tty, "Type the date and time, or an empty line to leave the clock as it is.\n");
    struct tm t = { 0 };
    if (!ask(tty, "Date (YYYY-MM-DD): ", clock_parse_date, &t)
        || !ask(tty, "Time (HH:MM[:SS]): ", clock_parse_time, &t)) {
        print(tty, "Clock not changed.\n");
        return ESP_ERR_NOT_FINISHED;
    }

    // What was typed is local time (the zone applies once the SD card is
    // mounted; before that, at the first boot, it is taken as UTC).
    t.tm_isdst = 0;
    time_t seconds = mktime(&t);
    esp_err_t err = seconds == (time_t)-1 ? ESP_ERR_INVALID_ARG : clock_set(seconds);
    if (err == ESP_ERR_INVALID_ARG) {
        print(tty, "Clock not changed: the clock can't hold that date.\n");
        return err;
    }
    char message[120];
    if (err != ESP_OK) {
        snprintf(message, sizeof message,
                 "System clock set, but the real-time clock was not (%s): "
                 "the time is lost at power-off.\n", esp_err_to_name(err));
    } else {
        snprintf(message, sizeof message, "Clock set to %04d-%02d-%02d %02d:%02d:%02d.\n",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    }
    print(tty, message);
    return err;
}

esp_err_t clock_ask(tty_t *tty)
{
    // The TTY edits the answers (canonical mode, echo); kshell runs it raw.
    unsigned mode = tty_get_mode(tty);
    esp_err_t err = tty_set_mode(tty, TTY_DEFAULT_MODE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "could not switch the TTY to line mode: %s", esp_err_to_name(err));
        return err;
    }
    err = ask_and_set(tty);
    if (tty_set_mode(tty, mode) != ESP_OK)
        ESP_LOGE(TAG, "could not restore the TTY mode %X", mode);
    return err;
}
