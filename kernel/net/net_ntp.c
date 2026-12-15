// NTP (net.h): ESP-IDF's SNTP client sets the clock through our own
// sntp_sync_time(), which adds the configured UTC offset and goes through
// clock_set() (system clock, then the DS1307).
//
// state_lock guards `s`. api_lock serializes the control calls (start, sync,
// link up), so two callers never restart the lwIP client at once (lwIP
// asserts on setoperatingmode while it runs). sntp_sync_time runs in lwIP's tcpip task, where
// clock_set's one I2C write (~1 ms) is acceptable.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>

#include "clock.h"
#include "clock/clock_parse.h"
#include "config.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "net.h"
#include "net_ntp.h"

static const char *TAG = "net";

#define SERVER_DEFAULT   "pool.ntp.org"
#define INTERVAL_DEFAULT 3600
#define INTERVAL_MIN     15      // seconds; ESP-IDF's own minimum

static SemaphoreHandle_t api_lock;
static SemaphoreHandle_t state_lock;
static net_ntp_status_t s;
static char server_name[NET_NTP_SERVER_MAX + 1];   // lwIP keeps the pointer
static bool client_running;

static void lock(void)   { xSemaphoreTake(state_lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(state_lock); }

static bool yes_no(const char *key, bool dflt)
{
    char value[8];
    if (config_get("ntp", key, dflt ? "yes" : "no", value, sizeof value) != ESP_OK)
        return dflt;
    return strcasecmp(value, "no") != 0 && strcasecmp(value, "off") != 0
        && strcmp(value, "0") != 0;
}

// Read the settings into s (with the lock held by the caller) and say
// whether the client should run.
static bool read_settings(void)
{
    char value[CONFIG_VALUE_MAX + 1] = "";   // config_get may fail before writing it
    s.last_error[0] = '\0';

    if (config_get("ntp", "server", SERVER_DEFAULT, value, sizeof value) != ESP_OK
        || value[0] == '\0' || strlen(value) > NET_NTP_SERVER_MAX) {
        if (value[0] != '\0')
            ESP_LOGW(TAG, "ntp.server \"%.40s\" is not usable; using " SERVER_DEFAULT, value);
        strlcpy(value, SERVER_DEFAULT, sizeof value);
    }
    strlcpy(s.server, value, sizeof s.server);

    s.interval_s = INTERVAL_DEFAULT;
    if (config_get("ntp", "interval", "", value, sizeof value) == ESP_OK && value[0] != '\0') {
        char *end;
        long n = strtol(value, &end, 10);
        if (*end == '\0' && n >= INTERVAL_MIN && n <= 86400 * 30)
            s.interval_s = (uint32_t)n;
        else
            ESP_LOGW(TAG, "ntp.interval \"%.40s\" is not %d or more seconds; using %d", value,
                     INTERVAL_MIN, INTERVAL_DEFAULT);
    }

    s.utc_offset_min = 0;
    if (!yes_no("enabled", true)) {
        s.state = NET_NTP_OFF;
        return false;
    }
    if (config_get("clock", "utc_offset", "", value, sizeof value) != ESP_OK || value[0] == '\0') {
        s.state = NET_NTP_NO_OFFSET;
        strlcpy(s.last_error, "clock.utc_offset is not set", sizeof s.last_error);
        ESP_LOGI(TAG, "NTP: set clock.utc_offset to use it");
        return false;
    }
    const char *why = clock_parse_utc_offset(value, &s.utc_offset_min);
    if (why != NULL) {
        s.state = NET_NTP_NO_OFFSET;
        snprintf(s.last_error, sizeof s.last_error, "bad clock.utc_offset \"%.60s\"", value);
        ESP_LOGW(TAG, "NTP: clock.utc_offset \"%.60s\": %s", value, why);
        return false;
    }
    s.state = NET_NTP_WAITING;
    return true;
}

// (Re)start the client with the settings in s, or stop it. Called with
// api_lock held and state_lock free: lwIP's calls take the tcpip core lock.
static void restart_client(bool run)
{
    if (client_running) {
        esp_sntp_stop();
        client_running = false;
    }
    if (!run)
        return;
    lock();
    strlcpy(server_name, s.server, sizeof server_name);
    uint32_t interval_s = s.interval_s;
    unlock();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, server_name);
    esp_sntp_set_sync_interval(interval_s * 1000);
    esp_sntp_init();
    client_running = true;
}

// --- the hook: lwIP's SNTP client calls this with each answer (UTC)

void sntp_sync_time(struct timeval *tv)
{
    lock();
    int offset_min = s.utc_offset_min;
    unlock();
    time_t local = tv->tv_sec + (time_t)offset_min * 60;

    struct timeval now;
    gettimeofday(&now, NULL);
    int64_t step_ms = ((int64_t)local * 1000 + tv->tv_usec / 1000)
                      - ((int64_t)now.tv_sec * 1000 + now.tv_usec / 1000);

    esp_err_t err = clock_set(local);
    char error[NET_NTP_ERROR_MAX + 1] = "";
    if (err == ESP_ERR_INVALID_ARG) {
        strlcpy(error, "time out of range", sizeof error);
        ESP_LOGE(TAG, "NTP: the time is outside the clock's years; clock unchanged");
    } else {
        struct timeval set = { .tv_sec = local, .tv_usec = tv->tv_usec };
        settimeofday(&set, NULL);   // clock_set took whole seconds: keep the rest
        if (err != ESP_OK) {
            strlcpy(error, "clock chip not written", sizeof error);
            ESP_LOGW(TAG, "NTP: clock chip not written: %s", esp_err_to_name(err));
        }
    }
    sntp_set_sync_status(SNTP_SYNC_STATUS_COMPLETED);
    lock();
    strlcpy(s.last_error, error, sizeof s.last_error);
    if (err != ESP_ERR_INVALID_ARG) {
        s.state = NET_NTP_SYNCED;
        s.last_sync = local;
        s.last_step_ms = step_ms;
    }
    unlock();
    if (err != ESP_ERR_INVALID_ARG)
        ESP_LOGI(TAG, "NTP: clock moved %+lld.%03lld s", (long long)(step_ms / 1000),
                 (long long)llabs(step_ms % 1000));
}

// --- interface

// Read the settings and (re)start or stop the client; api_lock held.
static void apply_settings(void)
{
    lock();
    bool run = read_settings();
    unlock();
    restart_client(run);
}

void net_ntp_start(void)
{
    api_lock = xSemaphoreCreateMutex();
    state_lock = xSemaphoreCreateMutex();
    if (api_lock == NULL || state_lock == NULL) {
        ESP_LOGE(TAG, "NTP: no memory for its locks");
        if (api_lock != NULL)
            vSemaphoreDelete(api_lock);
        if (state_lock != NULL)
            vSemaphoreDelete(state_lock);
        api_lock = state_lock = NULL;
        return;
    }
    xSemaphoreTake(api_lock, portMAX_DELAY);
    apply_settings();
    xSemaphoreGive(api_lock);
}

void net_ntp_link_up(void)
{
    if (api_lock == NULL)
        return;
    xSemaphoreTake(api_lock, portMAX_DELAY);
    if (client_running)
        sntp_restart();
    xSemaphoreGive(api_lock);
}

esp_err_t net_ntp_sync(void)
{
    if (api_lock == NULL)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(api_lock, portMAX_DELAY);
    apply_settings();
    xSemaphoreGive(api_lock);
    return ESP_OK;
}

esp_err_t net_ntp_status(net_ntp_status_t *st)
{
    if (state_lock == NULL)
        return ESP_ERR_INVALID_STATE;
    if (st == NULL)
        return ESP_ERR_INVALID_ARG;
    lock();
    *st = s;
    unlock();
    return ESP_OK;
}
