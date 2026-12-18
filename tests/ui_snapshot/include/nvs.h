#pragma once
#include <stdint.h>
#include "esp_err.h"
#define NVS_READWRITE 0
typedef int nvs_handle_t;
esp_err_t nvs_open(const char *key, int mode, nvs_handle_t *handle);
esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value);
esp_err_t nvs_commit(nvs_handle_t handle);
void nvs_close(nvs_handle_t handle);
