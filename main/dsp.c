#include "dsp.h"

#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846f

const char *const mode_names[MODE_COUNT] = {"WFM", "NFM", "AM", "USB", "LSB", "CW", "DSB"};
const unsigned mode_bw[MODE_COUNT] = {190000, 12500, 9000, 2700, 2700, 600, 6000};

static float sinc_impulse(float cutoff, float rate, int t)
{
    return t ? sinf(2 * PI * cutoff * t / rate) / (PI * t) : 2 * cutoff / rate;
}

static void configure(radio_dsp_t *d, unsigned rate, radio_mode_t mode, unsigned bandwidth, bool dmr)
{
    memset(d, 0, sizeof(*d));
    d->rate = rate;
    d->stages = mode == WFM ? 3 : 4;
    d->decimation = rate / (mode == WFM ? 256000 : 64000);
    if (!d->decimation) d->decimation = 1;
    d->intermediate = rate / d->decimation;
    d->mode = mode;
    d->bandwidth = bandwidth;
    d->cw_i = 1;
    d->cw_cos = cosf(2 * PI * 700 / d->intermediate);
    d->cw_sin = sinf(2 * PI * 700 / d->intermediate);
    d->fm_dc_alpha = 1 - expf(-2 * PI * 30 / d->intermediate);
    d->deemphasis = 1 - expf(-1 / (d->intermediate * 50e-6f));
    float center = 0;
    if (mode == USB || mode == LSB) center = (mode == USB ? 1 : -1) * (bandwidth / 2.0f + 250);
    unsigned half = dmr ? 32 : CHANNEL_TAPS / 2;
    d->raw_fm_discriminator = dmr;
    // WFM needs a moderate transition band. Narrow modes use the longer aperture.
    if (mode == WFM) half = 12;
    d->taps = 2 * half + 1;
    float norm = 0;
    for (int t = -(int)half; t <= (int)half; t++) {
        float window = 0.42f + 0.5f * cosf(PI * t / half) + 0.08f * cosf(2 * PI * t / half);
        float h = window * sinc_impulse(bandwidth / 2.0f, d->intermediate, t);
        float phase = 2 * PI * center * t / d->intermediate;
        d->filter[t + half] = (complex_sample_t){h * cosf(phase), h * sinf(phase)};
        norm += h;
    }
    for (unsigned i = 0; i <= 2 * half; i++) {
        d->filter[i].i /= norm;
        d->filter[i].q /= norm;
    }
    d->gain = 1;
}

void dsp_configure(radio_dsp_t *d, unsigned rate, radio_mode_t mode, unsigned bandwidth)
{
    configure(d, rate, mode, bandwidth, false);
}

void dsp_configure_4fsk(radio_dsp_t *d, unsigned rate, unsigned bandwidth)
{
    configure(d, rate, NFM, bandwidth, true);
}

static complex_sample_t channel_filter(radio_dsp_t *d, float i, float q)
{
    const unsigned taps = d->taps;
    d->head = d->head ? d->head - 1 : taps - 1;
    d->history[d->head] = d->history[d->head + taps] = (complex_sample_t){i, q};
    const complex_sample_t *samples = d->history + d->head;
    complex_sample_t result = {0};
    if (d->mode != USB && d->mode != LSB) {
        const unsigned middle = taps / 2;
        for (unsigned t = 0; t < middle; ++t) {
            const complex_sample_t a = samples[t], b = samples[taps - 1 - t];
            result.i += (a.i + b.i) * d->filter[t].i;
            result.q += (a.q + b.q) * d->filter[t].i;
        }
        result.i += samples[middle].i * d->filter[middle].i;
        result.q += samples[middle].q * d->filter[middle].i;
    } else {
        for (unsigned t = 0; t < taps; ++t) {
            const complex_sample_t x = samples[t], h = d->filter[t];
            result.i += x.i * h.i - x.q * h.q;
            result.q += x.q * h.i + x.i * h.q;
        }
    }
    return result;
}

size_t dsp_receive(radio_dsp_t *d, const uint8_t *iq, size_t pairs, int16_t *pcm, int squelch)
{
    size_t out = 0;
    const unsigned output_increment = KSDR_AUDIO_RATE * d->decimation;
    float gain = 128;
    for (unsigned stage = 0; stage < d->stages; stage++) gain *= d->decimation;
    const float scale = 1.0f / gain;
    const float audio_alpha = d->mode == WFM ? 0.27f : 0.24f;
    const float threshold = squelch <= -100 ? 0 : powf(10, squelch / 10.0f);
    for (size_t k = 0; k < pairs; k++) {
        // Unsigned accumulators give CIC's intended modulo-2^32 arithmetic.
        d->integrator[0][0] += (uint32_t)((int)iq[2 * k] - 128);
        d->integrator[0][1] += (uint32_t)((int)iq[2 * k + 1] - 128);
        for (unsigned stage = 1; stage < d->stages; stage++) {
            d->integrator[stage][0] += d->integrator[stage - 1][0];
            d->integrator[stage][1] += d->integrator[stage - 1][1];
        }
        if (++d->count != d->decimation) continue;
        d->count = 0;
        float pair[2];
        for (unsigned c = 0; c < 2; c++) {
            uint32_t x = d->integrator[d->stages - 1][c];
            for (unsigned stage = 0; stage < d->stages; stage++) {
                uint32_t previous = d->delay[stage][c];
                d->delay[stage][c] = x;
                x -= previous;
            }
            pair[c] = (int32_t)x * scale;
        }
        float i = pair[0], q = pair[1];
        d->dc_i += 0.00025f * (i - d->dc_i);
        d->dc_q += 0.00025f * (q - d->dc_q);
        // Retain carrier DC for envelope AM and exactly centered CW.
        if (d->mode != AM && d->mode != CW) {
            i -= d->dc_i;
            q -= d->dc_q;
        }
        complex_sample_t c = channel_filter(d, i, q);
        float power = c.i * c.i + c.q * c.q;
        d->level += 0.001f * (power - d->level);
        float a = c.i;
        switch (d->mode) {
            case WFM:
            case NFM: {
                float cross = d->prev_i * c.q - d->prev_q * c.i;
                float dot = d->prev_i * c.i + d->prev_q * c.q;
                float deviation = d->mode == WFM ? 75000 : 5000;
                a = atan2f(cross, dot) * d->intermediate / (2 * PI * deviation);
                // A small tuning error appears as DC after FM discrimination.
                // Preserve the flat discriminator for digital voice.
                if (!d->raw_fm_discriminator) {
                    d->fm_dc += d->fm_dc_alpha * (a - d->fm_dc);
                    a -= d->fm_dc;
                }
                if (d->mode == WFM) {
                    d->am_dc += d->deemphasis * (a - d->am_dc);
                    a = d->am_dc;
                }
                break;
            }
            case AM:
                a = sqrtf(power);
                d->am_dc += 0.001f * (a - d->am_dc);
                a -= d->am_dc;
                break;
            case CW: {
                a = c.i * d->cw_i - c.q * d->cw_q;
                float next = d->cw_i * d->cw_cos - d->cw_q * d->cw_sin;
                d->cw_q = d->cw_i * d->cw_sin + d->cw_q * d->cw_cos;
                d->cw_i = next;
                break;
            }
            default:
                break;
        }
        d->prev_i = c.i;
        d->prev_q = c.q;
        if (d->raw_fm_discriminator) {
            d->audio_b = a;
        } else {
            d->audio_a += audio_alpha * (a - d->audio_a);
            d->audio_b += audio_alpha * (d->audio_a - d->audio_b);
        }
        d->phase += output_increment;
        if (d->phase >= d->rate) {
            d->phase -= d->rate;
            float audio = d->audio_b + (d->previous_audio - d->audio_b) *
                          ((float)d->phase / output_increment);
            if (d->mode != WFM && d->mode != NFM) {
                float target = 0.25f / sqrtf(d->level + 0.0001f);
                d->gain += 0.005f * (fminf(14, target) - d->gain);
                audio *= d->gain;
            }
            audio = d->level >= threshold ? audio * 18000 : 0;
            pcm[out++] = (int16_t)fmaxf(-32768, fminf(32767, audio));
        }
        d->previous_audio = d->audio_b;
    }
    return out;
}

void dsp_window(float *window, unsigned n, window_t type)
{
    float sum = 0;
    for (unsigned j = 0; j < n; j++) {
        float a = 2 * PI * j / (n - 1);
        switch (type) {
            case HANN: window[j] = 0.5f - 0.5f * cosf(a); break;
            case HAMMING: window[j] = 0.54f - 0.46f * cosf(a); break;
            case BLACKMAN: window[j] = 0.42f - 0.5f * cosf(a) + 0.08f * cosf(2 * a); break;
            default: window[j] = 1; break;
        }
        sum += window[j];
    }
    for (unsigned j = 0; j < n; j++) window[j] /= sum;
}

void dsp_spectrum(complex_sample_t *work, const float *window, const uint8_t *iq, float *db, unsigned n)
{
    float dc_i = 0, dc_q = 0;
    for (unsigned k = 0; k < n; k++) {
        dc_i += iq[2 * k];
        dc_q += iq[2 * k + 1];
    }
    dc_i /= n;
    dc_q /= n;
    for (unsigned k = 0, j = 0; k < n; k++) {
        work[j] = (complex_sample_t){(iq[2 * k] - dc_i) * window[k] / 128,
                                     (iq[2 * k + 1] - dc_q) * window[k] / 128};
        unsigned bit = n / 2;
        while (bit && (j & bit)) {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
    }
    for (unsigned width = 2; width <= n; width *= 2) {
        float si = sinf(-2 * PI / width), co = cosf(-2 * PI / width);
        float wi = 1, wq = 0;
        for (unsigned j = 0; j < width / 2; j++) {
            for (unsigned first = j; first < n; first += width) {
                unsigned second = first + width / 2;
                complex_sample_t a = work[first], b = work[second];
                float i = b.i * wi - b.q * wq, q = b.i * wq + b.q * wi;
                work[first] = (complex_sample_t){a.i + i, a.q + q};
                work[second] = (complex_sample_t){a.i - i, a.q - q};
            }
            float next = wi * co - wq * si;
            wq = wi * si + wq * co;
            wi = next;
        }
    }
    for (unsigned j = 0; j < n; j++) {
        complex_sample_t v = work[(j + n / 2) % n];
        db[j] = 10 * log10f(v.i * v.i + v.q * v.q + 1e-14f);
    }
}
