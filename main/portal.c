#include "portal.h"
#include "rtl_tcp.h"
#include "portal_tls.h"
#include "receiver.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_https_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mbedtls/pem.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/platform_util.h"
#include <stdlib.h>
#include "nvs.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define STA_IP BIT0
#define STA_LOST BIT1
#define WAKE BIT2
#define SCAN BIT3
#define FORGET BIT4
#define STA_STARTED BIT5
#define STA_STOPPED BIT6
#define AP_STARTED BIT7
#define AP_STOPPED BIT8
#define SCAN_DONE BIT9
#define NETWORK_EVENTS (WAKE | SCAN | FORGET)
#define NETWORK_SCHEMA 1
#define AUDIO_HISTORY 4096
#define AUDIO_CHUNK 960
#define PORTAL_PORT 443
static const char *TAG = "ksdr_portal";
typedef struct { char ssid[33], pass[65]; uint8_t hidden; } network_t;
typedef struct {
    uint8_t version, count;
    network_t entries[KSDR_WIFI_PROFILES_MAX];
} networks_t;
typedef struct { uint8_t salt[16], hash[32]; } secret_t;
static networks_t profiles = {.version = NETWORK_SCHEMA};
static network_t requested_network;
static portal_scan_result_t scan_result;
static bool wifi_enabled, profiles_dirty, web_tuning;
static SemaphoreHandle_t mutex, pcm_lock;
static EventGroupHandle_t events;
static esp_netif_t *sta, *ap;
static httpd_handle_t server;
static nvs_handle_t storage;
static bool enabled, wifi_ready, first_login = true;
static EventBits_t radio_interfaces;
static atomic_uint scan_count, scan_status;
static atomic_bool feed_enabled;
static atomic_uint disconnect_reason;
static char status_line[128] = "Portal off";
static secret_t secret;
static char token[65];
// Separate 128-bit streaming credential fits IDF 5.5's 50-byte subprotocol buffer.
static char stream_key[33];
static int64_t expiry, next_login;
static unsigned login_failures;
static uint32_t server_ipv4;
static int16_t history[AUDIO_HISTORY];
static uint32_t audio_head;
extern const uint8_t page_start[] asm("_binary_portal_html_start");
extern const uint8_t page_end[] asm("_binary_portal_html_end");

static void show(const char *text)
{
    xSemaphoreTake(mutex, portMAX_DELAY);
    snprintf(status_line, sizeof(status_line), "%s", text);
    xSemaphoreGive(mutex);
}
void portal_status(char *out, size_t size)
{
    if (mutex) xSemaphoreTake(mutex, portMAX_DELAY);
    snprintf(out, size, "%s", status_line);
    if (mutex) xSemaphoreGive(mutex);
}
bool portal_enable(bool on)
{
    if (!events) return false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    enabled = on;
    if (on) wifi_enabled = true;
    else web_tuning = false;
    xEventGroupSetBits(events, WAKE);
    xSemaphoreGive(mutex);
    return true;
}

bool portal_wifi_off(void)
{
    if (!events) return false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    wifi_enabled = enabled = web_tuning = false;
    mbedtls_platform_zeroize(&requested_network, sizeof(requested_network));
    xEventGroupSetBits(events, WAKE);
    xSemaphoreGive(mutex);
    return true;
}

void portal_allow_tuning(bool allow)
{
    if (!events) return;
    xSemaphoreTake(mutex, portMAX_DELAY);
    web_tuning = allow;
    xSemaphoreGive(mutex);
}

bool portal_tuning_allowed(void)
{
    if (!events) return false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    bool allowed = web_tuning;
    xSemaphoreGive(mutex);
    return allowed;
}

static bool valid_password(const char *password)
{
    size_t len = strlen(password);
    if (!len || (len >= 8 && len < 64)) return true;
    return len == 64 && strspn(password, "0123456789abcdefABCDEF") == 64;
}

static void request_join(const network_t *network)
{
    requested_network = *network;
    wifi_enabled = true;
}

bool portal_join(const char *ssid, const char *password, bool hidden)
{
    if (!events || !ssid[0] || strlen(ssid) > 32 || !valid_password(password)) return false;
    network_t p = {.hidden = hidden};
    snprintf(p.ssid, sizeof(p.ssid), "%s", ssid);
    snprintf(p.pass, sizeof(p.pass), "%s", password);
    xSemaphoreTake(mutex, portMAX_DELAY);
    request_join(&p);
    xEventGroupSetBits(events, WAKE);
    xSemaphoreGive(mutex);
    mbedtls_platform_zeroize(&p, sizeof(p));
    return true;
}

bool portal_rejoin(const char *ssid)
{
    if (!events) return false;
    bool found = false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    for (unsigned i = 0; i < profiles.count; i++) {
        if (strcmp(profiles.entries[i].ssid, ssid)) continue;
        request_join(&profiles.entries[i]);
        found = true;
        break;
    }
    if (found) xEventGroupSetBits(events, WAKE);
    xSemaphoreGive(mutex);
    return found;
}

bool portal_forget_all(void)
{
    if (!events) return false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    xEventGroupSetBits(events, WAKE | FORGET);
    xSemaphoreGive(mutex);
    return true;
}

bool portal_scan(void)
{
    if (!events) return false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    scan_result.state = WIFI_SCAN_BUSY;
    scan_result.count = 0;
    scan_result.error[0] = 0;
    ++scan_result.generation;
    xEventGroupSetBits(events, SCAN);
    xSemaphoreGive(mutex);
    return true;
}

void portal_scan_result(portal_scan_result_t *result)
{
    if (!mutex) { *result = (portal_scan_result_t){.state = WIFI_SCAN_ERROR}; return; }
    xSemaphoreTake(mutex, portMAX_DELAY);
    *result = scan_result;
    xSemaphoreGive(mutex);
}

unsigned portal_saved(char ssids[KSDR_WIFI_PROFILES_MAX][33])
{
    if (!mutex) return 0;
    xSemaphoreTake(mutex, portMAX_DELAY);
    for (unsigned i = 0; i < profiles.count; i++) memcpy(ssids[i], profiles.entries[i].ssid, 33);
    unsigned count = profiles.count;
    xSemaphoreGive(mutex);
    return count;
}

void portal_feed_pcm(const int16_t *src, size_t count)
{
    if (!atomic_load(&feed_enabled) || xSemaphoreTake(pcm_lock, 0) != pdTRUE) return;
    for (size_t i = 0; i < count; i++) history[(audio_head++) % AUDIO_HISTORY] = src[i];
    xSemaphoreGive(pcm_lock);
}
static bool equal_secret(const void *a, const void *b, size_t size)
{
    const uint8_t *x = a, *y = b;
    unsigned diff = 0;
    for (size_t i = 0; i < size; i++) diff |= x[i] ^ y[i];
    return diff == 0;
}
static bool digest(const uint8_t salt[16], const char *password, uint8_t out[32])
{
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const uint8_t *)password,
                                        strlen(password), salt, 16, 20000, 32, out) == 0;
}
static esp_err_t fail(httpd_req_t *req, const char *code, const char *note)
{
    httpd_resp_set_status(req, code);
    return httpd_resp_sendstr(req, note);
}
static bool body(httpd_req_t *req, char *out, size_t size)
{
    if (!req->content_len || req->content_len >= size) return false;
    unsigned done = 0;
    while (done < req->content_len) {
        int got = httpd_req_recv(req, out + done, req->content_len - done);
        if (got <= 0) return false;
        done += got;
    }
    if (memchr(out, 0, done)) return false;
    out[done] = 0;
    return true;
}
static bool authorized(httpd_req_t *req)
{
    char header[80];
    return token[0] && esp_timer_get_time() < expiry &&
           httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) == ESP_OK &&
           strlen(header) == 71 && !memcmp(header, "Bearer ", 7) &&
           equal_secret(header + 7, token, 64);
}
static void no_cache(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
}
static esp_err_t home(httpd_req_t *req)
{
    ESP_LOGI(TAG, "HTTPS home internal=%zu largest=%zu stack=%u",
             heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    no_cache(req);
    httpd_resp_set_hdr(req, "Content-Security-Policy", "default-src 'self'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; frame-ancestors 'none'");
    return httpd_resp_send(req, (const char *)page_start, page_end - page_start);
}
static esp_err_t login(httpd_req_t *req)
{
    no_cache(req);
    int64_t now = esp_timer_get_time();
    if (now < next_login) return fail(req, "429 Too Many Requests", "Wait before trying again");
    char input[88];
    if (!body(req, input, sizeof(input))) return fail(req, "400 Bad Request", "Invalid sign-in");
    char *pass = strchr(input, '\n');
    if (!pass || strlen(pass + 1) > 64) return fail(req, "400 Bad Request", "Invalid sign-in");
    *pass++ = 0;
    ESP_LOGI(TAG, "Login check started (internal free=%zu, stack margin=%u)",
             heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)uxTaskGetStackHighWaterMark(NULL));
    bool ok;
    if (first_login) ok = !strcmp(pass, "password");
    else {
        uint8_t hash[32];
        ok = digest(secret.salt, pass, hash) && equal_secret(hash, secret.hash, sizeof(hash));
        mbedtls_platform_zeroize(hash, sizeof(hash));
    }
    mbedtls_platform_zeroize(pass, strlen(pass));
    if (!ok || strcmp(input, "admin")) {
        if (++login_failures >= 5) {
            next_login = now + 30000000;
            login_failures = 0;
        }
        return fail(req, "401 Unauthorized", "Invalid username or password");
    }
    login_failures = 0;
    ESP_LOGI(TAG, "Login verified (stack margin=%u)", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    uint8_t bytes[32];
    esp_fill_random(bytes, sizeof(bytes));
    for (unsigned i = 0; i < sizeof(bytes); i++) snprintf(token + 2 * i, 3, "%02x", bytes[i]);
    expiry = now + 30 * 60 * 1000000LL;
    esp_fill_random(bytes, 16);
    for (unsigned i = 0; i < 16; ++i) snprintf(stream_key + 2*i, 3, "%02x", bytes[i]);
    mbedtls_platform_zeroize(bytes, sizeof(bytes));
    char reply[160];
    snprintf(reply, sizeof(reply), "{\"token\":\"%s\",\"stream\":\"%s\",\"change\":%s}", token, stream_key, first_login ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    esp_err_t sent = httpd_resp_sendstr(req, reply);
    ESP_LOGI(TAG, "Login response status=%s", esp_err_to_name(sent));
    return sent;
}
static esp_err_t change(httpd_req_t *req)
{
    if (!authorized(req)) return fail(req, "401 Unauthorized", "Sign in again");
    char password[65];
    if (!body(req, password, sizeof(password)) || strlen(password) < 10 || !strcmp(password, "password"))
        return fail(req, "400 Bad Request", "Choose a new password with 10 to 64 characters");
    secret_t next;
    esp_fill_random(next.salt, sizeof(next.salt));
    bool derived = digest(next.salt, password, next.hash);
    mbedtls_platform_zeroize(password, sizeof(password));
    if (!derived) return fail(req, "500 Internal Server Error", "Could not store password");
    if (!storage || nvs_set_blob(storage, "admin", &next, sizeof(next)) != ESP_OK || nvs_commit(storage) != ESP_OK)
        return fail(req, "500 Internal Server Error", "Could not save password");
    secret = next;
    first_login = false;
    token[0] = 0;
    return httpd_resp_sendstr(req, "Password changed. Sign in again.");
}
static bool operational(httpd_req_t *req)
{
    if (!authorized(req)) {
        fail(req, "401 Unauthorized", "Sign in again");
        return false;
    }
    if (first_login) {
        fail(req, "403 Forbidden", "Change the initial password");
        return false;
    }
    no_cache(req);
    return true;
}
static esp_err_t tune(httpd_req_t *req)
{
    if (!operational(req)) return ESP_OK;
    if (!portal_tuning_allowed()) return fail(req, "403 Forbidden", "Enable web tuning on the touchscreen");
    char value[11];
    if (!body(req, value, sizeof(value))) return fail(req, "400 Bad Request", "Enter a frequency in Hz");
    uint64_t hz = 0;
    for (const char *digit = value; *digit; ++digit) {
        if (*digit < '0' || *digit > '9') return fail(req, "400 Bad Request", "Enter a frequency in Hz");
        hz = hz * 10 + (*digit - '0');
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
    bool allowed = enabled && web_tuning && !rtl_tcp_connected();
    bool tuned = allowed && receiver_tune(hz);
    xSemaphoreGive(mutex);
    if (!allowed) return fail(req, "403 Forbidden", "Enable web tuning on the touchscreen");
    if (!tuned) return fail(req, "400 Bad Request", "Frequency is outside the supported tuner range");
    return httpd_resp_sendstr(req, "Tune requested");
}

static size_t snapshot_data(uint8_t *out)
{
    static float bins[KSDR_FFT_MAX];
    static int8_t plot[512];
    static unsigned used;
    static uint32_t seq, center, span;
    unsigned n = receiver_spectrum(bins, KSDR_FFT_MAX, &seq, &center, &span);
    if (n) {
        used = 512;
        for (unsigned i = 0; i < used; i++) {
            float peak = -127;
            for (unsigned j = i * n / used; j < (i + 1) * n / used; j++) if (bins[j] > peak) peak = bins[j];
            plot[i] = (int8_t)(peak > 0 ? 0 : peak);
        }
    }
    receiver_settings_t s;
    receiver_status_t d;
    receiver_get(&s, &d);
    if ((!d.streaming && !d.simulation && !d.replay) || rtl_tcp_connected()) used = 0;
    uint32_t header[] = {d.replay && d.applied_frequency ? d.applied_frequency : s.frequency, s.mode, rtl_tcp_connected() ? 5 : d.replay ? 4 : d.paused ? 3 : d.simulation ? 2 : d.streaming ? 1 : 0,
                         seq, used, center, span, !d.replay && !rtl_tcp_connected() && portal_tuning_allowed(), d.applied_frequency};
    memcpy(out, header, sizeof(header));
    memcpy(out + sizeof(header), plot, used);
    return sizeof(header) + used;
}
static esp_err_t snapshot(httpd_req_t *req)
{
    if (!operational(req)) return ESP_OK;
    static uint8_t buffer[36 + 512];
    const size_t length = snapshot_data(buffer);
    httpd_resp_set_type(req, "application/octet-stream");
    return httpd_resp_send(req, (const char *)buffer, length);
}

static size_t pcm_data(uint32_t after, uint8_t *out)
{
    xSemaphoreTake(pcm_lock, portMAX_DELAY);
    uint32_t head = audio_head;
    if (!after || head - after > AUDIO_HISTORY) after = head;
    unsigned n = head - after;
    if (n > AUDIO_CHUNK) n = AUDIO_CHUNK;
    const uint32_t next = after + n;
    memcpy(out, &next, sizeof(next));
    for (unsigned i = 0; i < n; ++i) {
        const int16_t sample = history[(after + i) % AUDIO_HISTORY];
        memcpy(out + sizeof(next) + i * sizeof(sample), &sample, sizeof(sample));
    }
    xSemaphoreGive(pcm_lock);
    return sizeof(next) + n * sizeof(int16_t);
}

static esp_err_t pcm(httpd_req_t *req)
{
    if (!operational(req)) return ESP_OK;
    char query[48], offset[16];
    uint32_t after = 0;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "after", offset, sizeof(offset)) == ESP_OK) after = strtoul(offset, NULL, 10);
    static uint8_t buffer[4 + AUDIO_CHUNK * sizeof(int16_t)];
    const size_t length = pcm_data(after, buffer);
    httpd_resp_set_type(req, "application/octet-stream");
    return httpd_resp_send(req, (const char *)buffer, length);
}

#if CONFIG_HTTPD_WS_SUPPORT && CONFIG_HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT
static esp_err_t stream_auth(httpd_req_t *req)
{
    char protocols[80];
    if (first_login || !token[0] || esp_timer_get_time() >= expiry ||
        httpd_req_get_hdr_value_str(req, "Sec-WebSocket-Protocol", protocols, sizeof(protocols)) != ESP_OK ||
        strncmp(protocols, "ksdr-v1,", 8)) return ESP_FAIL;
    const char *presented = protocols + 8;
    while (*presented == ' ') ++presented;
    if (strlen(presented) != 32 || !equal_secret(presented, stream_key, 32)) return ESP_FAIL;
    char *session = strdup(presented);
    if (!session) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "Stream authenticated stack=%u", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    req->sess_ctx = session;
    req->free_ctx = free;
    return ESP_OK;
}

static esp_err_t stream_ws(httpd_req_t *req)
{
    if (first_login || !req->sess_ctx || !token[0] || esp_timer_get_time() >= expiry ||
        !equal_secret(req->sess_ctx, stream_key, 32)) return ESP_FAIL;
    uint8_t command[5];
    httpd_ws_frame_t frame = {0};
    if (httpd_ws_recv_frame(req, &frame, 0) != ESP_OK ||
        frame.type != HTTPD_WS_TYPE_BINARY || frame.fragmented ||
        (frame.len != 1 && frame.len != 5)) return ESP_FAIL;
    frame.payload = command;
    if (httpd_ws_recv_frame(req, &frame, sizeof(command)) != ESP_OK) return ESP_FAIL;
    static uint8_t reply[1 + 4 + AUDIO_CHUNK * sizeof(int16_t) + 36 + 512];
    reply[0] = command[0];
    size_t size;
    if (frame.len == 1 && command[0] == 1) {
        size = snapshot_data(reply + 1);
    } else if (frame.len == 5 && command[0] == 2) {
        uint32_t after;
        memcpy(&after, command + 1, sizeof(after));
        size = pcm_data(after, reply + 1);
    } else return ESP_FAIL;
    frame = (httpd_ws_frame_t){.type = HTTPD_WS_TYPE_BINARY, .payload = reply, .len = size + 1};
    return httpd_ws_send_frame(req, &frame);
}
#endif

static esp_err_t controls(httpd_req_t *req)
{
    if (!operational(req)) return ESP_OK;
    if (req->method == HTTP_POST) {
        if (!portal_tuning_allowed()) return fail(req, "403 Forbidden", "Enable web tuning on the touchscreen");
        char raw[26], tail;
        unsigned mode, bandwidth;
        if (!body(req, raw, sizeof(raw)) || sscanf(raw, "%u,%u%c", &mode, &bandwidth, &tail) != 2 ||
            mode >= MODE_COUNT || bandwidth < 250 || bandwidth > 200000)
            return fail(req, "400 Bad Request", "Invalid mode or bandwidth");
        xSemaphoreTake(mutex, portMAX_DELAY);
        bool changed = enabled && web_tuning && !rtl_tcp_connected() && receiver_set_filter(mode, bandwidth);
        xSemaphoreGive(mutex);
        if (!changed) return fail(req, "409 Conflict", "Settings could not be applied");
    }
    receiver_settings_t settings;
    digital_status_t digital;
    receiver_get(&settings, NULL);
    receiver_digital_status(&digital);
    char json[155];
    snprintf(json, sizeof(json), "{\"mode\":%u,\"bandwidth\":%lu,\"decoder\":%u,\"voice_samples\":%lu}",
             settings.mode, (unsigned long)settings.bandwidth, digital.mode, (unsigned long)digital.voice_samples);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, json);
}

typedef struct {
    uint32_t ipv4;
    portal_tls_identity_t identity;
} portal_ca_record_t;

static esp_err_t load_portal_ca(portal_ca_record_t *record, uint32_t ipv4)
{
    if (!storage) return ESP_ERR_INVALID_STATE;
    size_t length = sizeof(*record);
    esp_err_t err = nvs_get_blob(storage, "tls_ip_ca_v1", record, &length);
    portal_tls_identity_t *root = &record->identity;
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND && err != ESP_ERR_NVS_INVALID_LENGTH) return err;
    if (err != ESP_OK || length != sizeof(*record) || record->ipv4 != ipv4 ||
        !root->cert_length || root->cert_length > sizeof(root->certificate) ||
        !root->key_length || root->key_length > sizeof(root->private_key)) {
        memset(record, 0, sizeof(*record));
        int rc = portal_tls_make_root(root);
        if (rc) {
            ESP_LOGE(TAG, "CA generation failed (%d)", rc);
            return ESP_FAIL;
        }
        record->ipv4 = ipv4;
        ESP_RETURN_ON_ERROR(nvs_set_blob(storage, "tls_ip_ca_v1", record, sizeof(*record)), TAG, "Save IP CA");
        ESP_RETURN_ON_ERROR(nvs_commit(storage), TAG, "Commit IP CA");
        ESP_LOGI(TAG, "Generated a new portal CA for the active IPv4 address");
    }

    // Retire the 0.2.8 device-wide CA after saving the IP-specific CA.
    err = nvs_erase_key(storage, "tls_ca_v1");
    if (err == ESP_OK) return nvs_commit(storage);
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}

static esp_err_t start_server(const esp_ip4_addr_t *address)
{
    static portal_ca_record_t ca;
    static portal_tls_identity_t leaf;
    uint8_t ipv4[] = {esp_ip4_addr1(address), esp_ip4_addr2(address), esp_ip4_addr3(address), esp_ip4_addr4(address)};
    esp_err_t err = load_portal_ca(&ca, address->addr);
    if (err == ESP_OK) {
        int rc = portal_tls_make_server(&leaf, &ca.identity, ipv4);
        if (rc) {
            ESP_LOGE(TAG, "IP certificate generation failed (%d)", rc);
            err = ESP_FAIL;
        }
    }
    mbedtls_platform_zeroize(ca.identity.private_key, sizeof(ca.identity.private_key));
    if (err != ESP_OK) return err;

    httpd_ssl_config_t cfg = HTTPD_SSL_CONFIG_DEFAULT();
    cfg.servercert = leaf.certificate;
    cfg.servercert_len = leaf.cert_length;
    cfg.prvtkey_pem = leaf.private_key;
    cfg.prvtkey_len = leaf.key_length;
    cfg.port_secure = PORTAL_PORT;
    cfg.httpd.max_open_sockets = 3;
    cfg.httpd.max_uri_handlers = 10;
    cfg.httpd.lru_purge_enable = true;
    cfg.httpd.stack_size = 20480;
    cfg.httpd.recv_wait_timeout = 3;
    cfg.httpd.send_wait_timeout = 3;
    err = httpd_ssl_start(&server, &cfg);
    mbedtls_platform_zeroize(leaf.private_key, sizeof(leaf.private_key));
    ESP_RETURN_ON_ERROR(err, TAG, "HTTPS");
    const httpd_uri_t handlers[] = {
        {.uri="/",.method=HTTP_GET,.handler=home}, {.uri="/login",.method=HTTP_POST,.handler=login},
        {.uri="/password",.method=HTTP_POST,.handler=change}, {.uri="/snapshot",.method=HTTP_GET,.handler=snapshot},
        {.uri="/pcm",.method=HTTP_GET,.handler=pcm},
        {.uri="/tune",.method=HTTP_POST,.handler=tune},
        {.uri="/controls",.method=HTTP_GET,.handler=controls},
        {.uri="/controls",.method=HTTP_POST,.handler=controls},
#if CONFIG_HTTPD_WS_SUPPORT && CONFIG_HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT
        {.uri="/stream",.method=HTTP_GET,.handler=stream_ws,.is_websocket=true,
         .supported_subprotocol="ksdr-v1",.ws_pre_handshake_cb=stream_auth},
#endif
    };
    for (unsigned i = 0; i < sizeof(handlers) / sizeof(handlers[0]); i++) {
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &handlers[i]), TAG, "Route");
    }
    server_ipv4 = address->addr;
    // HTTPS startup copies the leaf buffers, so reuse the certificate buffer for export.
    size_t pem_length;
    if (!mbedtls_pem_write_buffer("-----BEGIN CERTIFICATE-----\n", "-----END CERTIFICATE-----\n",
                                  ca.identity.certificate, ca.identity.cert_length, leaf.certificate,
                                  sizeof(leaf.certificate), &pem_length)) {
        ESP_LOGI(TAG, "Public portal CA for HTTPS at " IPSTR, IP2STR(address));
        printf("%s", (const char *)leaf.certificate);
    }
    atomic_store(&feed_enabled, true);
    return ESP_OK;
}
static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) xEventGroupSetBits(events, STA_IP);
    if (base != WIFI_EVENT) return;
    if (id == WIFI_EVENT_STA_START) xEventGroupSetBits(events, STA_STARTED);
    if (id == WIFI_EVENT_STA_STOP) xEventGroupSetBits(events, STA_STOPPED);
    if (id == WIFI_EVENT_AP_START) xEventGroupSetBits(events, AP_STARTED);
    if (id == WIFI_EVENT_AP_STOP) xEventGroupSetBits(events, AP_STOPPED);
    if (id == WIFI_EVENT_SCAN_DONE) {
        const wifi_event_sta_scan_done_t *event = data;
        atomic_store(&scan_count, event ? event->number : 0);
        atomic_store(&scan_status, event ? event->status : 1);
        xEventGroupSetBits(events, SCAN_DONE);
    }
    if (id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        atomic_store(&disconnect_reason, event ? event->reason : 0);
        xEventGroupSetBits(events, STA_LOST);
    }
}
static esp_err_t wifi_init_once(void)
{
    if (wifi_ready) return ESP_OK;
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    if (!sta) sta = esp_netif_create_default_wifi_sta();
    if (!ap) ap = esp_netif_create_default_wifi_ap();
    if (!sta || !ap) return ESP_ERR_NO_MEM;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = 0;
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "C5 Wi-Fi init");
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL);
    if (err == ESP_OK) {
        err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL);
        if (err != ESP_OK) esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event);
    }
    if (err != ESP_OK) { esp_wifi_deinit(); return err; }
    wifi_ready = true;
    return ESP_OK;
}
static esp_err_t start_radio(bool hotspot)
{
    EventBits_t ready = STA_STARTED | (hotspot ? AP_STARTED : 0);
    xEventGroupClearBits(events, ready);
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "C5 start request");
    radio_interfaces = ready;
    // The BSP's preceding STA_START handler obtains the MAC via Hosted RPC.
    // Do not issue a scan or connect while that handler is still running.
    EventBits_t bits = xEventGroupWaitBits(events, ready, pdTRUE, pdTRUE, pdMS_TO_TICKS(12000));
    return (bits & ready) == ready ? ESP_OK : ESP_ERR_TIMEOUT;
}

static esp_err_t stop_radio(void)
{
    rtl_tcp_network(0, 0);
    if (!radio_interfaces) return ESP_OK;
    EventBits_t stopped = STA_STOPPED | ((radio_interfaces & AP_STARTED) ? AP_STOPPED : 0);
    xEventGroupClearBits(events, stopped);
    ESP_RETURN_ON_ERROR(esp_wifi_stop(), TAG, "C5 stop request");
    radio_interfaces = 0;
    EventBits_t bits = xEventGroupWaitBits(events, stopped, pdTRUE, pdTRUE, pdMS_TO_TICKS(6000));
    return (bits & stopped) == stopped ? ESP_OK : ESP_ERR_TIMEOUT;
}

static bool try_station(const network_t *net, char *failure, size_t failure_size)
{
    wifi_config_t cfg = {0};
    memcpy(cfg.sta.ssid, net->ssid, strlen(net->ssid));
    memcpy(cfg.sta.password, net->pass, strlen(net->pass));
    cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    cfg.sta.threshold.authmode = net->pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    xEventGroupClearBits(events, STA_IP | STA_LOST);
    atomic_store(&disconnect_reason, 0);
    esp_err_t configured = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    mbedtls_platform_zeroize(&cfg, sizeof(cfg));
    if (configured == ESP_OK) configured = esp_wifi_connect();
    if (configured != ESP_OK) {
        if (failure) snprintf(failure, failure_size, "Join failed: %s", esp_err_to_name(configured));
        return false;
    }
    EventBits_t bit = xEventGroupWaitBits(events, STA_IP | STA_LOST | WAKE, pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
    if ((bit & STA_IP) && !(bit & (STA_LOST | WAKE))) return true;
    if (failure && !(bit & WAKE)) {
        unsigned reason = atomic_load(&disconnect_reason);
        if (reason) snprintf(failure, failure_size, "Join failed: Wi-Fi reason %u", reason);
        else snprintf(failure, failure_size, "Join timed out waiting for a LAN IP");
    }
    if (!(bit & STA_LOST) && esp_wifi_disconnect() == ESP_OK)
        xEventGroupWaitBits(events, STA_LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(1000));
    return false;
}

static portal_wifi_security_t security(wifi_auth_mode_t auth)
{
    switch (auth) {
        case WIFI_AUTH_OPEN: return PORTAL_WIFI_OPEN;
        case WIFI_AUTH_WPA2_PSK:
        case WIFI_AUTH_WPA_WPA2_PSK:
        case WIFI_AUTH_WPA3_PSK:
        case WIFI_AUTH_WPA2_WPA3_PSK: return PORTAL_WIFI_PERSONAL;
        default: return PORTAL_WIFI_UNSUPPORTED;
    }
}

static esp_err_t scan_networks(portal_scan_result_t *out, const networks_t *known, bool *visible,
                               const char **stage)
{
    // Use the C5 driver's default scan timings, as in the KSDIY reference app.
    wifi_scan_config_t config = {0};
    *stage = "scan start";
    xEventGroupClearBits(events, SCAN_DONE);
    esp_err_t err = esp_wifi_scan_start(&config, false);
    if (err != ESP_OK) return err;
    *stage = "scan completion";
    EventBits_t bits = xEventGroupWaitBits(events, SCAN_DONE, pdTRUE, pdFALSE, pdMS_TO_TICKS(25000));
    if (!(bits & SCAN_DONE)) {
        esp_wifi_scan_stop();
        return ESP_ERR_TIMEOUT;
    }
    if (atomic_load(&scan_status)) return ESP_FAIL;
    uint16_t count = atomic_load(&scan_count);
    if (!count) return ESP_OK;
    // Bound the scan response carried across the hosted RPC transport.
    if (count > KSDR_WIFI_SCAN_MAX) count = KSDR_WIFI_SCAN_MAX;
    *stage = "scan buffer";
    wifi_ap_record_t *records = calloc(count, sizeof(*records));
    if (!records) { esp_wifi_clear_ap_list(); return ESP_ERR_NO_MEM; }
    *stage = "scan results";
    err = esp_wifi_scan_get_ap_records(&count, records);
    
    for (unsigned i = 0; err == ESP_OK && i < count; i++) {
        const wifi_ap_record_t *r = &records[i];
        const char *ssid = (const char *)r->ssid;
        if (!ssid[0]) continue;
        portal_wifi_security_t auth = security(r->authmode);
        bool saved = false;
        for (unsigned j = 0; j < known->count; j++) {
            if (strcmp(known->entries[j].ssid, ssid)) continue;
            bool compatible = known->entries[j].pass[0] ? auth == PORTAL_WIFI_PERSONAL : auth == PORTAL_WIFI_OPEN;
            if (compatible && visible) visible[j] = true;
            saved |= compatible;
        }
        if (!out || out->count >= KSDR_WIFI_SCAN_MAX) continue;
        bool duplicate = false;
        for (unsigned j = 0; j < out->count; j++)
            duplicate |= out->points[j].security == auth && !strcmp(out->points[j].ssid, ssid);
        if (duplicate) continue;
        portal_access_point_t *point = &out->points[out->count++];
        snprintf(point->ssid, sizeof(point->ssid), "%s", ssid);
        point->rssi = r->rssi;
        point->security = auth;
        point->saved = saved;
    }
    free(records);
    return err;
}

static bool store_networks(const networks_t *list)
{
    return storage && nvs_set_blob(storage, "networks", list, sizeof(*list)) == ESP_OK &&
           nvs_commit(storage) == ESP_OK;
}

static bool remember_network(networks_t *list, const network_t *network)
{
    if (!profiles_dirty && list->count && !memcmp(&list->entries[0], network, sizeof(*network))) return true;
    unsigned index = 0;
    while (index < list->count && strcmp(list->entries[index].ssid, network->ssid)) index++;
    if (index == list->count && list->count < KSDR_WIFI_PROFILES_MAX) list->count++;
    if (index >= KSDR_WIFI_PROFILES_MAX) index = KSDR_WIFI_PROFILES_MAX - 1;
    memmove(list->entries + 1, list->entries, index * sizeof(*network));
    list->entries[0] = *network;
    bool saved = store_networks(list);
    profiles_dirty = !saved;
    xSemaphoreTake(mutex, portMAX_DELAY);
    profiles = *list;
    xSemaphoreGive(mutex);
    return saved;
}

static void run_scan(bool running, const networks_t *known)
{
    portal_scan_result_t result = {0};
    const char *stage = "C5 init";
    esp_err_t err = wifi_init_once();
    bool temporary = false;
    if (err == ESP_OK && !running) {
        stage = "station stop";
        err = stop_radio();
        if (err == ESP_OK) {
            stage = "station mode";
            err = esp_wifi_set_mode(WIFI_MODE_STA);
        }
        if (err == ESP_OK) {
            stage = "station start";
            err = start_radio(false);
            temporary = radio_interfaces != 0;
        }
    }
    if (err == ESP_OK) err = scan_networks(&result, known, NULL, &stage);
    if (temporary) stop_radio();
    result.state = err == ESP_OK ? WIFI_SCAN_READY : WIFI_SCAN_ERROR;
    if (err != ESP_OK) {
        snprintf(result.error, sizeof(result.error), "Wi-Fi %s failed: %s", stage, esp_err_to_name(err));
        ESP_LOGW(TAG, "%s", result.error);
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
    // If another scan was queued during this one, keep the busy indication.
    if (!(xEventGroupGetBits(events) & SCAN)) {
        result.generation = scan_result.generation + 1;
        scan_result = result;
    }
    xSemaphoreGive(mutex);
}

static esp_err_t start_ap(void)
{
    wifi_config_t cfg = {.ap={.ssid=KSDR_AP_SSID,.password=KSDR_AP_PASSWORD,.channel=6,
                              .authmode=WIFI_AUTH_WPA2_PSK,.max_connection=3}};
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "AP mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &cfg), TAG, "AP configuration");
    return start_radio(true);
}
static void stop_server(void)
{
    atomic_store(&feed_enabled, false);
    if (server) {
        httpd_ssl_stop(server);
        server = NULL;
    }
    token[0] = 0;
    server_ipv4 = 0;
}
static esp_err_t stop_portal(void)
{
    stop_server();
    return stop_radio();
}
static void portal_task(void *unused)
{
    EventBits_t action = xEventGroupWaitBits(events, NETWORK_EVENTS, pdFALSE, pdFALSE, portMAX_DELAY);
    bool running = false, local = false, hotspot = false;
    bool last_wifi = false, last_portal = false;
    for (;;) {
        xSemaphoreTake(mutex, portMAX_DELAY);
        EventBits_t mask = NETWORK_EVENTS | (local ? STA_LOST | STA_IP : 0);
        action |= xEventGroupClearBits(events, mask) & mask;
        bool wifi = wifi_enabled, serve = enabled;
        networks_t known = profiles;
        network_t request = {0};
        if (action & WAKE) {
            request = requested_network;
            mbedtls_platform_zeroize(&requested_network, sizeof(requested_network));
        }
        xSemaphoreGive(mutex);

        if (action & FORGET) {
            known = (networks_t){.version = NETWORK_SCHEMA};
            if (store_networks(&known)) {
                profiles_dirty = false;
                // Retire the former one-profile key so it cannot be restored.
                nvs_erase_key(storage, "station");
                nvs_commit(storage);
                xSemaphoreTake(mutex, portMAX_DELAY);
                profiles = known;
                xSemaphoreGive(mutex);
            } else {
                xSemaphoreTake(mutex, portMAX_DELAY);
                known = profiles;
                xSemaphoreGive(mutex);
                show("Could not erase saved Wi-Fi profiles");
                mbedtls_platform_zeroize(&request, sizeof(request));
                mbedtls_platform_zeroize(&known, sizeof(known));
                action = xEventGroupWaitBits(events, NETWORK_EVENTS | (local ? STA_LOST | STA_IP : 0),
                                            pdFALSE, pdFALSE, portMAX_DELAY);
                continue;
            }
            mbedtls_platform_zeroize(&request, sizeof(request));
        }

        if ((action & SCAN) && !(action & (WAKE | STA_LOST | FORGET))) {
            run_scan(running, &known);
            mbedtls_platform_zeroize(&known, sizeof(known));
            TickType_t wait = wifi && !local && !hotspot ? pdMS_TO_TICKS(30000) : portMAX_DELAY;
            action = xEventGroupWaitBits(events, NETWORK_EVENTS | (local ? STA_LOST | STA_IP : 0),
                                        pdFALSE, pdFALSE, wait);
            continue;
        }

        bool settings_changed = last_wifi != wifi || last_portal != serve;
        if (settings_changed && storage) {
            uint8_t flags = (wifi ? 1 : 0) | (serve ? 2 : 0);
            if (nvs_set_u8(storage, "wifi_flags", flags) == ESP_OK) nvs_commit(storage);
        }
        last_wifi = wifi;
        last_portal = serve;

        char join_failure[72] = {0};
        bool saved = true;
        esp_err_t err = ESP_OK;
        const char *stage = "C5 Wi-Fi init";
        bool keep_connection = local && wifi && !(action & (STA_LOST | FORGET)) && !request.ssid[0];
        if (!keep_connection) {
            stage = "Wi-Fi stop";
            err = stop_portal();
            running = local = hotspot = false;
            if (wifi && err == ESP_OK) {
                stage = "C5 Wi-Fi init";
                show("Looking for saved Wi-Fi networks...");
                err = wifi_init_once();
                if (err == ESP_OK) {
                    stage = "Station mode";
                    err = esp_wifi_set_mode(WIFI_MODE_STA);
                }
                if (err == ESP_OK) {
                    stage = "Station start";
                    err = start_radio(false);
                }
                running = err == ESP_OK;
                if (running && request.ssid[0]) {
                    show("Connecting to selected Wi-Fi...");
                    local = try_station(&request, join_failure, sizeof(join_failure));
                    if (local) saved = remember_network(&known, &request);
                }
                if (running && !local && known.count && !(xEventGroupGetBits(events) & WAKE)) {
                    bool visible[KSDR_WIFI_PROFILES_MAX] = {0};
                    const char *scan_stage;
                    esp_err_t scan_err = scan_networks(NULL, &known, visible, &scan_stage);
                    if (scan_err != ESP_OK) ESP_LOGW(TAG, "Saved networks: %s: %s", scan_stage, esp_err_to_name(scan_err));
                    for (unsigned pass = 0; pass < 2 && !local; ++pass) {
                        for (unsigned i = 0; i < known.count && !local && !(xEventGroupGetBits(events) & WAKE); ++i) {
                            const network_t *profile = &known.entries[i];
                            bool preferred = scan_err != ESP_OK || visible[i] || profile->hidden;
                            if (preferred != (pass == 0) || !strcmp(request.ssid, profile->ssid)) continue;
                            network_t candidate = *profile;
                            local = try_station(&candidate, NULL, 0);
                            if (local) saved = remember_network(&known, &candidate);
                            mbedtls_platform_zeroize(&candidate, sizeof(candidate));
                        }
                    }
                }
                if (running && !local && serve && !(xEventGroupGetBits(events) & WAKE)) {
                    stage = "Hotspot transition";
                    err = stop_radio();
                    if (err == ESP_OK) {
                        stage = "Hotspot start";
                        err = start_ap();
                    }
                    running = hotspot = err == ESP_OK;
                }
            }
        }
        mbedtls_platform_zeroize(&request, sizeof(request));

        if (!(xEventGroupGetBits(events) & WAKE)) {
            esp_netif_ip_info_t ip = {0};
            if (err == ESP_OK && (local || hotspot)) {
                stage = "Read portal IP";
                err = esp_netif_get_ip_info(local ? sta : ap, &ip);
                if (err == ESP_OK && !ip.ip.addr) err = ESP_ERR_INVALID_STATE;
            }
            rtl_tcp_network(err == ESP_OK ? ip.ip.addr : 0, ip.netmask.addr);
            if (server && (!serve || err != ESP_OK || server_ipv4 != ip.ip.addr)) stop_server();
            if (err == ESP_OK && serve && ip.ip.addr && !server) {
                stage = "HTTPS portal start";
                err = start_server(&ip.ip);
                if (err != ESP_OK && server) stop_server();
            }
            if (err != ESP_OK) {
                char message[128];
                snprintf(message, sizeof(message), "%s failed: %s", stage, esp_err_to_name(err));
                show(message);
            } else if (ip.ip.addr) {
                    char status[128];
                    snprintf(status, sizeof(status), "%s%s  |  %s" IPSTR,
                             join_failure[0] ? join_failure : !saved ? "Profile save failed. " : "",
                             local ? (join_failure[0] ? " | LAN" : "LAN") :
                                     (join_failure[0] ? " | " KSDR_AP_SSID : KSDR_AP_SSID),
                             server ? "https://" : "Portal off  |  ", IP2STR(&ip.ip));
                    show(status);
            } else if (wifi) show(join_failure[0] ? join_failure : "No saved Wi-Fi in range");
            else show("Wi-Fi and portal off");
        }

        if (action & SCAN) run_scan(running, &known);
        mbedtls_platform_zeroize(&known, sizeof(known));
        // Retry known networks while disconnected in station-only mode.
        TickType_t wait = wifi && !local && !hotspot ? pdMS_TO_TICKS(30000) : portMAX_DELAY;
        action = xEventGroupWaitBits(events, NETWORK_EVENTS | (local ? STA_LOST | STA_IP : 0),
                                     pdFALSE, pdFALSE, wait);
    }
}
void portal_init(void)
{
    mutex = xSemaphoreCreateMutex();
    pcm_lock = xSemaphoreCreateMutex();
    events = xEventGroupCreate();
    if (!mutex || !pcm_lock || !events) { events = NULL; return; }
    if (nvs_open("ksdr_web", NVS_READWRITE, &storage) == ESP_OK) {
        size_t n = sizeof(profiles);
        esp_err_t err = nvs_get_blob(storage, "networks", &profiles, &n);
        if (err != ESP_OK || n != sizeof(profiles) || profiles.version != NETWORK_SCHEMA ||
            profiles.count > KSDR_WIFI_PROFILES_MAX) {
            profiles = (networks_t){.version = NETWORK_SCHEMA};
            if (err == ESP_ERR_NVS_NOT_FOUND) {
                struct { char ssid[33], pass[65]; } legacy = {0};
                n = sizeof(legacy);
                if (nvs_get_blob(storage, "station", &legacy, &n) == ESP_OK && n == sizeof(legacy)) {
                    legacy.ssid[32] = 0;
                    legacy.pass[64] = 0;
                    if (legacy.ssid[0] && valid_password(legacy.pass)) {
                        memcpy(profiles.entries[0].ssid, legacy.ssid, sizeof(legacy.ssid));
                        memcpy(profiles.entries[0].pass, legacy.pass, sizeof(legacy.pass));
                        profiles.entries[0].hidden = 1;
                        profiles.count = 1;
                        profiles_dirty = true;
                    }
                }
                mbedtls_platform_zeroize(&legacy, sizeof(legacy));
            }
        }
        for (unsigned i = 0; i < profiles.count; i++) {
            profiles.entries[i].ssid[32] = 0;
            profiles.entries[i].pass[64] = 0;
        }
        uint8_t flags = profiles.count ? 1 : 0;
        nvs_get_u8(storage, "wifi_flags", &flags);
        enabled = (flags & 2) != 0;
        wifi_enabled = enabled || (flags & 1);
        n = sizeof(secret);
        first_login = nvs_get_blob(storage, "admin", &secret, &n) != ESP_OK || n != sizeof(secret);
    }
    if (xTaskCreate(portal_task, "ksdr_portal", 7680, NULL, 4, NULL) != pdPASS) events = NULL;
    else if (wifi_enabled) xEventGroupSetBits(events, WAKE);
}
