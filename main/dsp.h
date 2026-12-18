#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KSDR_AUDIO_RATE 48000
#define KSDR_FFT_MAX 4096
#define KSDR_PCM_BLOCK 480

typedef enum { WFM, NFM, AM, USB, LSB, CW, DSB, MODE_COUNT } radio_mode_t;
typedef enum { HANN, HAMMING, BLACKMAN, RECTANGULAR } window_t;
extern const char *const mode_names[MODE_COUNT];
extern const unsigned mode_bw[MODE_COUNT];

typedef struct {
    float i, q;
} complex_sample_t;

#define CHANNEL_TAPS 129
typedef struct {
    unsigned rate, decimation, count, intermediate, stages, phase, head, bandwidth, taps;
    radio_mode_t mode;
    bool raw_fm_discriminator;
    uint32_t integrator[4][2], delay[4][2];
    complex_sample_t history[2 * CHANNEL_TAPS], filter[CHANNEL_TAPS];
    float dc_i, dc_q, prev_i, prev_q, am_dc, audio_a, audio_b;
    float fm_dc, fm_dc_alpha, deemphasis, previous_audio, level, cw_i, cw_q, cw_cos, cw_sin, gain;
} radio_dsp_t;

void dsp_configure(radio_dsp_t *dsp, unsigned rate, radio_mode_t mode, unsigned bandwidth);
void dsp_configure_4fsk(radio_dsp_t *dsp, unsigned rate, unsigned bandwidth);
size_t dsp_receive(radio_dsp_t *dsp, const uint8_t *iq, size_t pairs, int16_t *pcm, int squelch);
void dsp_window(float *window, unsigned n, window_t type);
void dsp_spectrum(complex_sample_t *work, const float *window, const uint8_t *iq,
                  float *db, unsigned n);
