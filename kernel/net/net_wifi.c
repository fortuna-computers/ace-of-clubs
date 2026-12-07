// Wi-Fi in station mode (net.h): bring-up at boot, the control calls, and
// the event handler that tracks the link and retries. The rules (what a
// disconnect reason means, the retry wait) are in net_policy.c.
//
// Locks: api_lock serializes the control calls (connect, on, off, forget,
// the start of a scan); state_lock guards `s` and is held only to read or
// write it, never across a driver call, because the driver's events run on
// the event loop task, which takes state_lock too. No lock is held while a
// scan waits, so a caller killed then leaves nothing taken.
#include "net.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "config.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "net_ntp.h"
#include "net_policy.h"
#include "nvs_flash.h"

// net_policy.c names the reasons by number, to build on the host.
_Static_assert(WIFI_REASON_ASSOC_LEAVE == 8 && WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT == 15
               && WIFI_REASON_802_1X_AUTH_FAILED == 23 && WIFI_REASON_BEACON_TIMEOUT == 200
               && WIFI_REASON_NO_AP_FOUND == 201 && WIFI_REASON_AUTH_FAIL == 202
               && WIFI_REASON_HANDSHAKE_TIMEOUT == 204 && WIFI_REASON_CONNECTION_FAIL == 205
               && WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY == 210
               && WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD == 211,
               "net_policy.c reason codes");

static const char *TAG = "net";

#define SCAN_STEP_MS  100
#define SCAN_LIMIT_MS 10000    // the driver's scan takes ~2 s; give up after this

static const char *const state_names[] = { "off", "idle", "connecting", "connected" };

static SemaphoreHandle_t api_lock;
static SemaphoreHandle_t state_lock;
static esp_netif_t *sta;
static esp_timer_handle_t retry_timer;
static bool ready;    // net_init finished

static struct {
    net_wifi_state_t state;
    int retry_s;                            // the last retry wait; 0 after success
    char last_error[NET_ERROR_MAX + 1];
    bool scanning;                          // a scan is under way in the driver
    bool scan_done;                         // results below are fresh
    esp_err_t scan_err;
    int scan_found;
    net_wifi_ap_t scan[NET_SCAN_MAX];
} s;

static void lock(void)   { xSemaphoreTake(state_lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(state_lock); }

// With state_lock held.
static void set_state(net_wifi_state_t state)
{
    if (s.state != state)
        ESP_LOGI(TAG, "Wi-Fi %s -> %s", state_names[s.state], state_names[state]);
    s.state = state;
}

static void set_state_locked(net_wifi_state_t state)
{
    lock();
    set_state(state);
    unlock();
}

static net_wifi_state_t get_state(void)
{
    lock();
    net_wifi_state_t state = s.state;
    unlock();
    return state;
}

// The network the driver remembers; "" when none.
static void saved_ssid(char out[NET_SSID_MAX + 1])
{
    wifi_config_t cfg;
    out[0] = '\0';
    if (esp_wifi_get_config(WIFI_IF_STA, &cfg) != ESP_OK)
        return;
    size_t n = strnlen((const char *)cfg.sta.ssid, sizeof cfg.sta.ssid);
    memcpy(out, cfg.sta.ssid, n);
    out[n] = '\0';
}

static bool has_saved_network(void)
{
    char ssid[NET_SSID_MAX + 1];
    saved_ssid(ssid);
    return ssid[0] != '\0';
}

static void connect_now(void)
{
    set_state_locked(NET_WIFI_CONNECTING);
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK)
        ESP_LOGW(TAG, "esp_wifi_connect: %s", esp_err_to_name(err));
}

static void stop_retry(void)
{
    esp_timer_stop(retry_timer);   // ESP_ERR_INVALID_STATE when not armed: fine
}

// --- events (the event loop task)

static void on_disconnected(int reason)
{
    net_reason_action_t action = net_reason_action(reason);
    lock();
    if (s.state == NET_WIFI_OFF || s.state == NET_WIFI_IDLE || action == NET_REASON_OURS) {
        unlock();
        ESP_LOGD(TAG, "disconnected (reason %d), not retrying", reason);
        return;
    }
    strlcpy(s.last_error, net_reason_text(reason), sizeof s.last_error);
    if (action == NET_REASON_GIVE_UP) {
        set_state(NET_WIFI_IDLE);
        unlock();
        ESP_LOGW(TAG, "%s (reason %d); not retrying until on/connect", net_reason_text(reason),
                 reason);
        return;
    }
    s.retry_s = net_retry_next(s.retry_s);
    int wait_s = s.retry_s;
    set_state(NET_WIFI_CONNECTING);
    unlock();
    ESP_LOGI(TAG, "%s (reason %d); retrying in %d s", net_reason_text(reason), reason, wait_s);
    stop_retry();
    esp_timer_start_once(retry_timer, (uint64_t)wait_s * 1000000);
}

static int by_rssi(const void *a, const void *b)
{
    return ((const net_wifi_ap_t *)b)->rssi - ((const net_wifi_ap_t *)a)->rssi;
}

// Take the driver's results (which frees its list) into s.scan.
static void on_scan_done(const wifi_event_sta_scan_done_t *ev)
{
    static wifi_ap_record_t records[NET_SCAN_MAX];   // only this task uses it
    uint16_t n = NET_SCAN_MAX;
    esp_err_t err = esp_wifi_scan_get_ap_records(&n, records);
    if (err == ESP_OK && ev->status != 0)
        err = ESP_FAIL;
    if (err != ESP_OK)
        n = 0;
    lock();
    for (int i = 0; i < n; i++) {
        net_wifi_ap_t *ap = &s.scan[i];
        strlcpy(ap->ssid, (const char *)records[i].ssid, sizeof ap->ssid);
        ap->rssi = records[i].rssi;
        ap->channel = records[i].primary;
        ap->secured = records[i].authmode != WIFI_AUTH_OPEN;
    }
    qsort(s.scan, n, sizeof s.scan[0], by_rssi);
    s.scan_found = n;
    s.scan_err = err;
    s.scan_done = true;
    s.scanning = false;
    unlock();
    ESP_LOGI(TAG, "scan: %d networks%s", n, err == ESP_OK ? "" : " (failed)");
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (has_saved_network())
            connect_now();
        else
            set_state_locked(NET_WIFI_IDLE);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        on_disconnected(((wifi_event_sta_disconnected_t *)data)->reason);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        on_scan_done(data);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = data;
        lock();
        s.retry_s = 0;
        s.last_error[0] = '\0';
        set_state(NET_WIFI_CONNECTED);
        unlock();
        ESP_LOGI(TAG, "address " IPSTR ", gateway " IPSTR, IP2STR(&ev->ip_info.ip),
                 IP2STR(&ev->ip_info.gw));
        net_ntp_link_up();
    }
}

// The retry timer (esp_timer task).
static void on_retry(void *arg)
{
    (void)arg;
    if (get_state() == NET_WIFI_CONNECTING) {
        esp_err_t err = esp_wifi_connect();
        if (err != ESP_OK)
            ESP_LOGW(TAG, "retry: esp_wifi_connect: %s", esp_err_to_name(err));
    }
}

// --- settings

static bool enabled_setting(void)
{
    char value[8];
    if (config_get("wifi", "enabled", "yes", value, sizeof value) != ESP_OK)
        return true;   // unreadable or odd: logged by config; Wi-Fi stays usable
    return strcasecmp(value, "no") != 0 && strcasecmp(value, "off") != 0
        && strcmp(value, "0") != 0;
}

// Save wifi.enabled if it changes. Errors as config_set (ESP_ERR_NOT_FOUND:
// no card).
static esp_err_t save_enabled(bool on)
{
    if (enabled_setting() == on)
        return ESP_OK;
    esp_err_t err = config_set("wifi", "enabled", on ? "yes" : "no");
    if (err != ESP_OK)
        ESP_LOGW(TAG, "wifi.enabled = %s not saved: %s", on ? "yes" : "no",
                 esp_err_to_name(err));
    return err;
}

// --- bring-up

static esp_err_t init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // The partition is full or from another NVS version: start it over
        // (the saved network is lost).
        ESP_LOGW(TAG, "NVS partition erased: %s", esp_err_to_name(err));
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "nvs_flash_erase");
        err = nvs_flash_init();
    }
    return err;
}

void net_hostname(char *out, size_t size)
{
    if (config_get("wifi", "hostname", NET_HOSTNAME_DEFAULT, out, size) != ESP_OK || out[0] == '\0')
        strlcpy(out, NET_HOSTNAME_DEFAULT, size);
}

esp_err_t net_init(void)
{
    if (ready)
        return ESP_ERR_INVALID_STATE;
    size_t internal_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    ESP_RETURN_ON_ERROR(init_nvs(), TAG, "NVS");
    api_lock = xSemaphoreCreateMutex();
    state_lock = xSemaphoreCreateMutex();
    if (api_lock == NULL || state_lock == NULL)
        return ESP_ERR_NO_MEM;

    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "esp_netif_init");
    esp_err_t err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)   // already made: fine
        return err;
    sta = esp_netif_create_default_wifi_sta();
    if (sta == NULL)
        return ESP_FAIL;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "esp_wifi_init");
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                            on_event, NULL, NULL),
                        TAG, "Wi-Fi events");
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                            on_event, NULL, NULL),
                        TAG, "IP events");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "station mode");
    // Power save delays incoming packets by 100+ ms (bad for telnet/ssh);
    // the board isn't on a battery.
    ESP_RETURN_ON_ERROR(esp_wifi_set_ps(WIFI_PS_NONE), TAG, "power save");

    char hostname[CONFIG_VALUE_MAX + 1];
    net_hostname(hostname, sizeof hostname);
    err = esp_netif_set_hostname(sta, hostname);
    if (err != ESP_OK)
        ESP_LOGW(TAG, "hostname \"%s\": %s", hostname, esp_err_to_name(err));

    const esp_timer_create_args_t timer_args = { .callback = on_retry, .name = "wifi_retry" };
    ESP_RETURN_ON_ERROR(esp_timer_create(&timer_args, &retry_timer), TAG, "retry timer");

    char ssid[NET_SSID_MAX + 1];
    saved_ssid(ssid);
    s.state = NET_WIFI_OFF;
    ready = true;
    net_ntp_start();
    if (!enabled_setting()) {
        ESP_LOGI(TAG, "Wi-Fi off (wifi.enabled); saved network \"%s\"", ssid);
        return ESP_OK;
    }
    ESP_LOGI(TAG, "Wi-Fi on as %s; saved network \"%s\"", hostname, ssid);
    set_state_locked(NET_WIFI_IDLE);
    err = esp_wifi_start();   // WIFI_EVENT_STA_START then connects
    if (err != ESP_OK)
        set_state_locked(NET_WIFI_OFF);
    ESP_LOGI(TAG, "internal RAM: %u KB free before Wi-Fi, %u KB after",
             (unsigned)(internal_before / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    return err;
}

// --- control calls

// Radio on (from off) or a fresh try (from idle), after a connect or on.
static esp_err_t start_or_connect(void)
{
    net_wifi_state_t state = get_state();
    if (state == NET_WIFI_OFF) {
        set_state_locked(NET_WIFI_IDLE);
        esp_err_t err = esp_wifi_start();   // STA_START connects if a network is saved
        if (err != ESP_OK) {
            set_state_locked(NET_WIFI_OFF);
            ESP_LOGE(TAG, "esp_wifi_start: %s", esp_err_to_name(err));
        }
        return err;
    }
    if (state == NET_WIFI_IDLE && has_saved_network())
        connect_now();
    return ESP_OK;
}

static bool valid_network(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0' || strnlen(ssid, NET_SSID_MAX + 1) > NET_SSID_MAX)
        return false;
    if (password == NULL || password[0] == '\0')
        return true;
    size_t n = strnlen(password, NET_PASSWORD_MAX + 1);
    return n >= NET_PASSWORD_MIN && n <= NET_PASSWORD_MAX;
}

esp_err_t net_wifi_connect(const char *ssid, const char *password)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if (!valid_network(ssid, password))
        return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(api_lock, portMAX_DELAY);
    stop_retry();
    if (get_state() != NET_WIFI_OFF) {
        set_state_locked(NET_WIFI_IDLE);   // our own disconnect isn't retried
        esp_wifi_disconnect();
    }
    wifi_config_t cfg = { 0 };   // the driver's defaults: WPA2 or better with a password
    memcpy(cfg.sta.ssid, ssid, strlen(ssid));
    if (password != NULL)
        memcpy(cfg.sta.password, password, strlen(password));
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err == ESP_OK) {
        lock();
        s.retry_s = 0;
        s.last_error[0] = '\0';
        unlock();
        ESP_LOGI(TAG, "network \"%s\" saved", ssid);
        esp_err_t save_err = save_enabled(true);
        err = start_or_connect();
        if (err == ESP_OK)
            err = save_err;
    } else {
        ESP_LOGE(TAG, "esp_wifi_set_config: %s", esp_err_to_name(err));
    }
    xSemaphoreGive(api_lock);
    return err;
}

esp_err_t net_wifi_on(void)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(api_lock, portMAX_DELAY);
    esp_err_t save_err = save_enabled(true);
    lock();
    s.retry_s = 0;
    unlock();
    esp_err_t err = start_or_connect();
    xSemaphoreGive(api_lock);
    return err != ESP_OK ? err : save_err;
}

// The radio off; wifi.enabled is the caller's business. Called with
// api_lock held.
static esp_err_t radio_off(void)
{
    stop_retry();
    lock();
    set_state(NET_WIFI_OFF);
    if (s.scanning) {   // a scan waiting for results ends with "off"
        s.scanning = false;
        s.scan_done = true;
        s.scan_found = 0;
        s.scan_err = ESP_ERR_WIFI_NOT_STARTED;
    }
    unlock();
    esp_err_t err = esp_wifi_stop();
    if (err == ESP_ERR_WIFI_NOT_STARTED)
        err = ESP_OK;
    if (err != ESP_OK)
        ESP_LOGE(TAG, "esp_wifi_stop: %s", esp_err_to_name(err));
    return err;
}

esp_err_t net_wifi_off(void)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(api_lock, portMAX_DELAY);
    esp_err_t save_err = save_enabled(false);
    esp_err_t err = radio_off();
    xSemaphoreGive(api_lock);
    return err != ESP_OK ? err : save_err;
}

esp_err_t net_wifi_stop(void)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(api_lock, portMAX_DELAY);
    esp_err_t err = radio_off();
    xSemaphoreGive(api_lock);
    return err;
}

esp_err_t net_wifi_forget(void)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(api_lock, portMAX_DELAY);
    stop_retry();
    lock();
    if (s.state != NET_WIFI_OFF)
        set_state(NET_WIFI_IDLE);
    s.last_error[0] = '\0';
    unlock();
    esp_wifi_disconnect();   // ESP_ERR_WIFI_NOT_STARTED when off: fine
    wifi_config_t cfg = { 0 };
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err == ESP_OK)
        ESP_LOGI(TAG, "saved network forgotten");
    else
        ESP_LOGE(TAG, "forget: esp_wifi_set_config: %s", esp_err_to_name(err));
    xSemaphoreGive(api_lock);
    return err;
}

esp_err_t net_wifi_scan(net_wifi_ap_t *aps, int max, int *count, bool (*check)(void))
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if (max < 0 || (max > 0 && aps == NULL) || count == NULL)
        return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(api_lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    lock();
    if (s.state == NET_WIFI_OFF)
        err = ESP_ERR_WIFI_NOT_STARTED;
    else if (s.scanning)
        err = ESP_ERR_WIFI_STATE;
    else {
        s.scanning = true;
        s.scan_done = false;
    }
    unlock();
    if (err == ESP_OK) {
        err = esp_wifi_scan_start(NULL, false);
        if (err != ESP_OK) {
            lock();
            s.scanning = false;
            unlock();
        }
    }
    xSemaphoreGive(api_lock);
    if (err != ESP_OK)
        return err;

    for (int waited = 0;; waited += SCAN_STEP_MS) {
        lock();
        bool done = s.scan_done;
        if (done) {
            err = s.scan_err;
            *count = s.scan_found;
            int n = s.scan_found < max ? s.scan_found : max;
            memcpy(aps, s.scan, n * sizeof s.scan[0]);
        }
        unlock();
        if (done)
            return err;
        if (waited >= SCAN_LIMIT_MS) {
            ESP_LOGW(TAG, "scan: no result after %d ms", SCAN_LIMIT_MS);
            esp_wifi_scan_stop();
            lock();
            s.scanning = false;
            unlock();
            return ESP_ERR_TIMEOUT;
        }
        if (check != NULL && !check())
            return ESP_ERR_TIMEOUT;   // the scan finishes on its own
        vTaskDelay(pdMS_TO_TICKS(SCAN_STEP_MS));
    }
}

esp_err_t net_wifi_status(net_wifi_status_t *st)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if (st == NULL)
        return ESP_ERR_INVALID_ARG;
    memset(st, 0, sizeof *st);
    lock();
    st->state = s.state;
    strlcpy(st->last_error, s.last_error, sizeof st->last_error);
    unlock();
    saved_ssid(st->ssid);
    esp_wifi_get_mac(WIFI_IF_STA, st->mac);
    if (st->state != NET_WIFI_CONNECTED)
        return ESP_OK;

    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        st->rssi = ap.rssi;
        st->channel = ap.primary;
    }
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(sta, &ip) == ESP_OK) {
        st->ip = ip.ip.addr;
        st->netmask = ip.netmask.addr;
        st->gateway = ip.gw.addr;
    }
    esp_netif_dns_info_t dns;
    if (esp_netif_get_dns_info(sta, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK
        && dns.ip.type == ESP_IPADDR_TYPE_V4)
        st->dns = dns.ip.u_addr.ip4.addr;
    return ESP_OK;
}
