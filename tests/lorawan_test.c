#include "lorawan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t frame[] = {0x40, 0xda, 0x1b, 0x01, 0x26, 0x00, 0x67, 0x05, 0x03, 0x3b, 0xd2, 0x3f, 0x2c, 0x12, 0xc4, 0xf8, 0x2d, 0xda, 0x83, 0xe8, 0x6f, 0xbf, 0x46, 0xcb, 0xb6, 0x5d, 0x86, 0x03};
    lorawan_keys_t keys = {0};
    lorawan_payload_t out;
    assert(lorawan_configure(&keys, "000102030405060708090a0b0c0d0e0f", "101112131415161718191a1b1c1d1e1f", "1"));
    assert(lorawan_open(frame, sizeof(frame), &keys, &out));
    assert(out.devaddr == 0x26011bda && out.counter == 0x10567 && out.port == 3);
    assert(out.length == 15 && !memcmp(out.bytes, "KSDR own sensor", 15));
    frame[12] ^= 1;
    assert(!lorawan_open(frame, sizeof(frame), &keys, &out));
    frame[12] ^= 1;
    keys.counter_high = 0;
    assert(!lorawan_open(frame, sizeof(frame), &keys, &out));
    puts("LoRaWAN 1.0.x AES-CMAC authentication, payload decrypt, bad MIC and wrong counter checks passed.");
}
