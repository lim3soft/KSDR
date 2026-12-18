#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t app[16], network[16];
    uint16_t counter_high;
    bool configured;
} lorawan_keys_t;

typedef struct {
    uint8_t bytes[242];
    unsigned length;
    uint32_t devaddr, counter;
    uint8_t port;
} lorawan_payload_t;

bool lorawan_configure(lorawan_keys_t *keys, const char *app, const char *network, const char *counter_high);
bool lorawan_open(const uint8_t *frame, size_t len, const lorawan_keys_t *keys, lorawan_payload_t *payload);
