#include "digital.h"
#include "dsd_decoder.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <new>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

using DSDcc::DSDDecoder;

static DSDDecoder *decoder;
static void *memory;
static digital_mode_t selected;
static unsigned voice_slot, hold_samples;
static unsigned dmr_activity[2];
static std::atomic<dmr_slot_t> preferred_dmr_slot{DMR_SLOT_AUTO};

// Wide RRC coefficients from Digiham by Jakob Ketterl, GPL-3.0.
// Designed with A. J. Fisher's mkshape for the 48 kHz DMR discriminator.
struct FskSymbolClock {
    static constexpr unsigned taps = 81;
    static constexpr unsigned samples_per_symbol = 10;
    static constexpr unsigned calibration_symbols = 100;
    static constexpr float coefficients[] = {
        -0.0008938217f, -0.0002609230f, +0.0005898982f, +0.0016095188f, +0.0026805019f,
        +0.0035892828f, +0.0040255371f, +0.0036242975f, +0.0020553299f, -0.0008516117f,
        -0.0049736668f, -0.0097942071f, -0.0143781385f, -0.0174576799f, -0.0176417629f,
        -0.0137316693f, -0.0050921107f, +0.0080011038f, +0.0241300735f, +0.0407081846f,
        +0.0542175970f, +0.0607228306f, +0.0566126484f, +0.0394623171f, +0.0088613798f,
        -0.0329693214f, -0.0809351463f, -0.1273151201f, -0.1625361486f, -0.1764143887f,
        -0.1597076656f, -0.1057455528f, -0.0118628528f, +0.1196309860f, +0.2811569136f,
        +0.4603559944f, +0.6413467573f, +0.8066010425f, +0.9391765221f, +1.0249723677f,
        +1.0546584365f,
    };

    float delay[2 * taps]{};
    float phase[samples_per_symbol]{};
    float sums[samples_per_symbol]{};
    float squares[samples_per_symbol]{};
    float levels[calibration_symbols]{};
    unsigned delay_position = 0;
    unsigned phase_position = 0;
    unsigned symbol_length = samples_per_symbol;
    unsigned variance_count = 0;
    unsigned level_position = 0;

    void feed(int16_t sample, DSDDecoder &target)
    {
        delay[delay_position] = delay[delay_position + taps] = sample;
        if (++delay_position == taps) delay_position = 0;
        const float *window = delay + delay_position;
        float filtered = coefficients[taps / 2] * window[taps / 2];
        for (unsigned i = 0; i < taps / 2; ++i)
            filtered += coefficients[i] * (window[i] + window[taps - 1 - i]);
        filtered /= 8.337797030f;

        // An 11-sample step discards one sample. A 9-sample step repeats
        // the last phase for level estimation without delaying the next symbol.
        if (phase_position < samples_per_symbol) phase[phase_position] = filtered;
        if (++phase_position != symbol_length) return;
        phase_position = 0;
        if (symbol_length < samples_per_symbol) phase[samples_per_symbol - 1] = filtered;
        symbol_length = samples_per_symbol;

        float average = 0;
        for (unsigned i = 0; i < samples_per_symbol; ++i) {
            const float value = phase[i];
            average += value;
            sums[i] += value;
            squares[i] += value * value;
        }
        if (++variance_count == calibration_symbols) adjustTiming();

        levels[level_position] = average / samples_per_symbol;
        if (++level_position == calibration_symbols) level_position = 0;
        const auto limits = std::minmax_element(levels, levels + calibration_symbols);
        const float center = (*limits.first + *limits.second) * 0.5f;
        const float boundary = (*limits.second - center) * 0.625f;
        const float value = (phase[3] + phase[4] + phase[5] + phase[6]) * 0.25f - center;
        target.runDibit(value > 0 ? (value > boundary ? 1 : 0) : (value < -boundary ? 3 : 2));
    }

    void adjustTiming()
    {
        float minimum = __FLT_MAX__;
        unsigned edge = 0;
        for (unsigned i = 0; i < samples_per_symbol; ++i) {
            const float mean = sums[i] / calibration_symbols;
            const float variance = squares[i] / calibration_symbols - mean * mean;
            if (variance < minimum) {
                minimum = variance;
                edge = i;
            }
            sums[i] = squares[i] = 0;
        }
        // Keep the low-variance transitions at the edges of the symbol window.
        if (minimum > 0 && edge > 0 && edge < samples_per_symbol - 1)
            symbol_length = edge < samples_per_symbol / 2 ? samples_per_symbol + 1 : samples_per_symbol - 1;
        variance_count = 0;
    }
};
static FskSymbolClock fsk_clock;
static bool nxdn_half_sample;
static int16_t nxdn_previous;

void digital_dmr_select_slot(dmr_slot_t slot)
{
    if (slot >= DMR_SLOT_AUTO && slot < DMR_SLOT_COUNT) preferred_dmr_slot.store(slot);
}

dmr_slot_t digital_dmr_slot(void)
{
    return preferred_dmr_slot.load();
}

bool digital_voice_available(digital_mode_t mode)
{
#ifdef KSDR_MBE_VOICE
    return mode == DIGITAL_DMR || mode == DIGITAL_NXDN48 || mode == DIGITAL_NXDN96 ||
           mode == DIGITAL_P25 || mode == DIGITAL_YSF || mode == DIGITAL_DSTAR;
#else
    (void)mode;
    return false;
#endif
}

bool digital_decoder_reset(digital_mode_t mode)
{
    if (decoder) {
        decoder->~DSDDecoder();
        decoder = nullptr;
    }
    selected = DIGITAL_OFF;
    voice_slot = hold_samples = 0;
    dmr_activity[0] = dmr_activity[1] = 0;
    if (mode == DIGITAL_DMR || mode == DIGITAL_NXDN48 || mode == DIGITAL_NXDN96 || mode == DIGITAL_YSF) {
        fsk_clock = {};
        nxdn_half_sample = false;
    }
    if (mode <= DIGITAL_APRS || mode >= DIGITAL_COUNT) return mode == DIGITAL_OFF || mode == DIGITAL_APRS;
    if (!memory) {
#ifdef ESP_PLATFORM
        memory = heap_caps_malloc(sizeof(DSDDecoder), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
        memory = malloc(sizeof(DSDDecoder));
#endif
    }
    if (!memory) return false;
    static const DSDDecoder::DSDDecodeMode map[DIGITAL_COUNT] = {
        DSDDecoder::DSDDecodeNone, DSDDecoder::DSDDecodeNone, DSDDecoder::DSDDecodeDMR,
        DSDDecoder::DSDDecodeNXDN48, DSDDecoder::DSDDecodeNXDN96, DSDDecoder::DSDDecodeYSF,
        DSDDecoder::DSDDecodeDStar, DSDDecoder::DSDDecodeP25P1,
    };
    decoder = new (memory) DSDDecoder;
    decoder->setQuiet();
    decoder->setLogVerbosity(0);
    const bool voice = digital_voice_available(mode);
    decoder->enableAudioOut(voice);
    decoder->enableMbelib(voice);
    if (voice) decoder->setUpsampling(6);
    if (mode == DIGITAL_DMR || mode == DIGITAL_NXDN48 || mode == DIGITAL_NXDN96) decoder->useHPMbelib(true);
    decoder->setDecodeMode(DSDDecoder::DSDDecodeNone, true);
    decoder->setDecodeMode(map[mode], true);
    selected = mode;
    return true;
}

void digital_decoder_feed(const int16_t *pcm, size_t count)
{
    if (decoder) {
        if (selected == DIGITAL_DMR) decoder->getDMRDecoder().setAudioSlot(digital_dmr_slot());
        for (size_t i = 0; i < count; ++i) {
            if (selected == DIGITAL_NXDN48) {
                // Pair-average to 24 kHz so the narrow mode also uses ten samples per symbol.
                if (nxdn_half_sample) fsk_clock.feed(((int)pcm[i] + nxdn_previous) / 2, *decoder);
                else nxdn_previous = pcm[i];
                nxdn_half_sample = !nxdn_half_sample;
            } else if (selected == DIGITAL_DMR || selected == DIGITAL_NXDN96 || selected == DIGITAL_YSF) {
                fsk_clock.feed(pcm[i], *decoder);
            } else {
                decoder->run(pcm[i]);
            }
        }
    }
    hold_samples = count < hold_samples ? hold_samples - count : 0;
    if (decoder && selected == DIGITAL_DMR) {
        // Keep short voice bursts visible through the status update interval.
        const bool active[] = {decoder->getVoice1On(), decoder->getVoice2On()};
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (active[slot]) dmr_activity[slot] = 24000;
            else dmr_activity[slot] = count < dmr_activity[slot] ? dmr_activity[slot] - count : 0;
        }
    }
}

uint8_t digital_dmr_voice_slots(void)
{
    return (dmr_activity[0] ? 1u : 0u) | (dmr_activity[1] ? 2u : 0u);
}

void digital_dmr_privacy(uint8_t privacy[2])
{
    for (unsigned slot = 0; slot < 2; ++slot) {
        privacy[slot] = (decoder && selected == DIGITAL_DMR && dmr_activity[slot]) ?
            decoder->getDMRDecoder().getVoicePrivacyState(slot) : 0;
    }
}

dmr_codec_timing_t digital_dmr_take_timing(void)
{
    dmr_codec_timing_t timing{};
    if (decoder && selected == DIGITAL_DMR) {
        unsigned long long total_us;
        decoder->getDMRDecoder().takeVoiceTiming(timing.frames, total_us, timing.peak_us);
        if (timing.frames) timing.mean_us = total_us / timing.frames;
    }
    return timing;
}

size_t digital_decoder_audio(int16_t *out, size_t capacity)
{
    if (!decoder || !digital_voice_available(selected)) return 0;
    int count1 = 0, count2 = 0;
    const int16_t *one = decoder->getAudio1(count1);
    const int16_t *two = decoder->getAudio2(count2);
    dmr_slot_t slot = selected == DIGITAL_DMR ? digital_dmr_slot() : DMR_SLOT_AUTO;
    if (slot != DMR_SLOT_AUTO) {
        hold_samples = 0;
        voice_slot = slot;
    } else if (!hold_samples) {
        if (count1 > 0) voice_slot = 1;
        else if (count2 > 0) voice_slot = 2;
    }
    int length = voice_slot == 2 ? count2 : count1;
    const int16_t *source = voice_slot == 2 ? two : one;
    size_t copied = length > 0 ? (size_t)length : 0;
    if (copied > capacity) copied = capacity;
    for (size_t i = 0; i < copied; i++) out[i] = source[i];
    if (copied && slot == DMR_SLOT_AUTO) hold_samples = 14400;
    if (count1 > 0) decoder->resetAudio1();
    if (count2 > 0) decoder->resetAudio2();
    return copied;
}

static bool filled(const char *text)
{
    for (; *text; text++) if (*text != ' ' && *text != '-') return true;
    return false;
}

bool digital_decoder_synced(void)
{
    return decoder && decoder->hasFrameSync();
}

bool digital_decoder_metadata(char *text, size_t size)
{
    if (!decoder) return false;
    switch (selected) {
        case DIGITAL_DMR: {
            const auto &d = decoder->getDMRDecoder();
            const char *s1 = d.getSlot0Text(), *s2 = d.getSlot1Text();
            // DSDcc writes a two-digit colour code only after valid slot or EMB checks.
            const bool valid1 = isdigit((unsigned char)s1[1]) && isdigit((unsigned char)s1[2]);
            const bool valid2 = isdigit((unsigned char)s2[1]) && isdigit((unsigned char)s2[2]);
            snprintf(text, size, "Slot 1: %.27s\nSlot 2: %.27s",
                     valid1 ? s1 : "No signalling", valid2 ? s2 : "No signalling");
            return true;
        }
        case DIGITAL_NXDN48:
        case DIGITAL_NXDN96: {
            const auto &n = decoder->getNXDNDecoder();
            if (!n.getSourceId() && !n.getDestinationId() && !n.getMessageType()) return false;
            snprintf(text, size, "RAN %d   |   Message 0x%02X\nSource %u  >  Destination %u\n%s",
                     n.getRAN(), n.getMessageType(), n.getSourceId(), n.getDestinationId(),
                     n.isFullRate() ? "EFR voice unavailable" :
                     n.hasClearVoice() ? "Clear EHR call" : "Awaiting clear EHR call");
            return true;
        }
        case DIGITAL_YSF: {
            const auto &y = decoder->getYSFDecoder();
            if (y.getFICHError() != DSDcc::DSDYSF::FICHNoError ||
                !(filled(y.getSrc()) || filled(y.getDest()) || filled(y.getUplink()))) return false;
            snprintf(text, size, "Source %.10s  >  Destination %.10s\nUplink %.10s  |  Downlink %.10s\nData type %u",
                     y.getSrc(), y.getDest(), y.getUplink(), y.getDownlink(), (unsigned)y.getFICH().getDataType());
            return true;
        }
        case DIGITAL_DSTAR: {
            const auto &d = decoder->getDStarDecoder();
            if (!filled(d.getMySign().c_str())) return false;
            snprintf(text, size, "From %.13s  >  To %.8s\nRPT1 %.8s  |  RPT2 %.8s\n%.20s",
                     d.getMySign().c_str(), d.getYourSign().c_str(), d.getRpt1().c_str(),
                     d.getRpt2().c_str(), d.getInfoText());
            return true;
        }
        case DIGITAL_P25:
            if (!decoder->p25NidCount()) return false;
            snprintf(text, size, "NAC 0x%03X   |   DUID 0x%X\nValidated NIDs: %u",
                     decoder->p25Nac(), decoder->p25Duid(), decoder->p25NidCount());
            return true;
        default:
            return false;
    }
}
