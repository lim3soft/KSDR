#include "digital.h"
extern "C" {
#include "dsp.h"
}

#include <cassert>
#include <cstdio>
#include <cstring>

int main(int argc, char **argv)
{
    if (argc != 3 || (std::strcmp(argv[1], "4800") && std::strcmp(argv[1], "9600"))) {
        std::fprintf(stderr, "Usage: %s 4800|9600 capture-at-256ksps.cu8\n", argv[0]);
        return 2;
    }

    const bool narrow = std::strcmp(argv[1], "4800") == 0;
    const digital_mode_t mode = narrow ? DIGITAL_NXDN48 : DIGITAL_NXDN96;
    FILE *capture = std::fopen(argv[2], "rb");
    assert(capture && digital_voice_available(mode) && digital_decoder_reset(mode));
    radio_dsp_t dsp;
    dsp_configure_4fsk(&dsp, 256000, narrow ? 6250 : 12500);

    uint8_t iq[8192];
    int16_t pcm[KSDR_DMR_PCM_CAPACITY];
    size_t frames = 0, samples = 0, nonzero = 0;
    while (size_t pairs = std::fread(iq, 2, sizeof(iq) / 2, capture)) {
        frames += pairs;
        const size_t count = dsp_receive(&dsp, iq, pairs, pcm, -100);
        digital_decoder_feed(pcm, count);
        const size_t voice = digital_decoder_audio(pcm, sizeof(pcm) / sizeof(*pcm));
        samples += voice;
        for (size_t i = 0; i < voice; ++i) nonzero += pcm[i] != 0;
    }
    assert(!std::ferror(capture));
    std::fclose(capture);

    char metadata[191];
    assert(samples && nonzero && digital_decoder_metadata(metadata, sizeof(metadata)));
    std::printf("NXDN %s | %.3f s RF | %zu PCM samples (%zu nonzero)\n%s\n",
                argv[1], frames / 256000.0, samples, nonzero, metadata);
}
