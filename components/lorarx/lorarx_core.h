#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t bytes[255];
    uint8_t length;
    uint8_t sync_word;
    bool has_crc;
} lorarx_packet_t;

bool lorarx_init(void);
void lorarx_reset(unsigned sf, unsigned bandwidth, bool inverted);
void lorarx_feed(float i, float q);
bool lorarx_take(lorarx_packet_t *out);
bool lorarx_receiving(void);
