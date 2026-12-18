#include "aprs.h"
#include <math.h>
#include <stdio.h>

static uint16_t fcs(const uint8_t *frame, size_t len)
{
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < len; i++) {
        crc ^= frame[i];
        for (unsigned k = 0; k < 8; k++) crc = (crc >> 1) ^ ((crc & 1) ? 0x8408 : 0);
    }
    return crc;
}

static bool address(char out[10], const uint8_t *input)
{
    unsigned n = 0;
    for (unsigned i = 0; i < 6; i++) {
        unsigned c = input[i] >> 1;
        if (c == ' ') break;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) || (input[i] & 1)) return false;
        out[n++] = (char)c;
    }
    out[n] = 0;
    unsigned ssid = (input[6] >> 1) & 15;
    if (ssid) snprintf(out + n, 10 - n, "-%u", ssid);
    return n != 0;
}

bool aprs_ax25_frame(const uint8_t *frame, size_t len, aprs_packet_t *out)
{
    if (len < 18 || fcs(frame, len) != 0xf0b8 || (frame[6] & 1)) return false;
    size_t pos = 14;
    while (!(frame[pos - 1] & 1)) {
        if (pos > len - 11) return false;
        pos += 7;
    }
    if (pos + 4 > len || frame[pos] != 0x03 || frame[pos + 1] != 0xf0) return false;
    aprs_packet_t packet = {.count = out->count + 1};
    if (!address(packet.destination, frame) || !address(packet.source, frame + 7)) return false;
    size_t size = len - pos - 4;
    if (size >= sizeof(packet.text)) size = sizeof(packet.text) - 1;
    for (size_t i = 0; i < size; i++) {
        unsigned c = frame[pos + 2 + i];
        packet.text[i] = c >= 32 && c <= 126 ? (char)c : '.';
    }
    *out = packet;
    return true;
}

static void decoded_bit(aprs_decoder_t *d, bool bit)
{
    if (!d->in_frame) return;
    if (bit) {
        if (++d->ones > 5) { d->in_frame = false; return; }
    } else {
        unsigned n = d->ones;
        d->ones = 0;
        if (n == 5) return;
    }
    if (d->len >= APRS_FRAME_MAX) { d->in_frame = false; return; }
    if (!d->bit) d->frame[d->len] = 0;
    if (bit) d->frame[d->len] |= 1u << d->bit;
    if (++d->bit == 8) { d->bit = 0; d->len++; }
}

static bool nrzi_bit(aprs_decoder_t *d, bool value, aprs_packet_t *out)
{
    if (d->raw_count == 8) decoded_bit(d, (d->raw >> 7) & 1);
    else d->raw_count++;
    d->raw = ((d->raw << 1) | value) & 0xff;
    if (d->raw_count != 8 || d->raw != 0x7e) return false;
    bool valid = d->in_frame && !d->bit && aprs_ax25_frame(d->frame, d->len, out);
    d->len = d->bit = d->ones = d->raw = d->raw_count = 0;
    d->in_frame = true;
    return valid;
}

bool aprs_receive(aprs_decoder_t *d, const int16_t *pcm, size_t count, aprs_packet_t *out)
{
    // 48 kHz to 9.6 kHz. Quadrature resonators discriminate Bell 202 mark/space.
    bool hit = false;
    for (size_t k = 0; k < count; k++) {
        d->sum += pcm[k];
        if (++d->decimation != 5) continue;
        float x = d->sum / 5.0f;
        d->sum = 0;
        d->decimation = 0;
        float next_i = 0.82f * (0.70710678f * d->low_i - 0.70710678f * d->low_q) + x;
        d->low_q = 0.82f * (0.70710678f * d->low_i + 0.70710678f * d->low_q);
        d->low_i = next_i;
        next_i = 0.82f * (0.13052619f * d->high_i - 0.99144486f * d->high_q) + x;
        d->high_q = 0.82f * (0.99144486f * d->high_i + 0.13052619f * d->high_q);
        d->high_i = next_i;
        float mark = d->low_i * d->low_i + d->low_q * d->low_q;
        float space = d->high_i * d->high_i + d->high_q * d->high_q;
        if (mark + space < 600) {
            if (++d->samples >= 32) {
                d->tone_valid = d->symbol_valid = d->in_frame = false;
                d->raw_count = d->raw = d->phase = d->samples = 0;
            }
            continue;
        }
        d->samples = 0;
        bool tone = mark > space;
        if (!d->tone_valid || tone != d->tone) {
            d->phase = 0;
            d->tone_valid = true;
            d->tone = tone;
        }
        d->phase = (d->phase + 1) & 7;
        if (d->phase == 4) {
            if (d->symbol_valid) hit |= nrzi_bit(d, tone == d->previous, out);
            d->previous = tone;
            d->symbol_valid = true;
        }
    }
    return hit;
}
