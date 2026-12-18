#include "receiver.h"
#include "analog_return.h"
#include "rtl_tcp.h"
#include "recorder.h"
#include "portal.h"
#include "lora.h"
#include "lorarx_core.h"
#include "lorawan.h"
#include "mbedtls/platform_util.h"
#include "aprs.h"
#include "digital.h"

#include "audio_setup.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include <inttypes.h>
#include "esp_rtl_sdr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include <math.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define IQ_BYTES 8192
#define SPEAKER_QUEUE_BLOCKS 30
#define DMR_PREFILL_BLOCKS 10
#define SETTINGS_VERSION 1

typedef struct {
    uint32_t version;
    receiver_settings_t value;
} stored_settings_t;

typedef struct {
    int16_t samples[KSDR_PCM_BLOCK];
    unsigned epoch;
    bool burst_audio;
} audio_block_t;

static SemaphoreHandle_t lock;
static QueueHandle_t audio_queue;
static StaticQueue_t audio_queue_control;
static nvs_handle_t storage;
static receiver_settings_t settings;
static receiver_status_t status;
static atomic_bool rsp_legacy;

bool receiver_rsp_legacy(void) { return atomic_load(&rsp_legacy); }

static bool simulation_requested, retry_requested, pause_requested;
static unsigned revision;
static atomic_uint audio_epoch, audio_volume, audio_starves, audio_errors;
static atomic_bool receiving_audio;
static float *spectrum, *fft_db, *window;
static complex_sample_t *fft_work;
static uint8_t iq[IQ_BYTES], fft_iq[2 * KSDR_FFT_MAX];
static int16_t pcm[KSDR_DMR_PCM_CAPACITY];
static atomic_uint speaker_samples, speaker_peak, output_peak;
static audio_block_t pending;
static unsigned pending_count;
static uint32_t sequence, spectrum_center, spectrum_rate;
static unsigned spectrum_size;
static radio_dsp_t dsp;

static lora_detector_t *lora_detector;
static lora_status_t lora_request, lora_status;
static unsigned lora_revision;
static lorawan_keys_t lora_keys;
static uint32_t lora_key_epoch;
static bool lora_phy_ready;
static digital_mode_t digital_request;
static digital_status_t digital_status;
static unsigned digital_revision;
static analog_return_t before_digital;

static void restore_analog_locked(void)
{
    if (digital_request != DIGITAL_OFF) {
        analog_restore(&settings, before_digital);
        ++revision;
    }
}

static receiver_settings_t persistent_settings(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    receiver_settings_t value = settings;
    if (digital_request != DIGITAL_OFF) analog_restore(&value, before_digital);
    xSemaphoreGive(lock);
    return value;
}
static aprs_decoder_t aprs_decoder;

bool receiver_digital_start(digital_mode_t mode)
{
    if (mode <= DIGITAL_OFF || mode >= DIGITAL_COUNT) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ready = !rtl_tcp_connected() && (status.replay || (!pause_requested && (status.simulation || status.streaming)));
    if (ready) {
        lora_request.mode = lora_status.mode = LORA_OFF;
        lora_status.probing = false;
        ++lora_revision;
        if (digital_request == DIGITAL_OFF) before_digital = analog_capture(&settings);
        const bool nxdn = mode == DIGITAL_NXDN48 || mode == DIGITAL_NXDN96;
        const unsigned bandwidth = mode == DIGITAL_NXDN48 ? 6250 : mode_bw[NFM];
        if (settings.mode != NFM || (nxdn ? settings.bandwidth != bandwidth : settings.bandwidth < bandwidth)) {
            settings.mode = NFM;
            settings.bandwidth = bandwidth;
            ++revision;
        }
        digital_request = mode;
        digital_status = (digital_status_t){.mode = mode};
        ++digital_revision;
    }
    xSemaphoreGive(lock);
    return ready;
}

void receiver_digital_stop(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    restore_analog_locked();
    digital_request = digital_status.mode = DIGITAL_OFF;
    digital_status.live = false;
    ++digital_revision;
    xSemaphoreGive(lock);
}

void receiver_digital_status(digital_status_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = digital_status;
    xSemaphoreGive(lock);
}

static void publish_digital(const digital_status_t *state, unsigned rev)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (rev == digital_revision) digital_status = *state;
    xSemaphoreGive(lock);
}

bool receiver_lora_start(lora_mode_t mode, unsigned bandwidth, unsigned sf, bool inverted, bool continuous)
{
    if (!lora_detector || !lora_phy_ready || (mode != LORA_MONITOR && mode != LORA_SWEEP) ||
        (bandwidth != 125000 && bandwidth != 250000 && bandwidth != 500000) ||
        sf < LORA_MIN_SF || sf > LORA_MAX_SF) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ready = !pause_requested && (status.simulation || status.streaming) && settings.rate >= bandwidth;
    if (ready && mode == LORA_SWEEP &&
        (uint64_t)settings.frequency + (LORA_SCAN_CHANNELS - 1) * bandwidth > KSDR_MAX_HZ) ready = false;
    if (ready) {
        restore_analog_locked();
        digital_request = digital_status.mode = DIGITAL_OFF;
        digital_status.live = false;
        ++digital_revision;
        lora_request = (lora_status_t){.mode = mode, .bandwidth = bandwidth, .sf = sf,
                                     .start_hz = settings.frequency, .channel_hz = settings.frequency,
                                     .simulation = status.simulation, .inverted = inverted, .continuous = continuous};
        lora_status = lora_request;
        ++lora_revision;
    }
    xSemaphoreGive(lock);
    return ready;
}

bool receiver_lora_keys(const char *app, const char *network, const char *counter)
{
    lorawan_keys_t keys = {0};
    if (!lorawan_configure(&keys, app, network, counter)) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    lora_keys = keys;
    ++lora_key_epoch;
    xSemaphoreGive(lock);
    mbedtls_platform_zeroize(&keys, sizeof(keys));
    return true;
}

void receiver_lora_clear_keys(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    mbedtls_platform_zeroize(&lora_keys, sizeof(lora_keys));
    ++lora_key_epoch;
    mbedtls_platform_zeroize(lora_status.plain_text, sizeof(lora_status.plain_text));
    xSemaphoreGive(lock);
}

static void lora_packet_info(lora_status_t *state, const lorarx_packet_t *packet)
{
    lorawan_keys_t keys;
    xSemaphoreTake(lock, portMAX_DELAY);
    keys = lora_keys;
    state->decrypt_epoch = lora_key_epoch;
    xSemaphoreGive(lock);

    lorawan_payload_t plain;
    bool opened = packet->sync_word == 0x34 &&
                  lorawan_open(packet->bytes, packet->length, &keys, &plain);
    state->keys_loaded = keys.configured;
    mbedtls_platform_zeroize(&keys, sizeof(keys));
    if (!packet->has_crc && !opened) return;

    state->packets++;
    state->last_hit_hz = state->channel_hz;
    snprintf(state->packet_info, sizeof(state->packet_info), "Packet %u | %u bytes | sync %02X | %s",
             (unsigned)state->packets, packet->length, packet->sync_word,
             opened ? "MIC OK" : "CRC OK");
    unsigned count = packet->length < 36 ? packet->length : 36;
    for (unsigned i = 0; i < count; i++)
        snprintf(state->payload_hex + 3*i, sizeof(state->payload_hex) - 3*i, "%02X ", packet->bytes[i]);
    state->plain_text[0] = 0;
    if (opened) {
        int header = snprintf(state->plain_text, sizeof(state->plain_text), "LoRaWAN %08" PRIX32 " port %u: ",
                              plain.devaddr, plain.port);
        if (header > 0) {
            size_t text_size = sizeof(state->plain_text) - (size_t)header - 1;
            if (text_size > plain.length) text_size = plain.length;
            bool ascii = true;
            for (size_t i = 0; i < plain.length; i++) ascii &= plain.bytes[i] >= 32 && plain.bytes[i] < 127;
            if (ascii) {
                memcpy(state->plain_text + header, plain.bytes, text_size);
                state->plain_text[(size_t)header + text_size] = 0;
            } else {
                size_t remaining = (sizeof(state->plain_text) - (size_t)header - 1) / 3;
                if (remaining > plain.length) remaining = plain.length;
                for (size_t i = 0; i < remaining; i++)
                    snprintf(state->plain_text + header + 3*i, sizeof(state->plain_text) - (size_t)header - 3*i,
                             "%02X ", plain.bytes[i]);
            }
        }
        mbedtls_platform_zeroize(&plain, sizeof(plain));
    }
}

static void reset_lora_detector(const lora_status_t *state, unsigned rate)
{
    lora_detector_configure(lora_detector, rate, state->bandwidth, state->sf);
    lorarx_reset(state->sf, state->bandwidth, state->inverted);
    lora_detector->decode_packets = true;
}

void receiver_lora_stop(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    lora_request.mode = lora_status.mode = LORA_OFF;
    lora_status.probing = false;
    ++lora_revision;
    xSemaphoreGive(lock);
}

void receiver_lora_status(lora_status_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = lora_status;
    out->keys_loaded = lora_keys.configured;
    if (!out->keys_loaded || out->decrypt_epoch != lora_key_epoch) out->plain_text[0] = 0;
    xSemaphoreGive(lock);
}

static void publish_lora(const lora_status_t *state, unsigned revision)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (revision == lora_revision) lora_status = *state;
    xSemaphoreGive(lock);
}

static void simulated_lora(uint8_t *out, unsigned pairs, unsigned rate, const lora_status_t *lora)
{
    static float pos;
    static uint32_t rng = 0x12345;
    float n = 1u << lora->sf;
    float step = (float)lora->bandwidth / rate;
    bool beacon = lora->mode == LORA_MONITOR || lora->channel == 2;
    for (unsigned i = 0; i < pairs; i++) {
        rng = rng * 1664525u + 1013904223u;
        float a = 3.141592654f * pos * (pos / n - 1);
        out[2*i] = 128 + (int)(rng >> 29) - 4 + (beacon ? (int)(55 * cosf(a)) : 0);
        out[2*i+1] = 128 + (int)((rng >> 25) & 7) - 4 + (beacon ? (int)(55 * sinf(a)) : 0);
        pos += step;
        if (pos >= n) pos = fmodf(pos, n);
    }
}

static bool valid(const receiver_settings_t *s)
{
    return s->frequency >= KSDR_MIN_HZ && s->frequency <= KSDR_MAX_HZ &&
           (s->rate == 256000 || s->rate == 960000 || s->rate == 1024000 || s->rate == 1536000 ||
            s->rate == 2048000 || s->rate == 2400000) &&
           esp_rtl_sdr_is_rate_supported(s->rate) &&
           (s->fft == 512 || s->fft == 1024 || s->fft == 2048 || s->fft == 4096) &&
           s->mode < MODE_COUNT && s->bandwidth >= 250 && s->bandwidth <= 200000 &&
           s->step >= 100 && s->step <= 1000000 && s->volume <= 100 && s->window <= RECTANGULAR &&
           s->portrait <= 1 && s->squelch >= -100 && s->squelch <= -10 &&
           s->gain >= KSDR_GAIN_AUTO && s->gain <= 496 && s->ppm >= -100 && s->ppm <= 100;
}

typedef struct {
    uint32_t version, count;
    receiver_channel_t items[KSDR_CHANNEL_MAX];
} channel_store_t;

static channel_store_t channels = {.version = 1};
static channel_store_t channel_pending;

static bool channel_valid(const receiver_channel_t *c)
{
    const size_t len = strnlen(c->name, sizeof(c->name));
    return len && len < sizeof(c->name) && !strpbrk(c->name, "\r\n") &&
           c->frequency >= KSDR_MIN_HZ && c->frequency <= KSDR_MAX_HZ &&
           c->mode < MODE_COUNT && c->decoder < DIGITAL_COUNT &&
           (c->decoder == DIGITAL_OFF || c->mode == NFM) &&
           c->slot < DMR_SLOT_COUNT && c->favourite <= 1 &&
           c->bandwidth >= 250 && c->bandwidth <= 200000 &&
           c->step >= 100 && c->step <= 1000000 &&
           c->gain >= KSDR_GAIN_AUTO && c->gain <= 496 && c->squelch >= -100 && c->squelch <= -10;
}

static bool commit_channels(void)
{
    if (!storage || nvs_set_blob(storage, "channels_v1", &channel_pending, sizeof(channel_pending)) != ESP_OK ||
        nvs_commit(storage) != ESP_OK) return false;
    channels = channel_pending;
    return true;
}

unsigned receiver_channel_count(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    unsigned count = channels.count;
    xSemaphoreGive(lock);
    return count;
}

bool receiver_channel_get(unsigned index, receiver_channel_t *channel)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool found = index < channels.count;
    if (found) *channel = channels.items[index];
    xSemaphoreGive(lock);
    return found;
}

bool receiver_channel_write(unsigned index, const receiver_channel_t *channel)
{
    if (!channel_valid(channel)) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ok = index <= channels.count && index < KSDR_CHANNEL_MAX;
    if (ok) {
        channel_pending = channels;
        channel_pending.items[index] = *channel;
        if (index == channel_pending.count) ++channel_pending.count;
        ok = commit_channels();
    }
    xSemaphoreGive(lock);
    return ok;
}

bool receiver_channel_delete(unsigned index)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ok = index < channels.count;
    if (ok) {
        channel_pending = channels;
        --channel_pending.count;
        memmove(channel_pending.items + index, channel_pending.items + index + 1,
                (channel_pending.count - index) * sizeof(receiver_channel_t));
        memset(channel_pending.items + channel_pending.count, 0, sizeof(receiver_channel_t));
        ok = commit_channels();
    }
    xSemaphoreGive(lock);
    return ok;
}

static const char csv_header[] = "hz,mode,decoder,bandwidth,step,gain,squelch,slot,favourite,name";

bool receiver_channels_export(FILE *file)
{
    channel_store_t *snapshot = malloc(sizeof(*snapshot));
    if (!snapshot) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    *snapshot = channels;
    xSemaphoreGive(lock);

    bool ok = fprintf(file, "%s\n", csv_header) >= 0;
    for (unsigned i = 0; ok && i < snapshot->count; ++i) {
        const receiver_channel_t *c = &snapshot->items[i];
        ok = fprintf(file, "%lu,%u,%u,%lu,%lu,%d,%d,%u,%u,\"",
                     (unsigned long)c->frequency, c->mode, c->decoder,
                     (unsigned long)c->bandwidth, (unsigned long)c->step,
                     c->gain, c->squelch, c->slot, c->favourite) >= 0;
        for (const char *ch = c->name; ok && *ch; ++ch) {
            if (*ch == '"') ok = fputc('"', file) != EOF;
            if (ok) ok = fputc(*ch, file) != EOF;
        }
        if (ok) ok = fputs("\"\n", file) != EOF;
    }
    free(snapshot);
    return ok;
}

static bool parse_channel(char *line, receiver_channel_t *channel)
{
    long fields[9];
    char *next;
    for (unsigned i = 0; i < 9; ++i) {
        errno = 0;
        fields[i] = strtol(line, &next, 10);
        if (errno || line == next || *next != ',') return false;
        line = next + 1;
    }
    if (fields[0] < KSDR_MIN_HZ || fields[0] > KSDR_MAX_HZ ||
        fields[1] < 0 || fields[1] >= MODE_COUNT || fields[2] < 0 || fields[2] >= DIGITAL_COUNT ||
        fields[3] < 250 || fields[3] > 200000 || fields[4] < 100 || fields[4] > 1000000 ||
        fields[5] < KSDR_GAIN_AUTO || fields[5] > 496 || fields[6] < -100 || fields[6] > -10 ||
        fields[7] < 0 || fields[7] >= DMR_SLOT_COUNT || fields[8] < 0 || fields[8] > 1 ||
        *line++ != '"') return false;
    *channel = (receiver_channel_t){
        .frequency = fields[0], .mode = fields[1], .decoder = fields[2], .bandwidth = fields[3],
        .step = fields[4], .gain = fields[5], .squelch = fields[6], .slot = fields[7], .favourite = fields[8]
    };
    unsigned len = 0;
    while (*line) {
        char ch = *line++;
        if (ch == '"') {
            if (*line != '"') return !*line && channel_valid(channel);
            ++line;
        }
        if ((unsigned char)ch < 32 || len == sizeof(channel->name) - 1) return false;
        channel->name[len++] = ch;
    }
    return false;
}

bool receiver_channels_import(FILE *file, unsigned *added)
{
    char line[160];
    if (!fgets(line, sizeof(line), file)) return false;
    line[strcspn(line, "\r\n")] = 0;
    if (strcmp(line, csv_header)) return false;
    receiver_channel_t *import = calloc(KSDR_CHANNEL_MAX, sizeof(*import));
    if (!import) return false;
    unsigned count = 0;
    bool ok = true;
    while (fgets(line, sizeof(line), file)) {
        if (!strchr(line, '\n') && !feof(file)) { ok = false; break; }
        line[strcspn(line, "\r\n")] = 0;
        if (!*line) continue;
        if (count == KSDR_CHANNEL_MAX || !parse_channel(line, &import[count])) { ok = false; break; }
        ++count;
    }
    if (ok && !ferror(file) && count) {
        xSemaphoreTake(lock, portMAX_DELAY);
        ok = count <= KSDR_CHANNEL_MAX - channels.count;
        if (ok) {
            channel_pending = channels;
            memcpy(channel_pending.items + channels.count, import, count * sizeof(*import));
            channel_pending.count += count;
            ok = commit_channels();
        }
        xSemaphoreGive(lock);
    } else ok = false;
    free(import);
    *added = ok ? count : 0;
    return ok;
}

static bool load(const char *key, receiver_settings_t *value)
{
    stored_settings_t saved;
    size_t size = sizeof(saved);
    if (!storage || nvs_get_blob(storage, key, &saved, &size) != ESP_OK ||
        size != sizeof(saved) || saved.version != SETTINGS_VERSION || !valid(&saved.value)) return false;
    *value = saved.value;
    return true;
}

static bool save(const char *key, const receiver_settings_t *value)
{
    stored_settings_t saved = {.version = SETTINGS_VERSION, .value = *value};
    return storage && nvs_set_blob(storage, key, &saved, sizeof(saved)) == ESP_OK &&
           nvs_commit(storage) == ESP_OK;
}

void receiver_get(receiver_settings_t *s, receiver_status_t *d)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (s) *s = settings;
    if (d) *d = status;
    xSemaphoreGive(lock);
    if (d) {
        d->output_peak = atomic_load(&output_peak);
        d->audio_starves = atomic_load(&audio_starves);
        d->audio_errors = atomic_load(&audio_errors);
    }
}

static void apply_settings_locked(const receiver_settings_t *s)
{
    if (s->frequency != settings.frequency || s->rate != settings.rate) {
        if (lora_request.mode != LORA_OFF) {
            lora_request.mode = lora_status.mode = LORA_OFF;
            lora_status.probing = false;
            ++lora_revision;
        }
    }
    if (s->mode != NFM && digital_request != DIGITAL_OFF) {
        digital_request = digital_status.mode = DIGITAL_OFF;
        digital_status.live = false;
        ++digital_revision;
    }
    settings = *s;
    ++revision;
    atomic_store(&audio_volume, s->volume);
}

bool receiver_channel_apply(const receiver_channel_t *channel)
{
    uint32_t frequency;
    if (!channel_valid(channel) ||
        !esp_rtl_sdr_normalize_frequency(channel->frequency, &frequency)) return false;

    xSemaphoreTake(lock, portMAX_DELAY);
    receiver_settings_t next = settings;
    next.frequency = frequency;
    next.bandwidth = channel->bandwidth;
    next.step = channel->step;
    next.mode = channel->mode;
    next.gain = channel->gain;
    next.squelch = channel->squelch;
    if (digital_request != channel->decoder) {
        if (digital_request == DIGITAL_OFF) before_digital = analog_capture(&settings);
        digital_request = channel->decoder;
        digital_status = (digital_status_t){.mode = digital_request};
        ++digital_revision;
    }
    if (channel->decoder == DIGITAL_DMR) digital_dmr_select_slot(channel->slot);
    if (lora_request.mode != LORA_OFF) {
        lora_request.mode = lora_status.mode = LORA_OFF;
        lora_status.probing = false;
        ++lora_revision;
    }
    apply_settings_locked(&next);
    xSemaphoreGive(lock);
    return true;
}

// Explicit analogue selection must reclaim audio even if the digital
// decoder already uses the requested NFM discriminator.
static void analog_locked(const receiver_settings_t *s)
{
    if (digital_request != DIGITAL_OFF) {
        digital_request = DIGITAL_OFF;
        digital_status = (digital_status_t){0};
        ++digital_revision;
    }
    if (lora_request.mode != LORA_OFF) {
        lora_request.mode = lora_status.mode = LORA_OFF;
        lora_status.probing = false;
        ++lora_revision;
    }
    apply_settings_locked(s);
}

bool receiver_select_analog(const receiver_settings_t *s)
{
    if (!valid(s)) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    analog_locked(s);
    xSemaphoreGive(lock);
    return true;
}

bool receiver_set(const receiver_settings_t *s)
{
    if (!valid(s)) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    apply_settings_locked(s);
    xSemaphoreGive(lock);
    return true;
}

void receiver_rtl_command(uint8_t command, uint32_t value)
{
    if (command == 1) {
        receiver_tune(value);
        return;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    receiver_settings_t next = settings;
    switch (command) {
        case 2: next.rate = value; break;
        case 3: next.gain = value ? (next.gain == KSDR_GAIN_AUTO ? 0 : next.gain) : KSDR_GAIN_AUTO; break;
        case 4: if (value <= 496) next.gain = value; break;
        case 5: if ((int32_t)value >= -100 && (int32_t)value <= 100) next.ppm = (int32_t)value; break;
        default: break;
    }
    if (valid(&next) && memcmp(&next, &settings, sizeof(next))) apply_settings_locked(&next);
    xSemaphoreGive(lock);
}

bool receiver_set_filter(unsigned mode, unsigned bandwidth)
{
    if (mode >= MODE_COUNT || bandwidth < 250 || bandwidth > 200000) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    receiver_settings_t next = settings;
    next.mode = mode;
    next.bandwidth = bandwidth;
    analog_locked(&next);
    xSemaphoreGive(lock);
    return true;
}

bool receiver_tune(int64_t hz)
{
    uint32_t actual;
    if (hz < KSDR_MIN_HZ || hz > KSDR_MAX_HZ ||
        !esp_rtl_sdr_normalize_frequency((uint32_t)hz, &actual)) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (settings.frequency != actual) {
        receiver_settings_t next = settings;
        next.frequency = actual;
        apply_settings_locked(&next);
    }
    xSemaphoreGive(lock);
    return true;
}

void receiver_simulate(bool enabled)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    simulation_requested = enabled;
    xSemaphoreGive(lock);
}

void receiver_set_paused(bool paused)
{
    if (paused) recorder_replay_stop();
    xSemaphoreTake(lock, portMAX_DELAY);
    pause_requested = paused;
    if (paused) {
        lora_request.mode = lora_status.mode = LORA_OFF;
        lora_status.probing = false;
        ++lora_revision;
        restore_analog_locked();
        digital_request = digital_status.mode = DIGITAL_OFF;
        digital_status.live = false;
        ++digital_revision;
    }
    xSemaphoreGive(lock);
}

void receiver_rsp_select(bool legacy)
{
    atomic_store(&rsp_legacy, legacy);
    if (storage && nvs_set_u8(storage,"rsp_route",legacy)==ESP_OK) nvs_commit(storage);
}

void receiver_retry(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    retry_requested = true;
    xSemaphoreGive(lock);
}

void receiver_save_settings(void)
{
    receiver_settings_t value = persistent_settings();
    if (!save("receiver", &value)) ESP_LOGW("ksdr", "Exit settings save failed");
}

bool receiver_save_memory(void)
{
    receiver_settings_t value;
    receiver_get(&value, NULL);
    return save("memory", &value);
}

bool receiver_recall_memory(void)
{
    receiver_settings_t current, saved;
    if (!load("memory", &saved)) return false;
    receiver_get(&current, NULL);
    current.frequency = saved.frequency;
    current.mode = saved.mode;
    current.bandwidth = saved.bandwidth;
    current.step = saved.step;
    current.gain = saved.gain;
    current.squelch = saved.squelch;
    return receiver_set(&current);
}

unsigned receiver_spectrum(float *dst, unsigned capacity, uint32_t *last,
                           uint32_t *center, uint32_t *rate)
{
    unsigned size = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (spectrum_size && spectrum_size <= capacity && sequence != *last) {
        size = spectrum_size;
        memcpy(dst, spectrum, size * sizeof(float));
        *last = sequence;
        *center = spectrum_center;
        *rate = spectrum_rate;
    }
    xSemaphoreGive(lock);
    return size;
}

static void speaker_task(void *arg)
{
    (void)arg;
    audio_block_t block;
    bool rebuffer = true;
    unsigned last_epoch = 0;
    for (;;) {
        if (xQueueReceive(audio_queue, &block, pdMS_TO_TICKS(12)) != pdTRUE) {
            atomic_store(&output_peak, 0);
            rebuffer = true;
            if (atomic_exchange(&receiving_audio, false)) atomic_fetch_add(&audio_starves, 1);
            continue;
        }
        if (block.epoch != atomic_load(&audio_epoch)) continue;
        if (block.burst_audio && (rebuffer || last_epoch != block.epoch) &&
            uxQueueMessagesWaiting(audio_queue) < DMR_PREFILL_BLOCKS - 1) {
            // Let the first TDMA burst accumulate before starting the speaker.
            vTaskDelay(pdMS_TO_TICKS(100));
            if (block.epoch != atomic_load(&audio_epoch)) continue;
        }
        rebuffer = false;
        last_epoch = block.epoch;
        int volume = atomic_load(&audio_volume);
        unsigned peak = 0;
        for (unsigned i = 0; i < KSDR_PCM_BLOCK; i++) {
            block.samples[i] = block.samples[i] * volume / 100;
            unsigned level = abs((int)block.samples[i]);
            if (level > peak) peak = level;
        }
        size_t written = 0;
        if (i2s_channel_write(tx_handle_, block.samples, sizeof(block.samples), &written, 30) != ESP_OK ||
            written != sizeof(block.samples)) atomic_fetch_add(&audio_errors, 1);
        else {
            atomic_store(&output_peak, peak);
            atomic_fetch_add(&speaker_samples, KSDR_PCM_BLOCK);
            unsigned previous = atomic_load(&speaker_peak);
            while (peak > previous && !atomic_compare_exchange_weak(&speaker_peak, &previous, peak)) {}
        }
    }
}

static void clear_pipeline(void)
{
    recorder_stop();
    atomic_store(&receiving_audio, false);
    atomic_fetch_add(&audio_epoch, 1);
    pending_count = 0;
    if (audio_queue) xQueueReset(audio_queue);
    xSemaphoreTake(lock, portMAX_DELAY);
    spectrum_size = 0;
    xSemaphoreGive(lock);
}

static void announce(receiver_status_t *d, const char *message, esp_err_t error)
{
    if (error == ESP_OK) snprintf(d->message, sizeof(d->message), "%s", message);
    else snprintf(d->message, sizeof(d->message), "%s (%s)", message, esp_rtl_sdr_err_to_name(error));
    ESP_LOGI("ksdr", "%s", d->message);
}

static void publish(const receiver_status_t *d)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    status = *d;
    xSemaphoreGive(lock);
}

static void simulated_iq(uint8_t *out, unsigned pairs, unsigned rate)
{
    static float carrier, tone, side;
    static uint32_t rng = 1;
    const float tau = 6.28318530718f;
    for (unsigned i = 0; i < pairs; ++i) {
        tone += tau * 1000 / rate;
        if (tone > tau) tone -= tau;
        carrier += tau * 26000 * sinf(tone) / rate;
        if (carrier > tau) carrier -= tau;
        if (carrier < -tau) carrier += tau;
        side += tau * 180000 / rate;
        if (side > tau) side -= tau;
        rng = rng * 1664525u + 1013904223u;
        out[2 * i] = (uint8_t)(128 + 68 * cosf(carrier) + 17 * cosf(side) + (int)(rng >> 29) - 4);
        out[2 * i + 1] = (uint8_t)(128 + 68 * sinf(carrier) + 17 * sinf(side) + (int)((rng >> 24) & 7) - 4);
    }
}

static void capture_diagnostics(esp_rtl_sdr_handle_t radio, receiver_status_t *d)
{
    esp_rtl_sdr_device_info_t device = {0};
    esp_rtl_sdr_stream_stats_t stats = {.struct_size = sizeof(stats)};
    esp_rtl_sdr_get_device_info(radio, &device);
    size_t count = 0;
    d->usb_host_ready = esp_rtl_sdr_usb_device_count(&count) == ESP_OK;
    d->usb_bus_devices = d->usb_host_ready ? count : 0;
    count = 0;
    d->usb_rtl_candidates = esp_rtl_sdr_get_device_count(radio, &count) == ESP_OK ? count : 0;
    d->connected = device.present;
    const bool detected_only = !d->connected && esp_rtl_sdr_rsp1_info(radio, &device) == ESP_OK;
    d->rsp1 = detected_only || (device.vid == 0x1df7 && device.pid == 0x2500);
    d->vid = device.vid;
    d->pid = device.pid;
    d->high_speed = device.high_speed;
    snprintf(d->product, sizeof(d->product), "%s", device.product);
    const esp_rtl_sdr_profile_t profile = esp_rtl_sdr_get_profile(radio);
    const char *profile_name = esp_rtl_sdr_profile_to_name(profile);
    d->v4l = d->connected && profile == ESP_RTL_SDR_PROFILE_BLOG_V4L;
    if (detected_only) profile_name = "No bulk interface";
    if (!d->connected || d->rsp1) d->rtl_tuner = d->rtl_gain_count = 0;
    else if (!d->rtl_tuner || strcmp(d->profile, profile_name)) {
        size_t gains = 0;
        esp_rtl_sdr_get_tuner_gains(radio, NULL, 0, &gains);
        d->rtl_gain_count = gains;
        d->rtl_tuner = profile == ESP_RTL_SDR_PROFILE_BLOG_V4 ? 6 :
            profile != ESP_RTL_SDR_PROFILE_UNKNOWN ? 5 : 0;
    }
    snprintf(d->profile, sizeof(d->profile), "%s", profile_name);
    if (!d->connected) {
        d->effective_sps = d->uptime_ms = 0;
    } else if (esp_rtl_sdr_get_stream_stats(radio, &stats) == ESP_OK) {
        d->received_bytes = stats.bytes_received;
        d->effective_sps = stats.effective_sample_rate;
        d->usb_errors = stats.usb_transfer_errors;
        d->overruns = stats.buffer_overruns;
        d->starved_blocks = stats.slot_starve_blocks;
        d->short_transfers = stats.short_transfers;
        d->dropped_pairs = (stats.ring_overrun_bytes + stats.pull_lock_miss_bytes) / 2;
        d->uptime_ms = stats.stream_uptime_ms;
    }
}

static void queue_pcm(const int16_t *source, size_t count, receiver_status_t *d, bool burst_audio)
{
    if (!audio_queue) return;
    while (count) {
        unsigned room = KSDR_PCM_BLOCK - pending_count;
        unsigned use = count < room ? count : room;
        memcpy(pending.samples + pending_count, source, use * sizeof(*source));
        pending_count += use;
        source += use;
        count -= use;
        if (pending_count == KSDR_PCM_BLOCK) {
            pending.epoch = atomic_load(&audio_epoch);
            pending.burst_audio = burst_audio;
            if (xQueueSend(audio_queue, &pending, 0) != pdTRUE) d->audio_drops++;
            else atomic_store(&receiving_audio, true);
            pending_count = 0;
        }
    }
}

static void produce_spectrum(unsigned fft, unsigned bytes, const receiver_settings_t *s,
                             receiver_status_t *d, unsigned *fill, int64_t *next)
{
    int64_t now = esp_timer_get_time();
    if (now < *next) return;
    unsigned room = 2 * fft - *fill;
    unsigned copy = bytes < room ? bytes : room;
    memcpy(fft_iq + *fill, iq, copy);
    *fill += copy;
    if (*fill < 2 * fft) return;
    dsp_spectrum(fft_work, window, fft_iq, fft_db, fft);
    unsigned histogram[64] = {0};
    for (unsigned i = 0; i < fft; i++) {
        int bucket = (int)((fft_db[i] + 120) / 2);
        histogram[bucket < 0 ? 0 : bucket > 63 ? 63 : bucket]++;
    }
    unsigned bin = 0, cumulative = histogram[0];
    while (bin < 63 && cumulative < fft / 2) cumulative += histogram[++bin];
    d->noise_db = (int)bin * 2 - 120;
    xSemaphoreTake(lock, portMAX_DELAY);
    memcpy(spectrum, fft_db, fft * sizeof(float));
    spectrum_size = fft;
    spectrum_center = s->frequency;
    spectrum_rate = s->rate;
    ++sequence;
    xSemaphoreGive(lock);
    *fill = 0;
    // Slow rendering input before the PCM queue runs out of headroom.
    *next = now + (audio_queue && uxQueueMessagesWaiting(audio_queue) < 2 ? 140000 : 90000);
}

static void radio_task(void *arg)
{
    (void)arg;
    receiver_status_t d;
    receiver_get(NULL, &d);
    esp_rtl_sdr_handle_t radio = NULL;
    receiver_settings_t applied = {0};
    int64_t next_try = 0, next_diag = 0, next_fft = 0, next_sim = 0, dirty_at = 0;
    int64_t next_yield = 0, next_tune = 0, next_log = 0;
    unsigned seen_revision = 0, fill = 0;
    bool active_legacy = false;
    bool had_live = false, configured = false, tcp_was_active = false;
    unsigned timeouts = 0;
    int64_t last_iq_log = 0;
    uint32_t iq_pairs = 0;
    uint64_t dmr_work_us = 0, dmr_input_us = 0;
    unsigned dmr_over_budget = 0;
    unsigned lora_seen = 0, digital_seen = 0;
    digital_status_t digital = {0};
    aprs_packet_t packet = {0};
    bool decoder_ready = false;
    digital_mode_t configured_digital = DIGITAL_OFF;
    int64_t next_digital = 0, replay_end = 0;
    lora_status_t lora = {0};
    int64_t next_channel = 0, max_channel = 0, next_lora_status = 0;
    announce(&d, "Connect an SDR to USB-A", ESP_OK);
    for (;;) {
        int64_t now = esp_timer_get_time();
        if (now >= next_yield) {
            vTaskDelay(1);
            next_yield = now + 50000;
        }
        xSemaphoreTake(lock, portMAX_DELAY);
        receiver_settings_t s = settings;
        bool paused = pause_requested;
        bool sim = simulation_requested && !paused, retry = retry_requested;
        unsigned rev = revision;
        retry_requested = false;
        unsigned digital_rev = digital_revision;
        digital_mode_t digital_mode = digital_request;
        unsigned lora_rev = lora_revision;
        lora_status_t desired_lora = lora_request;
        xSemaphoreGive(lock);

        if (rev != seen_revision) {
            seen_revision = rev;
            dirty_at = now + 2000000;
        }
        if (dirty_at && now >= dirty_at) {
            receiver_settings_t value = persistent_settings();
            if (!save("receiver", &value)) ESP_LOGW("ksdr", "Settings save failed");
            dirty_at = 0;
        }
        recorder_replay_t replay;
        const bool playing = recorder_replay_info(&replay);
        if (playing) {
            paused = false;
            sim = false;
        }
        const bool offline = sim || playing;
        if (paused) {
            if (!d.paused) {
                if (radio && d.streaming && esp_rtl_sdr_stop(radio, 400) != ESP_OK &&
                    esp_rtl_sdr_get_state(radio) != ESP_RTL_SDR_STATE_IDLE) {
                    vTaskDelay(pdMS_TO_TICKS(40));
                    continue;
                }
                clear_pipeline();
                configured = d.streaming = d.simulation = d.replay = false;
                d.paused = true;
                d.effective_sps = d.applied_frequency = 0;
                announce(&d, "Receiver stopped", ESP_OK);
                publish(&d);
            }
            vTaskDelay(pdMS_TO_TICKS(35));
            continue;
        }
        if (d.paused) {
            d.paused = false;
            next_try = 0;
            announce(&d, "Resuming receiver", ESP_OK);
            publish(&d);
        }
        if (sim != d.simulation || playing != d.replay || (retry && !playing)) {
            if (radio) {
                esp_err_t err = esp_rtl_sdr_stop(radio, 400);
                if (err != ESP_OK && esp_rtl_sdr_get_state(radio) != ESP_RTL_SDR_STATE_IDLE) {
                    // Preserve the pending request while the driver drains its transfers.
                    xSemaphoreTake(lock, portMAX_DELAY);
                    retry_requested |= retry;
                    xSemaphoreGive(lock);
                    vTaskDelay(pdMS_TO_TICKS(100));
                    continue;
                }
            }
            clear_pipeline();
            if (retry && !offline) {
                if (esp_rtl_sdr_usb_safe_mode_active()) esp_rtl_sdr_usb_fault_guard_reset();
                esp_err_t power = board_usb_power(false);
                if (power == ESP_OK) {
                    vTaskDelay(pdMS_TO_TICKS(350));
                    power = board_usb_power(true);
                    vTaskDelay(pdMS_TO_TICKS(250));
                }
                if (power == ESP_OK) ESP_LOGI("ksdr_rx", "USB-A VBUS power cycled on GPIO20");
                else ESP_LOGE("ksdr_rx", "USB-A VBUS GPIO20: %s", esp_err_to_name(power));
            }
            configured = false;
            d.streaming = false;
            d.simulation = sim;
            d.replay = playing;
            replay_end = 0;
            d.connected = d.rsp1 = d.v4l = false;
            d.product[0] = d.profile[0] = 0;
            d.vid = d.pid = 0;
            d.usb_host_ready = false;
            d.usb_bus_devices = d.usb_rtl_candidates = 0;
            d.effective_sps = 0;
            d.uptime_ms = 0;
            d.applied_frequency = 0;
            next_try = 0;
            next_sim = now;
            next_tune = 0;
            if (playing) announce(&d, "SD recording playback", ESP_OK);
            else if (sim) announce(&d, "Simulation - generated I/Q", ESP_OK);
            else announce(&d, "Looking for RTL-SDR Blog V4", ESP_OK);
            publish(&d);
        }

        if (digital_rev != digital_seen) {
            digital_seen = digital_rev;
            digital = (digital_status_t){.mode = digital_mode};
            packet = (aprs_packet_t){0};
            memset(&aprs_decoder, 0, sizeof(aprs_decoder));
            decoder_ready = digital_decoder_reset(digital_mode);
            if (!decoder_ready) snprintf(digital.text, sizeof(digital.text), "Decoder memory unavailable");
            publish_digital(&digital, digital_seen);
            clear_pipeline();
            next_digital = 0;
        }
        if (lora_rev != lora_seen) {
            lora_seen = lora_rev;
            lora = desired_lora;
            next_channel = now + 650000;
            max_channel = now + 16000000;
            next_lora_status = 0;
            clear_pipeline();
            fill = 0;
            if (lora.mode != LORA_OFF)
                reset_lora_detector(&lora, s.rate);
        }
        if (!playing && !rtl_tcp_connected() && lora.mode == LORA_SWEEP && now >= next_channel && (sim || d.streaming) &&
            (lora.continuous || now >= max_channel || !lorarx_receiving())) {
            lora.channel = (lora.channel + 1) % LORA_SCAN_CHANNELS;
            lora.channel_hz = lora.start_hz + lora.channel * lora.bandwidth;
            next_channel = now + 650000;
            max_channel = now + 16000000;
            reset_lora_detector(&lora, s.rate);
        }
        if (!playing && !rtl_tcp_connected() && lora.mode != LORA_OFF) {
            s.frequency = lora.channel_hz;
            lora.probing = sim || d.streaming;
            lora.simulation = sim;
            if (!lora.probing) publish_lora(&lora, lora_seen);
        }

        if (playing && replay.kind == REC_IQ) {
            s.frequency = replay.hz;
            s.rate = replay.rate;
        }

        if (!offline && !radio && now >= next_try) {
            esp_rtl_sdr_config_t config;
            esp_rtl_sdr_config_default(&config);
            config.delivery_mode = ESP_RTL_SDR_DELIVERY_READ;
            // Keep DMA buffers in internal RAM while the pull ring can use PSRAM.
            config.transfer_bytes = IQ_BYTES;
            config.transfer_count = 4;
            config.pull_ring_bytes = 128 * 1024;
            config.usb_task_core_id = 0;
            esp_err_t err = board_usb_power(true);
            const char *stage = "USB-A VBUS enable failed";
            if (err == ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(120));
                stage = "USB host initialization failed";
                err = esp_rtl_sdr_install(&config, &radio);
            }
            if (err != ESP_OK) {
                if (err == ESP_RTL_SDR_ERR_USB_SAFE_MODE) stage = "USB recovery locked. Tap Retry USB";
                announce(&d, stage, err);
                next_try = err == ESP_RTL_SDR_ERR_USB_SAFE_MODE ? INT64_MAX : now + 3000000;
                publish(&d);
            }
        }
        if (!offline && radio && d.streaming &&
            esp_rtl_sdr_get_state(radio) != ESP_RTL_SDR_STATE_STREAMING) {
            d.streaming = false;
            d.applied_frequency = 0;
            configured = false;
            clear_pipeline();
            announce(&d, "USB stream stopped; waiting for device", esp_rtl_sdr_get_last_error(radio));
            publish(&d);
        }

        if (!offline && radio && !d.streaming && now >= next_try) {
            next_try = now + 1500000;
            capture_diagnostics(radio, &d);
            esp_rtl_sdr_state_t state = esp_rtl_sdr_get_state(radio);
            const esp_rtl_sdr_profile_t profile = esp_rtl_sdr_get_profile(radio);
            const bool supported = profile == ESP_RTL_SDR_PROFILE_BLOG_V4 ||
                                   profile == ESP_RTL_SDR_PROFILE_BLOG_V4L || profile == ESP_RTL_SDR_PROFILE_RSP1;
            if (state == ESP_RTL_SDR_STATE_FAULT || state == ESP_RTL_SDR_STATE_STOPPING) {
                esp_rtl_sdr_stop(radio, 400);
                esp_rtl_sdr_reset(radio);
            } else if (d.connected && supported) {
                if (d.rsp1) {
                    active_legacy = receiver_rsp_legacy();
                    if (esp_rtl_sdr_rsp1_route(radio,active_legacy) != ESP_OK) continue;
                }
                esp_rtl_sdr_set_freq_correction(radio, s.ppm);
                esp_err_t err = esp_rtl_sdr_start_hz(radio, s.frequency, s.rate);
                if (err == ESP_OK) {
                    if (had_live) ++d.reconnects;
                    had_live = true;
                    d.streaming = true;
                    timeouts = 0;
                    announce(&d, d.rsp1 ? "RSP1 stream started" : "Live reception", ESP_OK);
                } else {
                    if (err == ESP_ERR_NO_MEM) {
                        const uint32_t dma = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
                        ESP_LOGE("ksdr_rx", "Stream allocation failed: DMA free=%zu largest=%zu internal=%zu PSRAM=%zu",
                                 heap_caps_get_free_size(dma), heap_caps_get_largest_free_block(dma),
                                 heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                                 heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
                    }
                    announce(&d, d.rsp1 ? "RSP1 USB startup failed" : "Could not start USB stream", err);
                }
            } else if (d.connected) announce(&d, "KSDR supports Blog V4 and V4 Lite", ESP_OK);
            else if (d.rsp1) {
                const char *note = "RSP1 requires USB bulk interface 0 alt 3";
                if (strcmp(d.message, note)) announce(&d, note, ESP_OK);
            } else if (d.usb_rtl_candidates) {
                if (strcmp(d.message, "RTL device found; waiting for tuner"))
                    announce(&d, "RTL device found; waiting for tuner", ESP_OK);
            } else if (d.usb_bus_devices) {
                if (strcmp(d.message, "USB device seen; waiting for RTL-SDR"))
                    announce(&d, "USB device seen; waiting for RTL-SDR", ESP_OK);
            } else if (strcmp(d.message, "USB-A: no device detected"))
                announce(&d, "USB-A: no device detected", ESP_OK);
            publish(&d);
        }

        if (!offline && !d.streaming) {
            vTaskDelay(pdMS_TO_TICKS(35));
            continue;
        }
        if (!offline && configured && (s.rate != applied.rate || (d.rsp1 && active_legacy != receiver_rsp_legacy()))) {
            if (esp_rtl_sdr_stop(radio, 500) == ESP_OK) {
                d.streaming = false;
                d.applied_frequency = 0;
                configured = false;
                next_try = 0;
                clear_pipeline();
                publish(&d);
            } else {
                vTaskDelay(pdMS_TO_TICKS(50));
            }
            continue;
        }
        if (!offline && configured && s.frequency != applied.frequency && now < next_tune)
            s.frequency = applied.frequency;
        if (!offline && configured && s.frequency != applied.frequency) {
            esp_err_t err = esp_rtl_sdr_retune_hz(radio, s.frequency);
            if (err != ESP_OK) {
                announce(&d, "Tuning failed", err);
                s.frequency = applied.frequency;
                next_tune = now + 1000000;
                publish(&d);
            } else announce(&d, d.rsp1 ? "RSP1 stream started" : "Live reception", ESP_OK);
        }
        if (!offline && (!configured || s.gain != applied.gain)) {
            esp_err_t err = d.rsp1 ? esp_rtl_sdr_rsp1_gain(radio, s.gain) : s.gain == KSDR_GAIN_AUTO ?
                esp_rtl_sdr_set_tuner_gain_mode(radio, ESP_RTL_SDR_GAIN_MODE_AUTO) :
                esp_rtl_sdr_set_tuner_gain(radio, s.gain);
            if (err != ESP_OK) announce(&d, "Tuner gain request failed", err);
        }
        if (!offline && configured && s.ppm != applied.ppm) {
            esp_err_t err = esp_rtl_sdr_set_freq_correction(radio, s.ppm);
            if (err != ESP_OK) announce(&d, "PPM request failed", err);
        }
        const bool tcp_active = rtl_tcp_connected() && !offline;
        if (tcp_active != tcp_was_active) {
            clear_pipeline();
            if (digital_mode != DIGITAL_OFF) decoder_ready = digital_decoder_reset(digital_mode);
            tcp_was_active = tcp_active;
        }
        const bool dmr_input = digital_mode == DIGITAL_DMR;
        const bool nxdn_input = digital_mode == DIGITAL_NXDN48 || digital_mode == DIGITAL_NXDN96;
        const bool digital_fsk = dmr_input || nxdn_input || digital_mode == DIGITAL_P25 ||
                                 digital_mode == DIGITAL_YSF || digital_mode == DIGITAL_DSTAR;
        if (!configured || s.frequency != applied.frequency || s.rate != applied.rate ||
            s.mode != applied.mode || s.bandwidth != applied.bandwidth || configured_digital != digital_mode) {
            clear_pipeline();
            if (digital_fsk) {
                dsp_configure_4fsk(&dsp, s.rate, s.bandwidth);
            } else {
                dsp_configure(&dsp, s.rate, s.mode, s.bandwidth);
            }
            ESP_LOGI("ksdr_mode", "DSP applied mode=%s bw=%lu decoder=%u f=%lu",
                     mode_names[dsp.mode], (unsigned long)dsp.bandwidth, (unsigned)digital_mode,
                     (unsigned long)s.frequency);
            configured_digital = digital_mode;
            if (digital_mode != DIGITAL_OFF && applied.rate) {
                memset(&aprs_decoder, 0, sizeof(aprs_decoder));
                decoder_ready = digital_decoder_reset(digital_mode);
                digital.text[0] = 0;
                digital.voice_samples = 0;
                digital.dmr_voice_slots = 0;
                digital.dmr_privacy[0] = digital.dmr_privacy[1] = 0;
                publish_digital(&digital, digital_seen);
            }
            fill = 0;
        }
        if (!configured || s.fft != applied.fft || s.window != applied.window) {
            if (window) dsp_window(window, s.fft, s.window);
            fill = 0;
        }
        configured = true;
        applied = s;
        d.applied_frequency = offline ? s.frequency : s.frequency / ESP_RTL_SDR_FREQ_QUANT_HZ * ESP_RTL_SDR_FREQ_QUANT_HZ;
        size_t bytes = 0;
        if (playing) {
            if (now < next_sim || (replay_end && now < replay_end)) {
                vTaskDelay(1);
                continue;
            }
            if (replay_end) {
                recorder_replay_stop();
                vTaskDelay(1);
                continue;
            }
            bool ended;
            bytes = recorder_replay_read(iq, sizeof(iq), &ended);
            if (!bytes) {
                if (ended) replay_end = now + 240000;
                vTaskDelay(1);
                continue;
            }
            next_sim += (int64_t)(bytes / 2) * 1000000 / replay.rate;
            if (now - next_sim > 30000) next_sim = now;
            if (replay.kind == REC_WAV) {
                memcpy(pcm, iq, bytes);
                const size_t count = bytes / sizeof(*pcm);
                for (size_t i = count; i < KSDR_PCM_BLOCK; ++i) pcm[i] = 0;
                queue_pcm(pcm, KSDR_PCM_BLOCK, &d, false);
                continue;
            }
        } else if (sim) {
            if (now < next_sim) {
                vTaskDelay(1);
                continue;
            }
            bytes = sizeof(iq);
            if (lora.mode != LORA_OFF) simulated_lora(iq, bytes / 2, s.rate, &lora);
            else simulated_iq(iq, bytes / 2, s.rate);
            next_sim += (int64_t)(bytes / 2) * 1000000 / s.rate;
            if (now - next_sim > 30000) next_sim = now;
        } else {
            esp_err_t err = esp_rtl_sdr_read(radio, iq, sizeof(iq), 30, &bytes);
            if (err != ESP_OK) {
                if (++timeouts >= 12) {
                    announce(&d, "USB stream stalled", err);
                    esp_rtl_sdr_stop(radio, 400);
                    timeouts = 0;
                    publish(&d);
                }
                continue;
            }
            timeouts = 0;
            iq_pairs += bytes / 2;
        }
        if (tcp_active) rtl_tcp_feed(iq, bytes);
        else recorder_feed(REC_IQ, iq, bytes);
        if (!tcp_active && !playing && lora.mode != LORA_OFF) {
            if (s.frequency == lora.channel_hz) {
                unsigned hits = lora_detector_feed(lora_detector, iq, bytes / 2);
                lorarx_packet_t packet_rx;
                if (!sim && lorarx_take(&packet_rx)) lora_packet_info(&lora, &packet_rx);
                if (hits) {
                    lora.last_hit_hz = s.frequency;
                    lora.hits += hits;
                }
            }
            if (now >= next_lora_status) {
                lora.probing = true;
                publish_lora(&lora, lora_seen);
                next_lora_status = now + 120000;
            }
        } else if (!tcp_active) {
            const int64_t dmr_started = dmr_input ? esp_timer_get_time() : 0;
            // Digital FSK needs the flat discriminator even when analogue squelch is closed.
            size_t samples = dsp_receive(&dsp, iq, bytes / 2, pcm,
                                         dsp.raw_fm_discriminator ? -100 : s.squelch);
            if (digital_mode == DIGITAL_OFF || digital_mode == DIGITAL_APRS) {
                recorder_feed(REC_WAV, pcm, samples * sizeof(*pcm));
                portal_feed_pcm(pcm, samples);
                queue_pcm(pcm, samples, &d, false);
            }
            if (decoder_ready && digital_mode != DIGITAL_OFF) {
                if (digital_mode == DIGITAL_APRS) {
                    if (aprs_receive(&aprs_decoder, pcm, samples, &packet)) {
                        snprintf(digital.text, sizeof(digital.text), "%s > %s\n%.149s",
                                 packet.source, packet.destination, packet.text);
                        digital.updates = packet.count;
                        publish_digital(&digital, digital_seen);
                    }
                } else {
                    digital_decoder_feed(pcm, samples);
                    size_t voice = digital_decoder_audio(pcm, sizeof(pcm) / sizeof(pcm[0]));
                    if (dmr_input) {
                        const uint32_t elapsed = esp_timer_get_time() - dmr_started;
                        const uint32_t budget = (uint64_t)(bytes / 2) * 1000000 / s.rate;
                        dmr_work_us += elapsed;
                        dmr_input_us += budget;
                        if (elapsed > budget) ++dmr_over_budget;
                    }
                    if (voice) {
                        digital.voice_samples += voice;
                        recorder_feed(REC_WAV, pcm, voice * sizeof(*pcm));
                        portal_feed_pcm(pcm, voice);
                        queue_pcm(pcm, voice, &d, digital_fsk);
                    }
                }
                if (now >= next_digital) {
                    char latest[sizeof(digital.text)];
                    if (digital_mode != DIGITAL_APRS && digital_decoder_metadata(latest, sizeof(latest)) &&
                        strcmp(latest, digital.text)) {
                        snprintf(digital.text, sizeof(digital.text), "%s", latest);
                        digital.updates++;
                    }
                    digital.live = !offline;
                    digital.synced = digital_decoder_synced();
                    digital.dmr_voice_slots = digital_mode == DIGITAL_DMR ? digital_dmr_voice_slots() : 0;
                    if (digital_mode == DIGITAL_DMR) digital_dmr_privacy(digital.dmr_privacy);
                    publish_digital(&digital, digital_seen);
                    next_digital = now + 150000;
                }
            }
        }
        if (window && !tcp_active) {
            const int64_t prior_fft = next_fft;
            produce_spectrum(s.fft, bytes, &s, &d, &fill, &next_fft);
            if (digital_fsk && prior_fft != next_fft) next_fft = now + 350000;
        }
        if (now >= next_diag) {
            if (!offline) capture_diagnostics(radio, &d);
            d.signal_db = 10 * log10f(dsp.level + 1e-14f);
            publish(&d);
            next_diag = now + 200000;
            if (!offline && now >= next_log) {
                uint32_t consumed_sps = last_iq_log ?
                    (uint64_t)iq_pairs * 1000000 / (now - last_iq_log) : 0;
                iq_pairs = 0;
                last_iq_log = now;
                if (d.rsp1 && bytes >= 2) {
                    unsigned clip=0, lo=255, hi=0;
                    for (size_t j=0;j<bytes;++j) {
                        if (iq[j]<lo) lo=iq[j];
                        if (iq[j]>hi) hi=iq[j];
                        if (!iq[j] || iq[j]==255) ++clip;
                    }
                    ESP_LOGI("ksdr_rsp","252_S16 decoder=%d sql=%d route=%c mode=%s bw=%lu gain=%d IQ=%u..%u rails=%u/%u channel=%.1f dBFS",
                             digital_mode,s.squelch,active_legacy?'B':'A',mode_names[s.mode],(unsigned long)s.bandwidth,s.gain,
                             lo,hi,clip,(unsigned)bytes,(double)d.signal_db);
                }
                ESP_LOGI("ksdr_rx", "f=%" PRIu32 " rate=%" PRIu32 " actual=%u dsp_in=%" PRIu32
                         " usb_err=%u overrun=%u "
                         "starved=%u drop_pairs=%" PRIu64 " pcm_gaps=%u pcm_drop=%u i2s_err=%u "
                         "speaker_samples=%u speaker_peak=%u volume=%u internal=%zu psram=%zu",
                         d.applied_frequency, s.rate, d.effective_sps, consumed_sps, d.usb_errors, d.overruns,
                         d.starved_blocks, d.dropped_pairs, atomic_load(&audio_starves), d.audio_drops,
                         atomic_load(&audio_errors), atomic_load(&speaker_samples),
                         atomic_exchange(&speaker_peak, 0), s.volume, heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                         heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
                if (digital_mode == DIGITAL_P25 || digital_mode == DIGITAL_YSF ||
                    digital_mode == DIGITAL_DSTAR) {
                    ESP_LOGI("ksdr_voice", "mode=%s pcm_samples=%" PRIu32,
                             digital_mode == DIGITAL_P25 ? "P25P1" :
                             digital_mode == DIGITAL_YSF ? "YSF" : "DSTAR", digital.voice_samples);
                }
                if (nxdn_input) {
                    ESP_LOGI("ksdr_nxdn", "bitrate=%u clear_pcm_samples=%" PRIu32,
                             digital_mode == DIGITAL_NXDN48 ? 4800u : 9600u, digital.voice_samples);
                }
                if (dmr_input) {
                    const dmr_codec_timing_t timing = digital_dmr_take_timing();
                    const unsigned work_pct = dmr_input_us ? 100 * dmr_work_us / dmr_input_us : 0;
                    ESP_LOGI("ksdr_dmr", "codec_frames=%u codec_mean_us=%u codec_peak_us=%u "
                             "rx_work_pct=%u blocks_over_budget=%u",
                             timing.frames, timing.mean_us, timing.peak_us, work_pct, dmr_over_budget);
                }
                dmr_work_us = dmr_input_us = 0;
                dmr_over_budget = 0;
                next_log = now + 5000000;
            }
        }
    }
}

esp_err_t receiver_init(bool audio_ready)
{
    lock = xSemaphoreCreateMutex();
    if (!lock) return ESP_ERR_NO_MEM;
    float *fft_storage = heap_caps_malloc(5 * KSDR_FFT_MAX * sizeof(float), MALLOC_CAP_SPIRAM);
    if (fft_storage) {
        spectrum = fft_storage;
        fft_db = spectrum + KSDR_FFT_MAX;
        window = fft_db + KSDR_FFT_MAX;
        fft_work = (complex_sample_t *)(window + KSDR_FFT_MAX);
    } else {
        ESP_LOGW("ksdr", "FFT disabled: PSRAM allocation failed");
    }
    if (nvs_open("ksdr", NVS_READWRITE, &storage) != ESP_OK) storage = 0;
    uint8_t route = 0;
    if (storage && nvs_get_u8(storage,"rsp_route",&route)==ESP_OK) atomic_store(&rsp_legacy,route==1);
    settings = (receiver_settings_t){
        .frequency = 98800000, .rate = 1024000, .bandwidth = 190000, .step = 100000,
        .fft = 2048, .mode = WFM, .volume = 55, .squelch = -100, .gain = KSDR_GAIN_AUTO,
    };
    if (storage) {
        size_t size = sizeof(channel_pending);
        if (nvs_get_blob(storage, "channels_v1", &channel_pending, &size) == ESP_OK &&
            size == sizeof(channel_pending) && channel_pending.version == 1 &&
            channel_pending.count <= KSDR_CHANNEL_MAX) {
            bool ok = true;
            for (unsigned i = 0; i < channel_pending.count; ++i)
                ok = ok && channel_valid(&channel_pending.items[i]);
            if (ok) channels = channel_pending;
        }
    }
    load("receiver", &settings);
    atomic_store(&audio_volume, settings.volume);
    lora_detector = heap_caps_malloc(sizeof(*lora_detector), MALLOC_CAP_SPIRAM);
    lora_phy_ready = lora_detector && lorarx_init();
    status.signal_db = status.noise_db = -140;
    if (audio_ready) {
        uint8_t *storage = heap_caps_malloc(SPEAKER_QUEUE_BLOCKS * sizeof(audio_block_t),
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (storage) {
            audio_queue = xQueueCreateStatic(SPEAKER_QUEUE_BLOCKS, sizeof(audio_block_t),
                                             storage, &audio_queue_control);
            if (!audio_queue) free(storage);
        }
        if (!audio_queue) {
            storage = NULL;
            audio_queue = xQueueCreate(12, sizeof(audio_block_t));
        }
        if (audio_queue && xTaskCreatePinnedToCore(speaker_task, "speaker", 4096, NULL, 12, NULL, 1) != pdPASS) {
            vQueueDelete(audio_queue);
            free(storage);
            audio_queue = NULL;
        }
    }
    status.audio_ready = audio_queue != NULL;
    return xTaskCreatePinnedToCore(radio_task, "receiver", 11264, NULL, 10, NULL, 1) == pdPASS ?
           ESP_OK : ESP_ERR_NO_MEM;
}
