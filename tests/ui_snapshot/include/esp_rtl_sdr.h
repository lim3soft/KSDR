#pragma once
#include <stdint.h>
#include <stdbool.h>
#define ESP_RTL_SDR_FREQ_QUANT_HZ 1u
bool esp_rtl_sdr_normalize_frequency(uint32_t hz, uint32_t *actual);
