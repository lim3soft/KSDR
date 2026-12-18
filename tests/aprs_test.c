#include "aprs.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static aprs_decoder_t decoder;
static aprs_packet_t packet;
static uint8_t frame[64];
static double phase;
static bool mark = true;

static void add_address(uint8_t *dest, const char *callsign, unsigned ssid, bool last)
{
    for (unsigned i = 0; i < 6; i++) dest[i] = (i < strlen(callsign) ? callsign[i] : ' ') << 1;
    dest[6] = 0x60 | (ssid << 1) | last;
}

static void emit(bool bit)
{
    if (!bit) mark = !mark;
    int16_t pcm[40];
    for (unsigned i = 0; i < 40; i++) {
        pcm[i] = (int16_t)(10000 * sin(phase));
        phase += (mark ? 1200 : 2200) * (2 * 3.141592653589793 / 48000);
    }
    aprs_receive(&decoder, pcm, 17, &packet);
    aprs_receive(&decoder, pcm + 17, 23, &packet);
}

static void flag(void)
{
    for (unsigned j = 0; j < 8; j++) emit((0x7e >> j) & 1);
}

int main(void)
{
    const char *message = ">KSDR packet test";
    add_address(frame, "APRS", 0, false);
    add_address(frame + 7, "N0CALL", 9, true);
    frame[14] = 3;
    frame[15] = 0xf0;
    memcpy(frame + 16, message, strlen(message));
    size_t n = 16 + strlen(message);
    uint16_t crc = 0xffff;
    for (unsigned i = 0; i < n; i++) {
        crc ^= frame[i];
        for (unsigned j = 0; j < 8; j++) crc = (crc >> 1) ^ ((crc & 1) ? 0x8408 : 0);
    }
    crc ^= 0xffff;
    frame[n++] = crc & 0xff;
    frame[n++] = crc >> 8;
    assert(aprs_ax25_frame(frame, n, &packet));
    assert(!strcmp(packet.source, "N0CALL-9"));
    assert(!strcmp(packet.destination, "APRS"));
    assert(!strcmp(packet.text, message));
    frame[16] ^= 8;
    assert(!aprs_ax25_frame(frame, n, &packet));
    frame[16] ^= 8;

    packet.count = 0;
    for (unsigned i = 0; i < 18; i++) flag();
    unsigned ones = 0;
    for (unsigned i = 0; i < n; i++) {
        for (unsigned j = 0; j < 8; j++) {
            bool value = (frame[i] >> j) & 1;
            emit(value);
            ones = value ? ones + 1 : 0;
            if (ones == 5) {
                emit(false);
                ones = 0;
            }
        }
    }
    flag();
    flag();
    assert(packet.count == 1);
    assert(!strcmp(packet.text, message));
    puts("APRS AFSK, NRZI, bit stuffing, AX.25 addresses and FCS checks passed.");
}
