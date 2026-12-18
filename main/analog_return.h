#pragma once
#include "receiver.h"

// Keep only the controls borrowed by the digital discriminator.
// Frequency, volume and other adjustments remain live.
typedef struct {
    uint8_t mode;
    uint32_t bandwidth;
} analog_return_t;

static inline analog_return_t analog_capture(const receiver_settings_t *s)
{
    return (analog_return_t){s->mode, s->bandwidth};
}

static inline void analog_restore(receiver_settings_t *s, analog_return_t prior)
{
    s->mode = prior.mode;
    s->bandwidth = prior.bandwidth;
}
