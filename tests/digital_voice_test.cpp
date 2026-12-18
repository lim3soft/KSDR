#include "digital.h"
#include <cassert>
#include <cstdio>

int main(int argc, char **argv)
{
    assert(argc == 3 || argc == 4);
    digital_mode_t mode = DIGITAL_DMR;
    switch (argv[2][0]) {
        case 'p': mode = DIGITAL_P25; break;
        case 'n': mode = DIGITAL_NXDN96; break;
        case 'y': mode = DIGITAL_YSF; break;
        case 'd': break;
        default: return 2;
    }
    if (argc == 4) {
        assert(mode == DIGITAL_DMR && (argv[3][0] == '1' || argv[3][0] == '2'));
        digital_dmr_select_slot(argv[3][0] == '1' ? DMR_SLOT_1 : DMR_SLOT_2);
    }
    assert(digital_voice_available(mode) && digital_decoder_reset(mode));
    FILE *recording = fopen(argv[1], "rb");
    assert(recording);
    unsigned samples = 0, nonzero = 0;
    bool clear_dmr = false;
    int16_t pcm[480], output[4096];
    size_t count;
    while ((count = fread(pcm, sizeof(pcm[0]), 480, recording))) {
        digital_decoder_feed(pcm, count);
        if (mode == DIGITAL_DMR) {
            uint8_t privacy[2];
            digital_dmr_privacy(privacy);
            clear_dmr |= privacy[0] == 1 || privacy[1] == 1;
        }
        size_t voice = digital_decoder_audio(output, 4096);
        samples += voice;
        for (size_t i = 0; i < voice; i++) if (output[i]) nonzero++;
    }
    fclose(recording);
    if (mode == DIGITAL_DMR) assert(clear_dmr);
    assert(samples >= 48000 && nonzero >= 24000);
    printf("Clear-call fixture produced %u samples of 48 kHz voice PCM (%u nonzero).\n", samples, nonzero);
}
