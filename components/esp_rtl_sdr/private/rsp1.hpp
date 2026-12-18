// SPDX-License-Identifier: GPL-2.0-or-later
// KSDR adaptation of Mirics register plans by Miroslav Slugen (C) 2013.
// See licenses/Mirics.md. No firmware upload, EEPROM or bias control.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace rsp1 {
constexpr unsigned factor(unsigned rate) {
    switch (rate) {
    case 256000: return 8;
    case 960000: case 1024000: return 2;
    case 1536000: case 2048000: case 2400000: return 1;
    default: return 0;
    }
}

struct Band { unsigned start, divisor, mode, gpio; };
inline Band band(unsigned hz) {
    constexpr Band bands[] = {
        {0,16,1,0xf580}, {50000000,32,2,0xf180}, {112000000,16,4,0xf580},
        {250000000,16,4,0xf480}, {261000000,8,6,0xf480},
        {404000000,4,8,0xf580}, {1000000000,2,16,0xf580}
    };
    Band selected = bands[0];
    for (auto b : bands) if (b.start <= hz) selected = b;
    return selected;
}

// The 1df7:2500 identity is shared. Only change the RF switch in
// bands with an unambiguous common tuner path. Never assert GPIO3.
inline unsigned route(unsigned hz, bool legacy) {
    const Band b = band(hz);
    if (!legacy && ((hz >= 55000000 && hz < 108000000) ||
                    (hz >= 420000000 && hz < 960000000))) return 0xf380;
    return b.gpio;
}

// write(reg, value) returns zero on success. Stop on the first USB error.
template<class Write> int adc(unsigned rate, unsigned gpio, Write write) {
    if (!factor(rate)) return -1;
    const unsigned clock = rate * factor(rate);
    unsigned div = 4;
    while (div < 16 && clock * div * 12 < 202000000) div += 2;
    const uint64_t vco = uint64_t(clock) * div * 12;
    const unsigned pll = ((vco << 21) + 24000000) / 48000000;
    const unsigned reg3 = 0x11003 | ((div/2-1)<<2) | ((pll>>20)<<7);
    // 252 signed 14-bit pairs per 1 KiB block, bulk burst of four blocks.
    const unsigned init[][2] = {{8,gpio},{5,12},{0,0x200},{2,0x4801},
                                {7,0xd4},{4,pll & 0xfffff},{3,reg3}};
    for (auto &r : init) if (int err = write(r[0],r[1])) return err;
    return 0;
}

template<class Write> int tune(unsigned hz, int ppm, unsigned rate, Write write, bool legacy=false, void (*settle)()=nullptr) {
    const Band b = band(hz);
    const int64_t lo = int64_t(hz) + (b.mode == 1 ? 120000000 : 0);
    const uint64_t vco = (lo + lo * ppm / 1000000) * b.divisor;
    // Fractional-N synthesizer, including 12-bit fine correction.
    constexpr unsigned modulus = 4095;
    const uint64_t word = (vco * modulus * 4096 + 48000000) / 96000000;
    const unsigned n = word / (modulus * 4096);
    if (n > 63) return -1;
    const unsigned frac = (word >> 12) % modulus;
    const unsigned bw = rate == 256000 ? 0 : rate <= 1024000 ? 2 : 3;
    const unsigned mode = 0x43400 | (b.mode<<4) | (bw<<14) | (b.mode == 1 ? 0xa00 : 0);
    const unsigned regs[] = {14, 0x2001f6,  3u | (unsigned(word & 4095)<<4), mode,
                             0x280005u | (modulus<<4), 2u | (frac<<4) | (n<<16)};
    if (int err = write(8,route(hz,legacy))) return err;
    // Wake the synthesizer before register 2 initiates the VCO band search.
    if (int err = write(9,mode)) return err;
    if (settle) settle();
    for (unsigned r : regs) if (int err = write(9,r)) return err;
    return 0;
}

template<class Write> int gain(int tenths, Write write) {
    // Relative slider. Keep RF stages enabled, vary baseband reduction.
    const unsigned reduction = tenths < 0 ? 32 : 59 - unsigned(tenths)/10;
    if (int err = write(9,0x8001 | (reduction<<4))) return err;
    return write(9,0x2001f6);
}

// In-place compaction. An incomplete USB block is never passed as I/Q.
struct Converter {
    unsigned expected = 0;
    bool synced = false;
    // 252_S16 packs 14 signed bits into each little-endian 16-bit word.
    // Ignore the upper two bits and keep precision through the decimator.
    static int unpack(const uint8_t *p) {
        return int(((p[0] | (p[1]<<8)) & 0x3fff) ^ 0x2000) - 8192;
    }
    int sum_i=0, sum_q=0;
    unsigned pending=0, shift=3, quiet_blocks=0;
    static uint8_t cu8(int value, unsigned bits) {
        const int x = 128 + ((value + (int(1u << bits) / 2)) >> bits);
        return x < 0 ? 0 : x > 255 ? 255 : x;
    }
    template<unsigned D> size_t convert(uint8_t *p, size_t bytes, unsigned &gaps) {
        size_t out=0;
        constexpr unsigned extra = D==8 ? 3 : D==2 ? 1 : 0;
        for (size_t block=0; block+1024<=bytes; block+=1024) {
            uint32_t addr;
            std::memcpy(&addr,p+block,4);
            if (synced && addr!=expected) {
                ++gaps;
                pending=0;
                sum_i=sum_q=0;
            }
            expected=addr+252;
            synced=true;
            // At 8:1 the last four pairs continue into the next block.
            unsigned peak=0;
            for (size_t k=block+16; k<block+1024; k+=4) {
                sum_i+=unpack(p+k);
                sum_q+=unpack(p+k+2);
                if (++pending!=D) continue;
                const unsigned ai=sum_i<0 ? -sum_i : sum_i;
                const unsigned aq=sum_q<0 ? -sum_q : sum_q;
                if (ai>peak) peak=ai;
                if (aq>peak) peak=aq;
                p[out++]=cu8(sum_i,shift+extra);
                p[out++]=cu8(sum_q,shift+extra);
                pending=0;
                sum_i=sum_q=0;
            }
            // Fast headroom recovery, slow gain increase with hysteresis.
            if (peak > (120u << (shift+extra)) && shift<6) {
                ++shift;
                quiet_blocks=0;
            } else if (shift && peak < (40u << (shift+extra))) {
                if (++quiet_blocks>=256) { --shift; quiet_blocks=0; }
            } else quiet_blocks=0;
        }
        return out;
    }
    size_t run(uint8_t *p, size_t bytes, unsigned rate, unsigned &gaps) {
        switch (factor(rate)) {
        case 8: return convert<8>(p,bytes,gaps);
        case 2: return convert<2>(p,bytes,gaps);
        case 1: return convert<1>(p,bytes,gaps);
        default: return 0;
        }
    }
};
}
