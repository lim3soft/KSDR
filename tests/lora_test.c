#include "lora.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static lora_detector_t d;
#define RATE 1024000
#define BLOCK 801
static unsigned exercise(unsigned bw, unsigned sf, double offset, bool chirp)
{
    assert(lora_detector_configure(&d, RATE, bw, sf));
    uint8_t samples[BLOCK * 2];
    const double pi = 3.141592653589793;
    const unsigned size = 1u << sf;
    unsigned count = 0;
    unsigned total = (unsigned)(RATE * (double)size / bw * 12);
    for (unsigned begin = 0; begin < total; begin += BLOCK) {
        unsigned n = total - begin < BLOCK ? total - begin : BLOCK;
        for (unsigned k = 0; k < n; k++) {
            double t = (begin + k) / (double)RATE;
            double x = fmod(t * bw + offset, size);
            double angle = chirp ? pi * x * (x / size - 1) : 2 * pi * t * 18000;
            angle += 2 * pi * t * 2300;
            samples[2*k] = 128 + (int)(50 * cos(angle));
            samples[2*k+1] = 128 + (int)(50 * sin(angle));
        }
        count += lora_detector_feed(&d, samples, n);
    }
    return count;
}
int main(void)
{
    assert(exercise(125000, 7, 19.4, true) == 1);
    assert(exercise(250000, 9, 95.2, true) == 1);
    assert(exercise(125000, 12, 945.8, true) == 1);
    assert(exercise(500000, 7, 64.3, true) == 1);
    assert(exercise(125000, 7, 0, false) == 0);
    assert(exercise(250000, 9, 0, false) == 0);
    puts("Generated LoRa chirp, timing offset and CW rejection checks passed.");
    return 0;
}
