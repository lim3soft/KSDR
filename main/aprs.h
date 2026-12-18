#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t count;
    char source[10], destination[10], text[150];
} aprs_packet_t;

#define APRS_FRAME_MAX 330
typedef struct {
    uint8_t frame[APRS_FRAME_MAX];
    unsigned len, bit, ones, raw_count, phase, samples;
    uint16_t raw;
    bool in_frame, tone_valid, tone, previous, symbol_valid;
    float low_i, low_q, high_i, high_q;
    int sum;
    unsigned decimation;
} aprs_decoder_t;

bool aprs_ax25_frame(const uint8_t *frame, size_t len, aprs_packet_t *out);
bool aprs_receive(aprs_decoder_t *d, const int16_t *pcm, size_t count, aprs_packet_t *out);
