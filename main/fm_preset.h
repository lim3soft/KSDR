#pragma once
#include <stdint.h>

// Suggest only. Keep keypad tuning and explicit narrow FM selection exact.
static inline uint32_t fm_grid_suggestion(uint32_t hz)
{
    if (hz < 87500000 || hz > 108000000) return 0;
    return ((hz + 50000) / 100000) * 100000;
}
