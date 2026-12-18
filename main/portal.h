#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define KSDR_AP_SSID "BSVV-SDR"
#define KSDR_AP_PASSWORD "bsvvsdr123"
#define KSDR_WIFI_SCAN_MAX 20
#define KSDR_WIFI_PROFILES_MAX 6

typedef enum { WIFI_SCAN_IDLE, WIFI_SCAN_BUSY, WIFI_SCAN_READY, WIFI_SCAN_ERROR } portal_scan_state_t;
typedef enum { PORTAL_WIFI_OPEN, PORTAL_WIFI_PERSONAL, PORTAL_WIFI_UNSUPPORTED } portal_wifi_security_t;
typedef struct {
    char ssid[33];
    int8_t rssi;
    portal_wifi_security_t security;
    bool saved;
} portal_access_point_t;
typedef struct {
    portal_scan_state_t state;
    uint32_t generation;
    unsigned count;
    char error[72];
    portal_access_point_t points[KSDR_WIFI_SCAN_MAX];
} portal_scan_result_t;

void portal_init(void);
bool portal_enable(bool enabled);
void portal_allow_tuning(bool allow);
bool portal_tuning_allowed(void);
bool portal_wifi_off(void);
bool portal_join(const char *ssid, const char *password, bool hidden);
bool portal_rejoin(const char *ssid);
bool portal_forget_all(void);
bool portal_scan(void);
void portal_scan_result(portal_scan_result_t *result);
unsigned portal_saved(char ssids[KSDR_WIFI_PROFILES_MAX][33]);
void portal_status(char *out, size_t size);
void portal_feed_pcm(const int16_t *samples, size_t size);
