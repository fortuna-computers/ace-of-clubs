// Clock: the system clock and the real-time clock chip. The parsing of
// typed dates is in clock_parse.c.
#include "clock.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "clock_parse.h"
#include "drivers/ds1307.h"
#include "esp_log.h"

static const char *TAG = "clock";

#define ANSWER_MAX 40

static void print(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
}

// The chip has no time zone and neither do we (TZ unset), so mktime() reads
// t as UTC = local time.
static esp_err_t set_system_clock(struct tm *t)
{
    t->tm_isdst = 0;
    time_t seconds = mktime(t);
    if (seconds == (time_t)-1) {
        ESP_LOGE(TAG, "mktime rejected %04d-%02d-%02d", t->tm_year + 1900, t->tm_mon + 1,
                 t->tm_mday);
        return ESP_ERR_INVALID_ARG;
    }
    struct timeval now = { .tv_sec = seconds, .tv_usec = 0 };
    if (settimeofday(&now, NULL) != 0) {
        ESP_LOGE(TAG, "settimeofday failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "system clock set to %04d-%02d-%02d %02d:%02d:%02d", t->tm_year + 1900,
             t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    return ESP_OK;
}

esp_err_t clock_load(void)
{
    struct tm t;
    esp_err_t err = ds1307_get(&t);
    if (err != ESP_OK)
        return err;
    return set_system_clock(&t);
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
    esp_err_t err = set_system_clock(&t);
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

    esp_err_t err = set_system_clock(&t);
    if (err != ESP_OK) {
        print(tty, "Clock not changed: the system clock refused the date (see the debug console).\n");
        return err;
    }
    char message[120];
    err = ds1307_set(&t);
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
