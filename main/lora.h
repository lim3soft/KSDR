#pragma once
#include "dsp.h"
#include <stdbool.h>

#define LORA_MAX_SYMBOL 4096
#define LORA_SCAN_CHANNELS 8
#define LORA_MIN_SF 7
#define LORA_MAX_SF 12

typedef enum { LORA_OFF, LORA_MONITOR, LORA_SWEEP } lora_mode_t;
typedef struct {
    lora_mode_t mode;
    uint32_t start_hz, channel_hz, last_hit_hz, hits;
    unsigned bandwidth, sf, channel;
    bool probing, simulation, keys_loaded, inverted, continuous;
    uint32_t packets, decrypt_epoch;
    char packet_info[99], payload_hex[112], plain_text[128];
} lora_status_t;

typedef struct {
    complex_sample_t work[LORA_MAX_SYMBOL], reference[LORA_MAX_SYMBOL], rotation[LORA_MAX_SYMBOL / 2];
    float previous_i, previous_q;
    unsigned used, phase, n, rate, bandwidth, previous, repeats;
    bool latched, decode_packets;
} lora_detector_t;

bool lora_detector_configure(lora_detector_t *d, unsigned sample_rate, unsigned bandwidth, unsigned sf);
unsigned lora_detector_feed(lora_detector_t *d, const uint8_t *bytes, size_t pairs);

// Receiver-owned monitor. Frequency and sample rate remain under the receiver task.
bool receiver_lora_start(lora_mode_t mode, unsigned bandwidth, unsigned sf, bool inverted, bool continuous);
bool receiver_lora_keys(const char *app, const char *network, const char *counter);
void receiver_lora_clear_keys(void);
void receiver_lora_stop(void);
void receiver_lora_status(lora_status_t *out);
