#include "dsp.h"
#include "fm_preset.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

#define RATE 1024000
#define N 2048
#define PI 3.14159265358979323846

static uint8_t iq[2 * N];
static complex_sample_t work[N];
static float window[N], db[N];
static int16_t pcm[N];
static radio_dsp_t dsp;

static void make_tone(double frequency, double modulation, double depth, int fm, unsigned offset)
{
    for (unsigned n = 0; n < N; n++) {
        double t = (n + offset) / (double)RATE;
        double audio = cos(2 * PI * 1000 * t);
        double phase = 2 * PI * frequency * t + (fm ? depth * audio : 0);
        double amplitude = 86 * (1 + (fm ? 0 : modulation * audio));
        iq[2 * n] = (uint8_t)lround(127.5 + amplitude * cos(phase));
        iq[2 * n + 1] = (uint8_t)lround(127.5 + amplitude * sin(phase));
    }
}

static double demod(radio_mode_t mode, double carrier, double modulation, double depth, int squelch,
                    double expected_tone)
{
    dsp_configure(&dsp, RATE, mode, mode_bw[mode]);
    unsigned samples = 0;
    double i = 0, q = 0, energy = 0;
    for (unsigned b = 0; b < 100; b++) {
        make_tone(carrier, modulation, depth, mode == WFM || mode == NFM, b * N);
        size_t got = dsp_receive(&dsp, iq, N, pcm, squelch);
        for (size_t k = 0; k < got; k++, samples++) {
            if (b < 20) continue;
            double phase = 2 * PI * expected_tone * samples / KSDR_AUDIO_RATE;
            i += pcm[k] * cos(phase);
            q += pcm[k] * sin(phase);
            energy += (double)pcm[k] * pcm[k];
        }
    }
    assert(samples == KSDR_AUDIO_RATE / 5);
    if (energy == 0) return 0;
    double amplitude = 2 * hypot(i, q) / (0.8 * samples);
    assert(amplitude * amplitude * 0.5 / (energy / (0.8 * samples)) > 0.72 || amplitude < 200);
    return amplitude;
}

static void check_resampling(void)
{
    static const unsigned rates[] = {256000, 960000, 1024000, 1536000, 2048000, 2400000};
    for (unsigned k = 0; k < sizeof(rates) / sizeof(rates[0]); k++) {
        unsigned rate = rates[k];
        dsp_configure(&dsp, rate, WFM, mode_bw[WFM]);
        for (unsigned b = 0; b < sizeof(iq); b++) iq[b] = 128;
        size_t count = 0;
        unsigned remaining = rate / 10;
        while (remaining) {
            unsigned input = remaining > N ? N : remaining;
            size_t got = dsp_receive(&dsp, iq, input, pcm, -95);
            for (size_t n = 0; n < got; n++) assert(pcm[n] == 0);
            count += got;
            remaining -= input;
        }
        assert(count == KSDR_AUDIO_RATE / 10 || count + 1 == KSDR_AUDIO_RATE / 10);
    }
}

int main(void)
{
    make_tone(RATE * 128.0 / N, 0, 0, 0, 0);
    for (window_t type = HANN; type <= RECTANGULAR; type++) {
        dsp_window(window, N, type);
        dsp_spectrum(work, window, iq, db, N);
        unsigned peak = 0;
        for (unsigned j = 1; j < N; j++) if (db[j] > db[peak]) peak = j;
        assert(peak == N / 2 + 128);
        assert(fabsf(db[peak] - 20 * log10f(86 / 128.0f)) < 0.2f);
    }
    assert(fm_grid_suggestion(99476824)==99500000);
    assert(fm_grid_suggestion(438990000)==0);
    assert(fm_grid_suggestion(99500000)==99500000);
    assert(demod(WFM,23176,0,25,-100,1000)>3000);
    assert(demod(NFM,1500,0,2.5,-100,1000)>3000);
    puts("FM grid preview and off-center WFM/NFM tone recovery passed.");
    double wfm = demod(WFM, 0, 0, 25, -100, 1000);
    double nfm = demod(NFM, 0, 0, 3, -100, 1000);
    double am = demod(AM, 0, 0.35, 0, -100, 1000);
    double usb = demod(USB, 1000, 0, 0, -100, 1000);
    double lsb = demod(LSB, -1000, 0, 0, -100, 1000);
    double usb_image = demod(USB, -1000, 0, 0, -100, 1000);
    double lsb_image = demod(LSB, 1000, 0, 0, -100, 1000);
    double cw = demod(CW, 0, 0, 0, -100, 700);
    assert(wfm > 3000 && nfm > 3000 && am > 500);
    assert(usb > 1500 && lsb > 1500 && cw > 1500);
    assert(usb_image < usb * 0.08 && lsb_image < lsb * 0.08);
    assert(demod(NFM, 0, 0, 3, -10, 1000) > 3000);
    check_resampling();
    printf("Muted input and 48 kHz resampling checked at all configured rates.\n");
    printf("FFT and generated WFM/NFM/AM/USB/LSB/CW checks passed.\n");
    printf("PCM amplitudes WFM %.0f NFM %.0f AM %.0f USB %.0f LSB %.0f CW %.0f\n",
           wfm, nfm, am, usb, lsb, cw);
    return 0;
}
