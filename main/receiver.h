#pragma once

#include "dsp.h"
#include "digital.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdio.h>

#define KSDR_MIN_HZ 500000u
#define KSDR_MAX_HZ 1766000000u
#define KSDR_GAIN_AUTO (-1)

typedef struct {
    uint32_t frequency, rate, bandwidth, step;
    uint16_t fft;
    uint8_t mode, volume, window, portrait;
    int16_t squelch, gain, ppm;
} receiver_settings_t;

typedef struct {
    bool connected, rsp1, v4l, streaming, simulation, replay, audio_ready;
    unsigned effective_sps, usb_errors, overruns, starved_blocks, short_transfers;
    unsigned output_peak, reconnects, uptime_ms, audio_starves, audio_drops, audio_errors;
    uint64_t dropped_pairs, received_bytes;
    uint16_t vid, pid;
    uint8_t rtl_tuner, rtl_gain_count;
    bool high_speed, paused;
    bool usb_host_ready;
    unsigned usb_bus_devices, usb_rtl_candidates;
    float signal_db, noise_db;
    uint32_t applied_frequency;
    char product[48], profile[28], message[96];
} receiver_status_t;

esp_err_t receiver_init(bool audio_ready);
void receiver_get(receiver_settings_t *settings, receiver_status_t *status);
bool receiver_select_analog(const receiver_settings_t *s);
bool receiver_set(const receiver_settings_t *settings);
bool receiver_tune(int64_t hz);
bool receiver_set_filter(unsigned mode, unsigned bandwidth);
void receiver_rtl_command(uint8_t command, uint32_t value);
void receiver_simulate(bool enabled);
void receiver_retry(void);
bool receiver_rsp_legacy(void);
void receiver_rsp_select(bool legacy);
void receiver_set_paused(bool paused);
void receiver_save_settings(void);
bool receiver_save_memory(void);
bool receiver_recall_memory(void);
#define KSDR_CHANNEL_MAX 48
#define KSDR_CHANNEL_NAME 33
typedef struct {
    uint32_t frequency, bandwidth, step;
    int16_t squelch, gain;
    uint8_t mode, decoder, slot, favourite;
    char name[KSDR_CHANNEL_NAME];
} receiver_channel_t;
bool receiver_channels_export(FILE *file);
bool receiver_channels_import(FILE *file, unsigned *added);
unsigned receiver_channel_count(void);
bool receiver_channel_get(unsigned index, receiver_channel_t *channel);
bool receiver_channel_write(unsigned index, const receiver_channel_t *channel);
bool receiver_channel_delete(unsigned index);
bool receiver_channel_apply(const receiver_channel_t *channel);
unsigned receiver_spectrum(float *dst, unsigned capacity, uint32_t *sequence,
                           uint32_t *center, uint32_t *rate);
esp_err_t board_audio_start(void);
esp_err_t board_usb_power(bool enabled);
esp_err_t board_power_key_init(void);
bool board_power_key_pressed(void);
void ui_start(void);
