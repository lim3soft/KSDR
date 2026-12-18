#include "lora.h"
#include "lorarx_core.h"
#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846f

bool lora_detector_configure(lora_detector_t *d, unsigned rate, unsigned bandwidth, unsigned sf)
{
    if ((bandwidth != 125000 && bandwidth != 250000 && bandwidth != 500000) ||
        rate < bandwidth || sf < LORA_MIN_SF || sf > LORA_MAX_SF) return false;
    memset(d, 0, sizeof(*d));
    d->n = 1u << sf;
    d->rate = rate;
    d->bandwidth = bandwidth;
    for (unsigned k = 0; k < d->n; k++) {
        float phase = PI * k * (1 - (float)k / d->n);
        d->reference[k] = (complex_sample_t){cosf(phase), sinf(phase)};
    }
    for (unsigned k = 0; k < d->n / 2; k++) {
        float phase = -2 * PI * k / (float)d->n;
        d->rotation[k] = (complex_sample_t){cosf(phase), sinf(phase)};
    }
    return true;
}

static bool classify_symbol(lora_detector_t *d)
{
    unsigned n = d->n;
    for (unsigned k = 0, j = 0; k < n; k++) {
        if (j > k) {
            complex_sample_t tmp = d->work[j];
            d->work[j] = d->work[k];
            d->work[k] = tmp;
        }
        unsigned bit = n / 2;
        while (bit && (j & bit)) { j ^= bit; bit >>= 1; }
        j ^= bit;
    }
    for (unsigned width = 2; width <= n; width *= 2) {
        unsigned half = width / 2, stride = n / width;
        for (unsigned base = 0; base < n; base += width) {
            for (unsigned j = 0; j < half; j++) {
                complex_sample_t a = d->work[base + j], b = d->work[base + j + half];
                complex_sample_t q = d->rotation[j * stride];
                float i = q.i * b.i - q.q * b.q, v = q.i * b.q + q.q * b.i;
                d->work[base + j] = (complex_sample_t){a.i + i, a.q + v};
                d->work[base + j + half] = (complex_sample_t){a.i - i, a.q - v};
            }
        }
    }
    float energy = 0, largest = 0;
    unsigned peak = 0;
    for (unsigned k = 0; k < n; k++) {
        complex_sample_t x = d->work[k];
        float power = x.i * x.i + x.q * x.q;
        energy += power;
        d->work[k].i = power;
        if (power > largest) { largest = power; peak = k; }
    }
    float concentrated = largest + d->work[(peak + n - 1) & (n - 1)].i +
                         d->work[(peak + 1) & (n - 1)].i;
    unsigned delta = (peak + n - d->previous) & (n - 1);
    if (energy < (float)n * n * 4 || concentrated < energy * 0.56f ||
        (d->repeats && delta > 1 && delta < n - 1)) {
        d->repeats = 0;
        d->latched = false;
        return false;
    }
    d->previous = peak;
    if (d->repeats < 6) d->repeats++;
    if (d->repeats < 6 || d->latched) return false;
    d->latched = true;
    return true;
}

unsigned lora_detector_feed(lora_detector_t *d, const uint8_t *bytes, size_t pairs)
{
    if (!d->n || !d->rate) return 0;
    unsigned hits = 0;
    for (size_t k = 0; k < pairs; k++) {
        float current_i = (int)bytes[2 * k] - 128, current_q = (int)bytes[2 * k + 1] - 128;
        float previous_i = d->previous_i, previous_q = d->previous_q;
        d->previous_i = current_i;
        d->previous_q = current_q;
        d->phase += d->bandwidth;
        if (d->phase < d->rate) continue;
        d->phase -= d->rate;
        // Track the exact fractional output position to avoid jitter at rates such as 1.024 MSPS.
        float back = d->phase / (float)d->bandwidth;
        float i = current_i + (previous_i - current_i) * back;
        float q = current_q + (previous_q - current_q) * back;
        complex_sample_t tone = d->reference[d->used];
        if (d->decode_packets) lorarx_feed(i, q);
        d->work[d->used++] = (complex_sample_t){i * tone.i - q * tone.q, i * tone.q + q * tone.i};
        if (d->used == d->n) {
            hits += classify_symbol(d);
            d->used = 0;
        }
    }
    return hits;
}
