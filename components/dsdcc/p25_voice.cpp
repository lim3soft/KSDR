#include "dsd_decoder.h"
#define _MAIN
#include "p25_imbe_schedule.h"
#undef _MAIN

namespace DSDcc
{

static unsigned hamming_word(unsigned data)
{
    static const unsigned parity[6] = {14, 13, 11, 7, 3, 12};
    unsigned out = 0;
    for (unsigned i=0; i<6; ++i) if (data & (32u >> i)) out ^= parity[i];
    return (data << 4) | out;
}

static int hamming_symbol(const uint8_t *bits)
{
    unsigned raw = 0;
    for (unsigned i=0; i<5; ++i) raw = (raw << 2) | bits[i];
    for (unsigned data=0; data<64; ++data)
        if (__builtin_popcount(raw ^ hamming_word(data)) <= 1) return (int)data;
    return -1;
}

static unsigned multiply_gf64(unsigned a, unsigned b)
{
    unsigned result = 0;
    while (b) {
        if (b & 1) result ^= a;
        b >>= 1;
        a <<= 1;
        if (a & 64) a ^= 0x43; // x^6 + x + 1
    }
    return result;
}

static bool valid_ess(const uint8_t *ldu, unsigned &algorithm, unsigned &key)
{
    unsigned words[24];
    for (unsigned group=0; group<6; ++group) {
        const uint8_t *data = ldu + 144 + group * 92;
        for (unsigned i=0; i<4; ++i) {
            int decoded = hamming_symbol(data + 5*i);
            if (decoded < 0) return false;
            words[group*4+i] = (unsigned)decoded;
        }
    }
    // The shortened RS(24,16,9) word must pass all eight syndromes.
    unsigned root = 1;
    for (unsigned i=0; i<8; ++i) {
        root = multiply_gf64(root, 2);
        unsigned syndrome = 0;
        for (unsigned j=0; j<24; ++j) syndrome = multiply_gf64(syndrome, root) ^ words[j];
        if (syndrome) return false;
    }
    algorithm = (words[12] << 2) | (words[13] >> 4);
    key = ((words[13] & 15) << 12) | (words[14] << 6) | words[15];
    return true;
}

void DSDDecoder::processP25Voice()
{
    const unsigned dibit = m_dsdSymbol.getDibit();
    if (m_p25Status == 35) { m_p25Status = 0; return; }
    ++m_p25Status;
    m_p25Voice[m_p25VoiceSize++] = dibit;
    if (m_p25VoiceSize != sizeof(m_p25Voice)) return;

    if (m_p25Duid == 10) {
        unsigned alg = 0, key = 0;
        m_p25Clear = valid_ess(m_p25Voice, alg, key) && alg == 0x80 && key == 0;
        m_p25ClearAge = 0;
    }
    if (m_p25Clear) {
        for (unsigned i=0; i<sizeof(m_p25Voice); i++) m_p25Playing[i] = m_p25Voice[i];
        m_p25PlayIndex = 0;
        m_p25PlayDelay = 0;
    } else {
        m_p25PlayIndex = 9;
    }
    resetFrameSync();
}

void DSDDecoder::playP25VoiceSample()
{
    if (++m_p25ClearAge > 30000) m_p25Clear = false;
    if (m_p25PlayIndex >= 9) return;
    if (m_p25PlayDelay) { --m_p25PlayDelay; return; }
    static const unsigned offsets[] = {0,72,164,256,348,440,532,624,712};
    const uint8_t *voice = m_p25Playing + offsets[m_p25PlayIndex++];
    char codeword[8][23] = {};
    for (unsigned i=0; i<72; ++i) {
        codeword[iW[i]][iX[i]] = (voice[i] >> 1) & 1;
        codeword[iY[i]][iZ[i]] = voice[i] & 1;
    }
    m_mbeRate = DSDMBERate7200x4400;
    m_mbeDecoder1.processFrame(codeword, 0, 0);
    m_p25PlayDelay = 959; // one IMBE frame per 20 ms of discriminator input
}

} // namespace DSDcc
