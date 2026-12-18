#include "rsp1.hpp"
#include "rtl_usb_guard.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
extern "C" {
#include "dsp.h"
}

static void replay(unsigned rate, radio_mode_t mode, int amplitude) {
    rsp1::Converter c;
    unsigned gaps=0, samples=0, valid=0, pos=0;
    radio_dsp_t dsp{};
    dsp_configure(&dsp, rate, mode, mode_bw[mode]);
    double re=0,im=0,energy=0;
    const double tau=6.283185307179586;
    for(unsigned b=0;b<260;++b) {
        uint8_t data[8192];
        int16_t pcm[4096];
        for(unsigned n=0;n<8;++n) {
            uint8_t *p=data+n*1024;
            memset(p,255,16);
            memcpy(p,&pos,4);
            for(unsigned k=16;k<1024;k+=4,++pos) {
                double t=double(pos)/(rate*rsp1::factor(rate));
                double phase=(mode==WFM ? 25.0 : 2.5)*cos(tau*1000*t);
                const unsigned i=lround(amplitude*cos(phase)) & 0x3fff;
                const unsigned q=lround(amplitude*sin(phase)) & 0x3fff;
                p[k]=i; p[k+1]=i>>8;
                p[k+2]=q; p[k+3]=q>>8;
            }
        }
        const size_t len=c.run(data,sizeof(data),rate,gaps);
        assert(len==4032/rsp1::factor(rate) && gaps==0);
        size_t count=dsp_receive(&dsp,data,len/2,pcm,-100);
        for(size_t j=0;j<count;++j,++samples) {
            if(b<120 || valid>=4800) continue;
            ++valid;
            re+=pcm[j]*cos(tau*1000*samples/48000);
            im+=pcm[j]*sin(tau*1000*samples/48000);
            energy+=double(pcm[j])*pcm[j];
        }
    }
    const double tone=2*(re*re+im*im)/(valid*energy);
    printf("RSP1 synthetic %u S/s -> 48 kHz %s amp=%d, 1 kHz tone energy %.2f%%\n",rate,mode_names[mode],amplitude,tone*100);
    assert(valid==4800 && tone>0.9);
    uint8_t shortbuf[1536]={};
    assert(c.run(shortbuf,1023,rate,gaps)==0);
    assert(c.run(shortbuf,1536,rate,gaps)==2*(252/rsp1::factor(rate)) && gaps==1);
}
int main() {
    const uint8_t words[]={0xff,0x1f,0,0x20,0xff,0xff,0,0xc0};
    assert(rsp1::Converter::unpack(words)==8191);
    assert(rsp1::Converter::unpack(words+2)==-8192);
    assert(rsp1::Converter::unpack(words+4)==-1);
    assert(rsp1::Converter::unpack(words+6)==0);
    rsp1::Converter split;
    unsigned lost=0;
    uint8_t raw[1024]={};
    assert(split.run(raw,1024,256000,lost)==62 && split.pending==4);
    memset(raw,0,sizeof(raw)); raw[0]=252;
    assert(split.run(raw,1024,256000,lost)==64 && split.pending==0 && !lost);
    for (unsigned hz : {99300000u,101400000u,101500000u,101600000u,101700000u,436355000u}) {
        for (bool legacy : {false,true}) {
            unsigned writes=0, gpio=0;
            static bool awake;
            awake=false;
            auto write=[&](unsigned reg,unsigned value) {
                if (!writes) {assert(reg==8); gpio=value;}
                if (writes==1) assert(reg==9 && !(value&15) && (value&0x400));
                if (writes>1) assert(awake);
                if (writes==7) assert(reg==9 && (value&15)==2);
                ++writes;
                return 0;
            };
            assert(!rsp1::tune(hz,0,1024000,write,legacy,[](){awake=true;}));
            assert(writes==8 && gpio==(legacy?(hz<108000000?0xf180u:0xf580u):0xf380u));
        }
    }
    assert(rsp1::route(145500000,false)==rsp1::route(145500000,true));
    puts("RF route A/B and synthesizer wake order passed for reported FM frequencies and 436.355 MHz");
    uint8_t cfg[]={9,2,34,0,1,1,0,128,0,9,4,0,0,0,255,0,0,0,9,4,0,3,1,255,0,0,0,7,5,129,2,0,2,0};
    assert(!rtl_usb::config_has_bulk_in(cfg,sizeof(cfg),129));
    assert(rtl_usb::config_has_bulk_in(cfg,sizeof(cfg),129,3));
    cfg[30]=1;
    assert(!rtl_usb::config_has_bulk_in(cfg,sizeof(cfg),129,3));
    for (unsigned rate : {256000,960000,1024000,1536000,2048000,2400000}) {
        unsigned regs[10]={};
        auto w=[&](unsigned r,unsigned v){assert(r<10 && v<0x1000000); regs[r]=v;return 0;};
        assert(!rsp1::adc(rate,0xf180,w));
        double multiplier=((regs[3]>>7)&31)*0.5+double(regs[4])/2097152;
        double adc=48000000*multiplier/(12*2*(1+((regs[3]>>2)&7)));
        assert(fabs(adc-rate*rsp1::factor(rate))<1);
        for (unsigned hz : {500000,7100000,98800000,145500000,260000000,280000000,436355000,1090000000,1766000000}) {
            unsigned tuner[16]={};
            auto tw=[&](unsigned r,unsigned v){if(r==9)tuner[v&15]=v;return w(r,v);};
            assert(!rsp1::tune(hz,0,rate,tw));
            double frac=((tuner[2]>>4)&4095)+(tuner[3]>>4)/4096.0;
            double lo=96000000*((tuner[2]>>16)+frac/((tuner[5]>>4)&4095))/rsp1::band(hz).divisor;
            assert(fabs(lo-hz-(hz<50000000?120000000:0))<2);
        }
        assert(regs[7]==0xd4 && ((regs[3]>>12)&15)==1);
        for (auto mode : {WFM,NFM}) for (int amplitude : {24,6400}) replay(rate,mode,amplitude);
    }
    int writes=0;
    assert(rsp1::adc(1024000,0xf180,[&](unsigned,unsigned){return ++writes==3?42:0;})==42 && writes==3);
}
