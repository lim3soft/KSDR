#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Two DMR bursts can be released together, each with three 20 ms frames at 48 kHz.
#define KSDR_DMR_PCM_CAPACITY (2 * 3 * 960)

typedef enum { DIGITAL_OFF, DIGITAL_APRS, DIGITAL_DMR, DIGITAL_NXDN48, DIGITAL_NXDN96,
               DIGITAL_YSF, DIGITAL_DSTAR, DIGITAL_P25, DIGITAL_COUNT } digital_mode_t;
typedef struct {
    digital_mode_t mode;
    bool live, synced;
    uint32_t updates, voice_samples;
    uint8_t dmr_voice_slots, dmr_privacy[2];
    char text[191];
} digital_status_t;

typedef enum { DMR_SLOT_AUTO, DMR_SLOT_1, DMR_SLOT_2, DMR_SLOT_COUNT } dmr_slot_t;
void digital_dmr_select_slot(dmr_slot_t slot);
dmr_slot_t digital_dmr_slot(void);
uint8_t digital_dmr_voice_slots(void);
void digital_dmr_privacy(uint8_t privacy[2]);
typedef struct {
    unsigned frames, mean_us, peak_us;
} dmr_codec_timing_t;
dmr_codec_timing_t digital_dmr_take_timing(void);

bool digital_decoder_reset(digital_mode_t mode);
void digital_decoder_feed(const int16_t *pcm, size_t count);
bool digital_decoder_synced(void);
bool digital_decoder_metadata(char *text, size_t size);
bool digital_voice_available(digital_mode_t mode);
size_t digital_decoder_audio(int16_t *out, size_t capacity);
bool receiver_digital_start(digital_mode_t mode);
void receiver_digital_stop(void);
void receiver_digital_status(digital_status_t *out);

#ifdef __cplusplus
}
#endif
