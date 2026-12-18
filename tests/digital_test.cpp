#include "digital.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static void append_dibit(unsigned dibit)
{
    static const int16_t levels[] = {4500,13500,-4500,-13500};
    int16_t pcm[10];
    for(auto &p : pcm) p = levels[dibit];
    digital_decoder_feed(pcm,10);
}

static void p25_test()
{
    assert(digital_decoder_reset(DIGITAL_P25));
    for (unsigned count=0; count<10; count++) {
        for(unsigned j=0;j<100;j++) append_dibit(j%4);
        const uint64_t sync=0x5575f5ff77ffull;
        for(int i=46;i>=0;i-=2) append_dibit((sync>>i)&3);
        // A published NAC 0x293, DUID 5 BCH word can also be regenerated from the air-interface polynomial.
        uint64_t scalar=0x2935ull<<47, rem=scalar;
        for(int i=15;i>=0;i--) if(rem&(1ull<<(i+47))) rem^=0xcd930bdd3b2bull<<i;
        uint64_t word=((scalar|rem)<<1)|1;
        for(int i=0;i<32;i++){
            if(i==11) append_dibit(3);
            append_dibit((word>>(62-2*i))&3);
        }
    }
    char text[191];
    assert(digital_decoder_metadata(text,sizeof(text)));
    assert(strstr(text,"NAC 0x293") && strstr(text,"DUID 0x5"));
    puts(text);
}

int main(int argc,char **argv)
{
    p25_test();
    if (argc == 1) return 0;
    assert(argc >= 4 && argc <= 7);
    const digital_mode_t mode[] = {DIGITAL_DMR,DIGITAL_DSTAR,DIGITAL_YSF,DIGITAL_NXDN96,DIGITAL_P25,DIGITAL_NXDN48};
    for(int i=1;i<argc;i++) {
        assert(digital_decoder_reset(mode[i-1]));
        FILE *f=fopen(argv[i],"rb");
        assert(f);
        int16_t samples[480];
        char text[191], last[191]={0};
        size_t len;
        while((len=fread(samples,sizeof(samples[0]),480,f))!=0) {
            if (mode[i-1] == DIGITAL_NXDN48) {
                // Exercise the half-rate symbol clock using the captured NXDN96 sequence.
                int16_t half_rate[960];
                for (size_t k=0;k<len;k++) half_rate[2*k]=half_rate[2*k+1]=samples[k];
                digital_decoder_feed(half_rate,2*len);
            } else digital_decoder_feed(samples,len);
            if(digital_decoder_metadata(text,sizeof(text))) snprintf(last,sizeof(last),"%s",text);
        }
        fclose(f);
        assert(last[0]);
        puts(last);
    }
}
