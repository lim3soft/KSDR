/*
 * LoRa demodulator core adapted from dxlAPRS src/lorarx.c.
 * Copyright (C) Christian Rabler <oe5dxl@oevsv.at>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Original commit 10bec72314d8fbefc3316054bf737e0bfc06e3fa.
 */
#include "lorarx_core.h"
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define CORE_ALLOC(n) heap_caps_malloc(n, MALLOC_CAP_SPIRAM)
#else
#define CORE_ALLOC(n) malloc(n)
#endif

#define X2C_DIVR(a,b) ((b) != 0.0f ? (a)/(b) : (a))
#define X2C_MOVE(src,dst,len) memcpy(dst,src,len)
#define X2C_max_longint INT32_MAX
#define X2C_min_longint INT32_MIN
#define X2C_max_longcard UINT32_MAX
#define X2C_max_real FLT_MAX
#define X2C_IN(i,n,a) ((uint32_t)(i)<(uint32_t)(n) && (((a)>>(i))&1u))
static uint32_t X2C_LSH(uint32_t a, int width, int n)
{
    if (n >= width || n <= -width) return 0;
    uint32_t mask = width == 32 ? UINT32_MAX : (1u << width) - 1u;
    return (n < 0 ? a >> -n : a << n) & mask;
}
static uint32_t X2C_TRUNCC(double x, uint32_t min, uint32_t max)
{
    if (!(x > min)) return min;
    return x >= max ? max : (uint32_t)x;
}
static int32_t X2C_TRUNCI(double x, int32_t min, int32_t max)
{
    if (!isfinite(x) || x < min) return min;
    return x >= max ? max : (int32_t)x;
}
// The removed console and raw-I/Q dump paths remain compile-time dead.
#define verb2 0
#define verb 0
#define binsview 0
#define nomultipath 0
#define nocrcfec 0
#define nofec 0
#define isize 0
#define outdechirped (-1)
#define osi_WrBin(...) ((void)0)
#define osi_WrStr(...) ((void)0)
#define osi_WrStrLn(...) ((void)0)
#define osic_WrINT32(...) ((void)0)
#define osic_WrFixed(...) ((void)0)
#define WrHex(...) ((void)0)
#define WrHexCap(...) ((void)0)
static void aprsstr_Append(char *out, size_t capacity, const char *in, size_t size)
{
    size_t n = strlen(out);
    if (n + 1 >= capacity) return;
    size_t take = size - 1 < capacity - n - 1 ? size - 1 : capacity - n - 1;
    memcpy(out + n, in, take);
    out[n + take] = 0;
}
struct Complex;


struct Complex {
   float Re;
   float Im;
};


struct CB {
   struct Complex * Adr;
   size_t Len0;
};

typedef struct CB * pCB;

struct BIN;


struct BIN {
   float sharpness;
   float lev;
   float freq;
};

struct BINS;


struct BINS {
   struct BIN b[4];
   float noise;
   float splt;
   uint32_t halfnoisc;
   int32_t fecnbr;
};

typedef uint8_t NIBBBLOCK[12];

typedef uint8_t NIBBS[523];

enum STATES {lorarx_sSLEEP, lorarx_sHUNT, lorarx_sSYNRAW, lorarx_sID, lorarx_sREV1, lorarx_sREV2, lorarx_sDATA};


typedef struct BINS BINTAB[8];

struct FFRAME;


struct FFRAME {
   BINTAB bintab;
   NIBBS nibbs;
   char fecinfo[96];
   NIBBBLOCK oneerr;
   uint32_t chirpc;
   uint32_t nibbc;
   uint32_t crfromhead;
   uint32_t dlen;
   uint32_t idfound;
   uint32_t cnt;
   uint32_t dcnt;
   uint32_t txdel;
   uint32_t jp;
   uint32_t cfgsf;
   uint32_t cfgcr;
   uint32_t synfilter;
   uint32_t timeout;
   uint32_t cfgdatalen;
   uint32_t iqread;
   uint32_t label;
   uint32_t fp;
   uint32_t fasecorrs;
   uint32_t oneerrs;
   uint32_t fecbits;
   float fc;
   float fci;
   float fcstart;
   float fcfix;
   float sigsum;
   float sigmin;
   float sigmax;
   float noissum;
   float noismax;
   float noismin;
   float eye;
   float lastbin;
   float lastsq;
   float afcspeed;
   float datasquelch;
   float dataratecorr;
   char optimize;
   char withhead;
   char withcrc;
   char implicitcrc;
   char nodcdlost;
   char udpcrcok;
   char invertiq;
   char ax25long;
   char done;
   int32_t df;
   uint8_t state;
   uint32_t ipnumraw;
   uint32_t udprawport;
   uint32_t ipnum;
   uint32_t udpport;
   char udp2;
   char axjoin;
   char axpart[255];
};


static struct {
    struct Complex ring[8192], fft[4096], scratch[4096];
    float amp[4096], dds[65536];
} *buffers;
static struct FFRAME frame_state;
static struct CB fft_view;
static pCB fftbufs[13];
static uint32_t iqwrite, bwnum;
static float SINTAB[25];
static lorarx_packet_t packet;
#define DDS (buffers->dds)
#define iqbuf (buffers->ring)
static float lim(float x, float max0)
{
   if (x>max0) return max0;
   if (x<-max0) return -max0;
   return x;
} /* end lim() */


static float ftrunc(float x)
{
   if (x<0.0f) return (-1.0f)-(float)(uint32_t)X2C_TRUNCC(-x,0UL,X2C_max_longcard);
   return (float)(uint32_t)X2C_TRUNCC(x,0UL,X2C_max_longcard);
} /* end ftrunc() */


static float fsign(float x)
{
   if (x<0.0f) return (-1.0f);
   return 1.0f;
} /* end fsign() */


static float flmin(float x, float min0)
{
   if (x<min0) return x;
   return min0;
} /* end flmin() */


static float flmax(float x, float max0)
{
   if (x<max0) return max0;
   return x;
} /* end flmax() */


static float CABS(struct Complex X)
{
   return (float)sqrt((double)(X.Re*X.Re+X.Im*X.Im));
} /* end CABS() */


static float ln0(float x)
{
   if (x<=0.0f) return 0.0f;
   return (float)log((double)x);
} /* end ln0() */


static float freqmod(float d, int32_t max0)
{
   float m;
   float h;
   m = (float)max0;
   h = m*0.5f;
   if (d>h) return d-m;
   if (d<-h) return d+m;
   return d;
} /* end freqmod() */

/* abs difference a-b in cycle */
/*------ fft */
/*-not level correct fft and dc part same level */

static void buttf(struct Complex * R, struct Complex * A, struct Complex * B)
{
   struct Complex h;
   h.Re = A->Re*B->Re-A->Im*B->Im;
   h.Im = A->Re*B->Im+A->Im*B->Re;
   B->Re = R->Re-h.Re;
   B->Im = R->Im-h.Im;
   R->Re = R->Re+h.Re;
   R->Im = R->Im+h.Im;
} /* end buttf() */


static void Transform(struct Complex feld[], uint32_t feld_len, uint32_t logsize, char INVERS)
{
   uint32_t n2;
   uint32_t ri;
   uint32_t N;
   uint32_t id;
   uint32_t idd2;
   uint32_t z;
   uint32_t j1;
   uint32_t i0;
   struct Complex wcpx;
   struct Complex h;
   float sko;
   float sn;
   float cs;
   float sk;
   float r;
   float ck;
   struct Complex * anonym;
   uint32_t tmp;
   uint32_t tmp0;
   N = (uint32_t)(1UL<<logsize);
   /*bitrev*/
   ri = 1UL;
   n2 = N/2UL;
   tmp = N-1UL;
   i0 = 1UL;
   if (i0<=tmp) for (;; i0++) {
      if (i0<ri) {
         h = feld[ri-1UL];
         feld[ri-1UL] = feld[i0-1UL];
         feld[i0-1UL] = h;
      }
      j1 = n2;
      while (j1<ri) {
         ri -= j1;
         j1 = j1/2UL;
      }
      ri += j1;
      if (i0==tmp) break;
   } /* end for */
   /*bitrev*/
   idd2 = 1UL;
   sko = 0.0f;
   tmp = logsize;
   z = 1UL;
   if (z<=tmp) for (;; z++) {
      id = 2UL*idd2;
      sk = sko;
      /*    sko:=sin(wk); */
      sko = SINTAB[z];
      if (INVERS) sko = -sko;
      ck = 2.0f*sko*sko;
      r = -(2.0f*ck);
      cs = 1.0f;
      sn = 0.0f;
      i0 = 0UL;
      while (i0<N) {
         h = feld[i0+idd2];
         { /* with */
            struct Complex * anonym = &feld[i0];
            feld[i0+idd2].Re = anonym->Re-h.Re;
            feld[i0+idd2].Im = anonym->Im-h.Im;
            anonym->Re = anonym->Re+h.Re;
            anonym->Im = anonym->Im+h.Im;
         }
         i0 += id;
      }
      if (z!=1UL) {
         tmp0 = idd2-1UL;
         j1 = 1UL;
         if (j1<=tmp0) for (;; j1++) {
            ck = r*cs+ck;
            cs = cs+ck;
            sk = r*sn+sk;
            sn = sn+sk;
            wcpx.Re = cs;
            wcpx.Im = sn;
            i0 = j1;
            while (i0<N) {
               buttf(&feld[i0], &wcpx, &feld[i0+idd2]);
               i0 += id;
            }
            if (j1==tmp0) break;
         } /* end for */
      }
      idd2 = id;
      if (z==tmp) break;
   } /* end for */
/*------ fft */
} /* end Transform() */


static void MakeDDS(void)
{
   uint32_t i0;
   float r;
   r = 9.5873799240112E-5f;
   for (i0 = 0UL; i0<=65535UL; i0++) {
      DDS[i0] = (float)sin((double)((float)i0*r));
   } /* end for */
} /* end MakeDDS() */

static uint32_t _cnst[10] = {64UL,48UL,32UL,24UL,16UL,12UL,8UL,4UL,2UL,1UL};

static float baud(uint32_t sf, uint32_t bwnum0)
{
   return X2C_DIVR(5.E+5f,(float)(_cnst[bwnum0]*(uint32_t)(1UL<<sf)));
} /* end baud() */


static void frameout(struct FFRAME *frame, const char *fec, uint32_t fec_len, char has_crc,
                     char crc_ok, char incomplete, char optimize, uint32_t cr, char *bytes,
                     uint32_t capacity)
{
    if (incomplete || !frame->dlen || frame->dlen > 255 || frame->dlen >= capacity ||
        frame->nibbc / 2 < frame->dlen + (has_crc ? 2u : 0u) || (has_crc && !crc_ok)) return;
    memcpy(packet.bytes, bytes, frame->dlen);
    packet.length = (uint8_t)frame->dlen;
    packet.sync_word = (uint8_t)frame->idfound;
    packet.has_crc = has_crc;
}
static void deint(uint32_t sf, uint32_t cr, const uint16_t rb[], uint32_t rb_len, uint8_t hb[],
                uint32_t hb_len)
{
   uint32_t j1;
   uint32_t i0;
   uint32_t tmp;
   uint32_t tmp0;
   memset((char *)hb,(char)0,hb_len);
   tmp = sf-1UL;
   j1 = 0UL;
   if (j1<=tmp) for (;; j1++) {
      tmp0 = cr-1UL;
      i0 = 0UL;
      if (i0<=tmp0) for (;; i0++) {
         if (X2C_IN(j1,16,rb[i0])) hb[(j1+i0)%sf] |= (1U<<i0);
         if (i0==tmp0) break;
      } /* end for */
      if (j1==tmp) break;
   } /* end for */
} /* end deint() */


static uint32_t crc(const char b[], uint32_t b_len, uint32_t from, uint32_t len, uint32_t ini)
{
   int32_t ic;
   int32_t i0;
   uint16_t poli;
   uint16_t crc0;
   uint8_t d;
   int32_t tmp;
   crc0 = (uint16_t)ini;
   poli = 0x1021U;
   tmp = (int32_t)len-1L;
   i0 = (int32_t)from;
   if (i0<=tmp) for (;; i0++) {
      d = (uint8_t)(uint8_t)b[i0];
      for (ic = 0L; ic<=7L; ic++) {
         if (((0x8000U & crc0)!=0)!=X2C_IN(7L-ic,8,d)) crc0 = X2C_LSH(crc0,16,1)^poli;
         else crc0 = X2C_LSH(crc0,16,1);
      } /* end for */
      if (i0==tmp) break;
   } /* end for */
   return (uint32_t)(uint16_t)crc0;
} /* end crc() */


static char headcrc(const uint8_t b[], uint32_t b_len)
{
   return (X2C_LSH(b[3UL],8,4)&0x10U|b[4UL]&0xFU)==((X2C_LSH(b[0UL],8,1)^X2C_LSH(b[0UL],8,2)^X2C_LSH(b[0UL],8,
                3)^X2C_LSH(b[0UL],8,4))&0x10U|(b[0UL]^b[1UL]^X2C_LSH(b[1UL],8,1)^X2C_LSH(b[1UL],8,2)^X2C_LSH(b[2UL],8,
                3))&0x8U|(b[0UL]^X2C_LSH(b[1UL]^b[2UL],8,-1)^X2C_LSH(b[1UL],8,2)^X2C_LSH(b[2UL],8,
                1))&0x4U|(b[0UL]^b[2UL]^X2C_LSH(b[1UL]^b[2UL],8,-1)^X2C_LSH(b[1UL]^b[2UL],8,
                1))&0x2U|(b[0UL]^b[2UL]^X2C_LSH(b[1UL]^b[2UL],8,-1)^X2C_LSH(b[2UL],8,-3)^X2C_LSH(b[2UL],8,-2))&0x1U);
} /* end headcrc() */


static void trycrc(NIBBS nibbs, const uint8_t e[], uint32_t e_len, uint32_t * ec, uint32_t * try0,
                uint32_t sf)
/* if only 1 block has false parity, modify 1 of 4 chirps to parity ok until good crc */
{
   if (*ec >= 523 || sf > 523 - *ec) {
      *try0 = 4;
      return;
   }
   uint32_t i0;
   uint32_t tmp;
   tmp = sf-1UL;
   i0 = 0UL;
   if (i0<=tmp) for (;; i0++) {
      nibbs[*ec+i0] = e[i0]&0xFU;
      if ((0x80U & e[i0])==0) nibbs[*ec+i0] = nibbs[*ec+i0]^(1U<<*try0);
      if (i0==tmp) break;
   } /* end for */
   ++*try0;
} /* end trycrc() */

static uint8_t _cnst2[256] = {128U,192U,192U,3U,192U,5U,6U,135U,192U,9U,10U,139U,12U,141U,142U,15U,128U,1U,2U,199U,4U,
                199U,199U,135U,8U,137U,138U,11U,140U,13U,14U,199U,128U,1U,2U,131U,4U,133U,206U,7U,8U,137U,206U,11U,206U,
                13U,142U,206U,0U,201U,130U,3U,132U,5U,6U,135U,201U,137U,10U,201U,12U,201U,142U,15U,128U,1U,2U,203U,4U,
                133U,134U,7U,8U,203U,203U,139U,140U,13U,14U,203U,0U,129U,130U,3U,204U,5U,6U,135U,204U,9U,10U,139U,140U,
                204U,204U,15U,0U,197U,130U,3U,197U,133U,6U,197U,136U,9U,10U,139U,12U,197U,142U,15U,194U,1U,130U,194U,4U,
                133U,194U,7U,8U,137U,194U,11U,140U,13U,14U,143U,128U,1U,2U,131U,4U,205U,134U,7U,8U,205U,138U,11U,205U,
                141U,14U,205U,0U,129U,202U,3U,132U,5U,6U,135U,202U,9U,138U,202U,12U,141U,202U,15U,0U,195U,195U,131U,
                132U,5U,6U,195U,136U,9U,10U,195U,12U,141U,142U,15U,196U,1U,2U,131U,132U,196U,196U,7U,8U,137U,138U,11U,
                196U,13U,14U,143U,0U,129U,198U,3U,198U,5U,134U,198U,136U,9U,10U,139U,12U,141U,198U,15U,193U,129U,2U,
                193U,4U,193U,134U,7U,8U,193U,138U,11U,140U,13U,14U,143U,200U,1U,2U,131U,4U,133U,134U,7U,136U,200U,200U,
                11U,200U,13U,14U,143U,0U,129U,130U,3U,132U,5U,6U,207U,136U,9U,10U,207U,12U,207U,207U,143U};
static uint8_t _cnst1[128] = {128U,192U,192U,131U,192U,205U,134U,135U,192U,205U,138U,139U,205U,141U,142U,205U,128U,
                129U,202U,199U,132U,199U,199U,135U,202U,137U,138U,202U,140U,141U,202U,199U,128U,195U,195U,131U,132U,
                133U,206U,195U,136U,137U,206U,195U,206U,141U,142U,206U,196U,201U,130U,131U,132U,196U,196U,135U,201U,
                137U,138U,201U,196U,201U,142U,143U,128U,129U,198U,203U,198U,133U,134U,198U,136U,203U,203U,139U,140U,
                141U,198U,203U,193U,129U,130U,193U,204U,193U,134U,135U,204U,193U,138U,139U,140U,204U,204U,143U,200U,
                197U,130U,131U,197U,133U,134U,197U,136U,200U,200U,139U,200U,197U,142U,143U,194U,129U,130U,194U,132U,
                133U,194U,207U,136U,137U,194U,207U,140U,207U,207U,143U};
static uint8_t _cnst0[64] = {128U,1U,2U,3U,4U,5U,134U,7U,8U,9U,10U,139U,12U,141U,14U,15U,0U,129U,2U,3U,4U,5U,6U,135U,
                8U,9U,138U,11U,140U,13U,14U,15U,0U,1U,2U,131U,4U,133U,6U,7U,136U,9U,10U,11U,12U,13U,142U,15U,0U,1U,130U,
                3U,132U,5U,6U,7U,8U,137U,10U,11U,12U,13U,14U,143U};

static void chkhamm(NIBBBLOCK hn, uint32_t cr, uint32_t sf, char * hamok, char * hamcorr)
{
   uint8_t s;
   uint8_t b;
   uint32_t i0;
   uint32_t tmp;
   *hamok = 1;
   *hamcorr = 0;
   if (cr>=5UL) {
      tmp = sf-1UL;
      i0 = 0UL;
      if (i0<=tmp) for (;; i0++) {
         /* repair bits */
         s = hn[i0];
         if (cr==5UL) {
            if ((0x1U & (s^X2C_LSH(s,8,-1)^X2C_LSH(s,8,-2)^X2C_LSH(s,8,-3)^X2C_LSH(s,8,-4)))==0) {
               hn[i0] |= 0x80U;
            }
         }
         else {
            b = (uint8_t)s;
            if (cr==6UL) b = _cnst0[b];
            else if (cr==7UL) b = _cnst1[b];
            else b = _cnst2[b];
            hn[i0] = (uint8_t)b;
            if ((0x40U & hn[i0])) *hamcorr = 1;
         }
         if ((0x80U & hn[i0])==0) *hamok = 0;
         if (i0==tmp) break;
      } /* end for */
   }
} /* end chkhamm() */


static uint16_t gray(uint16_t x)
{
   return x^X2C_LSH(x,16,-1);
} /* end gray() */

/*
PROCEDURE fecneighbour(VAR bintab:BINTAB; cr,sf:CARDINAL);
VAR i,j, j1, j2, m, fi, n1, n2:CARDINAL;
    c,c1,c2:SET16;
    f:REAL;
    d0,d1,d2:ARRAY[0..7] OF SET16;
    hn0,hn1,hn2,hnh:NIBBBLOCK;
    dir:ARRAY[0..7] OF INTEGER;
    hamok, hamcorr:BOOLEAN;
    binh:BINTAB;
BEGIN
  binh:=bintab;
  m:=CAST(CARDINAL,BITSET{sf});
  FOR i:=0 TO cr-1 DO
    f:=bintab[i].b[0].freq;
    fi:=TRUNC(f);
    bintab[i].b[0].bn:=fi;
    c1:=CAST(SET16,(fi+1) MOD m);
    c2:=CAST(SET16,(fi+m-1) MOD m);
    dir[i]:=1;
    IF f-FLOAT(fi)<0.5 THEN c:=c1; c1:=c2; c2:=c; dir[i]:=-1 END;
    c:=CAST(SET16, fi);
    d0[i]:=gray(c);  
    d1[i]:=gray(c)/gray(c1);
    d2[i]:=gray(c)/gray(c2);

WrInt(CAST(CARDINAL,c),4); WrStr(" ");
FOR j:=0 TO sf-1 DO WrInt(ORD(j IN d0[i]),1) END; WrStr(" ");
FOR j:=0 TO sf-1 DO WrInt(ORD(j IN d1[i]),1) END; WrStr(" ");
FOR j:=0 TO sf-1 DO WrInt(ORD(j IN d2[i]),1) END; WrStr(" ");
WrStrLn("");

  END; 
  deint(sf, cr, d0, hn0);
  deint(sf, cr, d1, hn1);
  deint(sf, cr, d2, hn2);

FOR i:=0 TO sf-1 DO
 FOR j:=0 TO cr-1 DO
   WrInt(ORD(j IN hn1[i]),1);
 END;
 WrStr("-");
END;
WrStrLn("");
FOR i:=0 TO sf-1 DO
 FOR j:=0 TO cr-1 DO
   WrInt(ORD(j IN hn2[i]),1);
 END;
 WrStr("+");
END;
WrStrLn("");

  hnh:=hn0;
  chkhamm(hnh, cr, sf, hamok, hamcorr);

FOR i:=0 TO sf-1 DO WrInt(ORD(7 IN hnh[i]),1) END; WrStrLn("=errs");
WrInt(ORD(hamok),1); WrStrLn("=ok1 ");
  FOR i:=0 TO sf-1 DO
    n1:=0;
    n2:=0;
    IF NOT (7 IN hnh[i]) THEN
      FOR j:=0 TO cr-1 DO
        IF j IN hn1[i] THEN INC(n1); j1:=j END;
        IF j IN hn2[i] THEN INC(n2); j2:=j END;
      END;
--      IF (n1=1) & (n2<=1) THEN 
      IF ((n1=1) OR (n1=2)) & (n2<=1) THEN 
        bintab[j1].b[0].bn:=VAL(CARDINAL, VAL(INTEGER, bintab[j1].b[0].bn+m)+dir[j1]) MOD m;
        bintab[j1].b[0].freq:=FLOAT(bintab[j1].b[0].bn)+0.5;
        hn0[i]:=hn0[i]/SET8{j1};
WrInt(i,3); WrInt(dir[j1],3);WrInt(j1,3);WrStr("b1 ");
--      ELSIF (n1=0) & (n2=1) THEN
      ELSIF (n1=0) & ((n2=1) OR (n2=1)) THEN
        bintab[j2].b[0].bn:=VAL(CARDINAL, VAL(INTEGER, bintab[j2].b[0].bn+m)+dir[j2]) MOD m;
        bintab[j2].b[0].freq:=FLOAT(bintab[j2].b[0].bn)+0.5;
        hn0[i]:=hn0[i]/SET8{j2};
WrInt(i,3); WrInt(dir[j2],3);WrInt(j2,3);WrStr("b2 ");
      END;
    END;
  END; 
  chkhamm(hn0, cr, sf, hamok, hamcorr);
  IF NOT hamok THEN bintab:=binh END;
WrInt(ORD(hamok),1); WrStrLn("=ok2 --------------------");

END fecneighbour;
*/

static void fecneighbour(BINTAB bintab, uint32_t cr, uint32_t sf)
{
   uint32_t n2;
   uint32_t n1;
   uint32_t fi;
   uint32_t m;
   uint32_t j2;
   uint32_t j1;
   uint32_t j3;
   uint32_t i0;
   uint16_t c2;
   uint16_t c1;
   uint16_t c;
   float f;
   uint16_t d2[8];
   uint16_t d1[8];
   uint16_t d0[8];
   NIBBBLOCK hnh;
   NIBBBLOCK hn2;
   NIBBBLOCK hn1;
   NIBBBLOCK hn0;
   char hamcorr;
   char hamok;
   BINTAB binh;
   uint32_t tmp;
   uint32_t tmp0;
   memcpy(binh,bintab,sizeof(BINTAB));
   m = (uint32_t)(1UL<<sf);
   tmp = cr-1UL;
   i0 = 0UL;
   if (i0<=tmp) for (;; i0++) {
      f = bintab[i0].b[0U].freq;
      fi = (uint32_t)X2C_TRUNCC(f,0UL,X2C_max_longcard);
      c1 = (uint16_t)((fi+1UL)%m);
      c2 = (uint16_t)(((fi+m)-1UL)%m);
      c = (uint16_t)fi;
      d0[i0] = gray(c);
      d1[i0] = gray(c)^gray(c1);
      d2[i0] = gray(c)^gray(c2);
      if (i0==tmp) break;
   } /* end for */
   /*
   WrInt(CAST(CARDINAL,c),4); WrStr(" ");
   FOR j:=0 TO sf-1 DO WrInt(ORD(j IN d0[i]),1) END; WrStr(" ");
   FOR j:=0 TO sf-1 DO WrInt(ORD(j IN d1[i]),1) END; WrStr(" ");
   FOR j:=0 TO sf-1 DO WrInt(ORD(j IN d2[i]),1) END; WrStr(" ");
   WrStrLn("");
   */
   deint(sf, cr, d0, 8ul, hn0, 12ul);
   deint(sf, cr, d1, 8ul, hn1, 12ul);
   deint(sf, cr, d2, 8ul, hn2, 12ul);
   /*
   FOR i:=0 TO sf-1 DO
    FOR j:=0 TO cr-1 DO
      WrInt(ORD(j IN hn0[i]),1);
    END;
    WrStr(".");
   END;
   WrStrLn("");
   FOR i:=0 TO sf-1 DO
    FOR j:=0 TO cr-1 DO
      WrInt(ORD(j IN hn1[i]),1);
    END;
    WrStr("-");
   END;
   WrStrLn("");
   FOR i:=0 TO sf-1 DO
    FOR j:=0 TO cr-1 DO
      WrInt(ORD(j IN hn2[i]),1);
    END;
    WrStr("+");
   END;
   WrStrLn("");
   */
   memcpy(hnh,hn0,12u);
   chkhamm(hnh, cr, sf, &hamok, &hamcorr);
   /*
   FOR i:=0 TO sf-1 DO WrInt(ORD(7 IN hnh[i]),1) END; WrStrLn("=errs");
   WrInt(ORD(hamok),1); WrStrLn("=ok1 ");
   */
   tmp = sf-1UL;
   i0 = 0UL;
   if (i0<=tmp) for (;; i0++) {
      n1 = 0UL;
      n2 = 0UL;
      if ((0x80U & hnh[i0])==0) {
         /* wrong hamm column */
         tmp0 = cr-1UL;
         j3 = 0UL;
         if (j3<=tmp0) for (;; j3++) {
            if (X2C_IN(j3,8,hn1[i0])) {
               ++n1;
               j1 = j3;
            }
            if (X2C_IN(j3,8,hn2[i0])) {
               ++n2;
               j2 = j3;
            }
            if (j3==tmp0) break;
         } /* end for */
         if (n1==1UL) {
            bintab[j1].b[0U].freq = (float)((uint32_t)((int32_t)((uint32_t)X2C_TRUNCC(bintab[j1].b[0U].freq,
                0UL,X2C_max_longcard)+m)+1L)%m)+0.5f;
            hn0[i0] = hn0[i0]^(1U<<j1);
            bintab[j1].fecnbr = 1L;
         }
         else if (n2==1UL) {
            bintab[j2].b[0U].freq = (float)((uint32_t)((int32_t)((uint32_t)X2C_TRUNCC(bintab[j2].b[0U].freq,
                0UL,X2C_max_longcard)+m)-1L)%m)+0.5f;
            hn0[i0] = hn0[i0]^(1U<<j2);
            bintab[j2].fecnbr = -1L;
         }
      }
      if (i0==tmp) break;
   } /* end for */
   /*WrInt(i,3); WrInt(j2,3);WrStr("b2 "); */
   /*
   FOR i:=0 TO sf-1 DO
    FOR j:=0 TO cr-1 DO
      WrInt(ORD(j IN hn0[i]),1);
    END;
    WrStr(":");
   END;
   WrStrLn("");
   */
   chkhamm(hn0, cr, sf, &hamok, &hamcorr);
   if (!hamok) memcpy(bintab,binh,sizeof(BINTAB));
/*WrInt(ORD(hamok),1); WrStrLn("=ok2 --------------------"); */
} /* end fecneighbour() */

/*
PROCEDURE fecneighbour(VAR bintab:BINTAB; cr,sf:CARDINAL);


  PROCEDURE bitnum(b:SET16):CARDINAL;
  VAR i:CARDINAL;
  BEGIN
    i:=0;
    WHILE NOT (i IN b) DO INC(i) END;
    RETURN i
  END bitnum;

  PROCEDURE ffrac(x:REAL):REAL;
  BEGIN RETURN x-FLOAT(TRUNC(x))-0.5 END ffrac;


VAR i,j, n, fi, m:CARDINAL;
    bi:INTEGER;
    s:SET16;
    f:REAL;
    d:ARRAY[0..7] OF SET16;
    hn,hnh:NIBBBLOCK;
    hamok, hamcorr, done:BOOLEAN;
    le, ri:ARRAY[0..7] OF INTEGER;
    df:ARRAY[0..1] OF REAL;
    sy:ARRAY[0..1] OF CARDINAL;
BEGIN
  m:=CAST(CARDINAL,BITSET{sf});
  FOR i:=0 TO cr-1 DO
    d[i]:=gray(CAST(SET16, TRUNC(bintab[i].b[0].freq)));
    f:=bintab[i].b[0].freq;
    fi:=TRUNC(f);
    s:=gray(CAST(SET16,fi));
    le[i]:=(bitnum(s/gray(CAST(SET16,(fi+m-1) MOD m)))+i) MOD sf;
    ri[i]:=(bitnum(s/gray(CAST(SET16,(fi+1) MOD m)))+i) MOD sf;     (* and deint *)
  END;
  deint(sf, cr, d, hn);
  hnh:=hn;
  chkhamm(hnh, cr, sf, hamok, hamcorr);

  IF NOT hamok THEN    (* check for 1 parity bit for 1 left/right error *)
    REPEAT
      done:=TRUE; 
      FOR i:=0 TO cr-1 DO
        bi:=le[i];
        IF bi>=0 THEN
          n:=0;
          FOR j:=0 TO cr-1 DO
            IF bi=le[j] THEN INC(n) END;
            IF bi=ri[j] THEN INC(n) END;
          END;
          IF n=1 THEN
            IF 7 IN hnh[bi] THEN le[i]:=-1 ELSE 
              IF ri[i]>=0 THEN ri[i]:=-1 END;
              hn[bi]:=hn[bi]/SET8{i};
              le[i]:=-2;
              done:=FALSE;
            END;
          END; 
        END;
        bi:=ri[i]; 
        IF bi>=0 THEN
          n:=0;
          FOR j:=0 TO cr-1 DO
            IF bi=ri[j] THEN INC(n) END;
            IF bi=le[j] THEN INC(n) END;
          END;
          IF n=1 THEN
            IF 7 IN hnh[bi] THEN ri[i]:=-1 ELSE
              IF le[i]>=0 THEN le[i]:=-1 END;
              hn[bi]:=hn[bi]/SET8{i};
              ri[i]:=-2;
              done:=FALSE;
            END;
          END;
        END;
      END;
WrStr(".");
    UNTIL done;
    chkhamm(hn, cr, sf, hamok, hamcorr);

    IF NOT hamok THEN (* check double false chirps if one of it is best for swap *)
WrStr(" nothamok ");

      FOR i:=0 TO sf-1 DO
        IF NOT (7 IN hn[i]) THEN 

WrStr(" hamerr=");WrInt(i,3); WrStrLn("");
          n:=0; 
          FOR j:=0 TO cr-1 DO
            IF (le[j]=VAL(INTEGER,i)) & (n<=1) THEN
              df[n]:=ffrac(bintab[j].b[0].freq);
              sy[n]:=j;
              INC(n);
WrStr(" le=");WrInt(j,3);
            END;
            IF (ri[j]=VAL(INTEGER,i)) & (n<=1) THEN
              df[n]:=-ffrac(bintab[j].b[0].freq);
              sy[n]:=j;
              INC(n);
WrStr(" ri=");WrInt(j,3);
            END;
          END;

IF n=2 THEN WrStr(" twosym "); WrInt(i,3); WrInt(sy[0],2); WrInt(sy[1],2); 
WrStr("  "); WrFixed(df[0],3,1); WrStr("  "); WrFixed(df[1],3,1);  WrStrLn(""); END;

          IF (n=2) & (ABS(df[0]-df[1])>=0.25) THEN
            hn[i]:=hn[i]/SET8{sy[ORD(df[0]>df[1])]};
WrStr(" best fit "); WrInt(sy[ORD(df[0]>df[1])],1); WrStrLn("");
          END;            
        END; 
      END;
    END;


WrStr("biterr:");
FOR i:=0 TO cr-1 DO WrInt(le[i],5); WrInt(ri[i],4) END;
WrStrLn("");
FOR i:=0 TO 7 DO
  FOR j:=0 TO sf-1 DO WrInt(ORD(i IN hn[j]),1) END;    
  WrStrLn("");
END;
WrStrLn("");
      done:=TRUE;


(*
      bintab[i].b[0].bn:=(bintab[i].b[0].bn+m-1) MOD m;
      bintab[i].b[0].freq:=FLOAT(bintab[i].b[0].bn)+0.5;
*)

  END;
END fecneighbour;
*/
static uint8_t _cnst3[255] = {255U,254U,252U,248U,240U,225U,194U,133U,11U,23U,47U,94U,188U,120U,241U,227U,198U,141U,
                26U,52U,104U,208U,160U,64U,128U,1U,2U,4U,8U,17U,35U,71U,142U,28U,56U,113U,226U,196U,137U,18U,37U,75U,
                151U,46U,92U,184U,112U,224U,192U,129U,3U,6U,12U,25U,50U,100U,201U,146U,36U,73U,147U,38U,77U,155U,55U,
                110U,220U,185U,114U,228U,200U,144U,32U,65U,130U,5U,10U,21U,43U,86U,173U,91U,182U,109U,218U,181U,107U,
                214U,172U,89U,178U,101U,203U,150U,44U,88U,176U,97U,195U,135U,15U,31U,62U,125U,251U,246U,237U,219U,183U,
                111U,222U,189U,122U,245U,235U,215U,174U,93U,186U,116U,232U,209U,162U,68U,136U,16U,33U,67U,134U,13U,27U,
                54U,108U,216U,177U,99U,199U,143U,30U,60U,121U,243U,231U,206U,156U,57U,115U,230U,204U,152U,49U,98U,197U,
                139U,22U,45U,90U,180U,105U,210U,164U,72U,145U,34U,69U,138U,20U,41U,82U,165U,74U,149U,42U,84U,169U,83U,
                167U,78U,157U,59U,119U,238U,221U,187U,118U,236U,217U,179U,103U,207U,158U,61U,123U,247U,239U,223U,191U,
                126U,253U,250U,244U,233U,211U,166U,76U,153U,51U,102U,205U,154U,53U,106U,212U,168U,81U,163U,70U,140U,24U,
                48U,96U,193U,131U,7U,14U,29U,58U,117U,234U,213U,170U,85U,171U,87U,175U,95U,190U,124U,249U,242U,229U,
                202U,148U,40U,80U,161U,66U,132U,9U,19U,39U,79U,159U,63U,127U};

static char decodechirp(struct FFRAME * frame, const struct BINS bins, char opti)
{
   int32_t o;
   uint32_t burst;
   uint32_t crctry;
   uint32_t datalen;
   uint32_t cr;
   uint32_t sf;
   uint32_t st;
   uint32_t try0;
   uint32_t fulllen;
   uint32_t j1;
   uint32_t i0;
   int32_t bursttry;
   int32_t mintry;
   int32_t maxtry;
   float lv;
   float v;
   float minsnr;
   float maxlev;
   char bt;
   /*    c:SET16; */
   uint8_t s;
   /*    b:CARD8;  */
   char dcd = 0;
   char explicit;
   char crcok;
   char burstcorr;
   char hamcorr;
   char hamok;
   char ishead;
   NIBBBLOCK hnofec;
   NIBBBLOCK hn;
   char text[261] = {0};
   uint16_t chirps[8];
   char br[2];
   struct FFRAME * anonym;
   uint32_t tmp;
   { /* with */
      struct FFRAME * anonym = frame;
      sf = anonym->cfgsf;
      cr = anonym->cfgcr;
      datalen = anonym->cfgdatalen;
      explicit = cr==0UL;
      ishead = explicit && anonym->dcnt<8UL; /* we are in header */
      opti = opti || ishead; /* header is always optimized */
      o = 0L;
      if (opti) o = 2L;
      sf -= (uint32_t)o;
      if (ishead) cr = 8UL;
      else if (explicit) cr = anonym->crfromhead;
      else anonym->crfromhead = cr;
      if (cr<4UL) cr = 4UL;
      else if (cr>8UL) cr = 8UL;
      burstcorr = 0;
      if (anonym->dcnt==0UL) {
         /* start new frame */
         anonym->chirpc = 0UL;
         anonym->nibbc = 0UL;
         anonym->dlen = datalen; /* for implicit header */
         anonym->withcrc = anonym->implicitcrc;
         anonym->fecinfo[0] = 0;
         anonym->oneerrs = 0UL;
         anonym->fecbits = 0UL;
      }
      anonym->bintab[anonym->chirpc] = bins;
      ++anonym->chirpc;
      if (anonym->chirpc>=cr) {
         /* block complete */
         dcd = anonym->timeout<cr;
         anonym->chirpc = 0UL;
         /*-fec */
         tmp = cr-1UL;
         i0 = 0UL;
         if (i0<=tmp) for (;; i0++) {
            chirps[i0] = gray((uint16_t)(uint32_t)X2C_TRUNCC(anonym->bintab[i0].b[0U].freq,0UL,X2C_max_longcard));
                /* only for corr bit count */
            if (i0==tmp) break;
         } /* end for */
         if (!opti) fecneighbour(anonym->bintab, cr, sf);
         try0 = 0UL;
         maxlev = 0.0f;
         maxtry = -1L;
         minsnr = X2C_max_real;
         mintry = -1L;
         bursttry = -1L;
         burst = 0UL;
         st = 0UL;
         deint(sf, cr, chirps, 8ul, hnofec, 12ul); /* deint block for corrected bits count */
         for (;;) {
            lv = 0.0f;
            tmp = cr-1UL;
            i0 = 0UL;
            if (i0<=tmp) for (;; i0++) {
               if (try0/4UL==i0) j1 = try0&3UL;
               else j1 = 0UL;
               chirps[i0] = gray((uint16_t)(uint32_t)X2C_TRUNCC(anonym->bintab[i0].b[j1].freq,0UL,
                X2C_max_longcard));
               if (try0==0UL) {
                  v = anonym->bintab[i0].noise; /* noise */
                  if (v!=0.0f) {
                     v = X2C_DIVR(anonym->bintab[i0].b[0U].lev,v); /* snr of best bin */
                  }
                  if (v<minsnr) {
                     minsnr = v; /* weakest chirp */
                     mintry = (int32_t)i0;
                  }
                  if (burst<anonym->bintab[i0].halfnoisc) {
                     burst = anonym->bintab[i0].halfnoisc;
                     bursttry = (int32_t)i0;
                  }
               }
               else lv = anonym->bintab[i0].b[j1].lev;
               if (i0==tmp) break;
            } /* end for */
            if (burst>=8UL) {
               mintry = bursttry;
               burstcorr = 1;
            }
            deint(sf, cr, chirps, 8ul, hn, 12ul); /* deint block */
            chkhamm(hn, cr, sf, &hamok, &hamcorr);
            if (st>0UL) {
               /* final try */
               if (st==2UL) {
                  /* repair weekest chirp */
                  if (!nocrcfec) {
                     if (anonym->oneerrs==0UL) {
                        /* save block for later tries to fit crc */
                        memcpy(anonym->oneerr,hn,12u);
                        anonym->oneerrs = anonym->nibbc;
                     }
                     else anonym->oneerrs = 1UL;
                  }
                  tmp = sf-1UL;
                  i0 = 0UL;
                  if (i0<=tmp) for (;; i0++) {
                     /* invert wrong bits */
                     bt = X2C_IN(mintry,8,hn[i0]);
                     hn[i0] &= ~(1U<<mintry);
                     if (bt==((0x80U & hn[i0])!=0)) hn[i0] |= (1U<<mintry);
                     if (i0==tmp) break;
                  } /* end for */
               }
               break;
            }
            if (hamok || nofec) {
               /* checkbits ok */
               if (try0==0UL) break;
               if (lv>maxlev) {
                  /* best bin with check ok */
                  maxlev = lv;
                  maxtry = (int32_t)try0;
               }
            }
            ++try0;
            if (try0>=4UL*cr) {
               /* all combinations tested */
               try0 = 0UL;
               st = 1UL;
               if (maxtry<0L) {
                  /* no valid checkbits found */
                  if (mintry>=0L) {
                     try0 = 0UL;
                     st = 2UL;
                  }
               }
               else try0 = (uint32_t)maxtry;
            }
         }
         if (st==2UL) {
            if (burstcorr) aprsstr_Append(anonym->fecinfo, 96ul, "b", 2ul);
            else aprsstr_Append(anonym->fecinfo, 96ul, "~", 2ul);
         }
         else if (hamok) {
            if (st==1UL) aprsstr_Append(anonym->fecinfo, 96ul, "^", 2ul);
            else if (hamcorr) aprsstr_Append(anonym->fecinfo, 96ul, "h", 2ul);
            else aprsstr_Append(anonym->fecinfo, 96ul, "+", 2ul);
         }
         else aprsstr_Append(anonym->fecinfo, 96ul, "-", 2ul);
         tmp = sf-1UL;
         i0 = 0UL;
         if (i0<=tmp) for (;; i0++) {
            /* count changed bits */
            for (j1 = 0UL; j1<=3UL; j1++) {
               if (X2C_IN(j1,8,hn[i0]^hnofec[i0])) ++anonym->fecbits;
            } /* end for */
            if (i0==tmp) break;
         } /* end for */
         /*-fec */
         if (verb2) {
            if (isize==1UL) v = 8.0f;
            else if (isize==2UL) v = 0.03125f;
            else v = 4.0f;
            tmp = cr-1UL;
            i0 = 0UL;
            if (i0<=tmp) for (;; i0++) {
               for (j1 = 0UL; j1<=3UL; j1++) {
                  memcpy(br,"()",2u);
                  if (st==1UL) {
                     /* best bin sum */
                     if (try0/3UL!=i0 && j1==0UL || try0/3UL==i0 && try0%3UL==j1) {
                        memcpy(br,"[]",2u);
                     }
                  }
                  else if (st==2UL) {
                     /* weekest bin */
                     if (mintry!=(int32_t)i0 && j1==0UL) {
                        memcpy(br,"[]",2u);
                     }
                  }
                  else if (j1==0UL) memcpy(br,"[]",2u);
                  if (j1==0UL && anonym->bintab[i0].splt<0.0f) {
                     osic_WrFixed((float) -(sqrt((double)(float)fabs(anonym->bintab[i0].splt))
                *(double)v), 1L, 5UL);
                  }
                  else {
                     osic_WrFixed((float)(sqrt((double)anonym->bintab[i0].b[j1].lev)*(double)v), 1L,
                5UL);
                  }
                  osi_WrStr((char *) &br[0U], 1u/1u);
                  osic_WrFixed(anonym->bintab[i0].b[j1].freq, 2L, 5UL);
                  osi_WrStr((char *) &br[1U], 1u/1u);
               } /* end for */
               osi_WrStr(" n=", 4ul);
               osic_WrFixed((float)(sqrt((double)anonym->bintab[i0].noise)*(double)v), 1L, 1UL);
               if (anonym->bintab[i0].fecnbr==1L) osi_WrStr(" f+1", 5ul);
               else if (anonym->bintab[i0].fecnbr==-1L) osi_WrStr(" f-1", 5ul);
               osi_WrStr(" ", 2ul);
               osic_WrFixed((X2C_DIVR((float)anonym->bintab[i0].halfnoisc,
                (float)(uint32_t)(1UL<<anonym->cfgsf)))*100.0f, 1L, 1UL);
               osi_WrStrLn("%", 2ul);
               if (i0==tmp) break;
            } /* end for */
         }
         if (verb2) osi_WrStrLn("", 1ul);
         if (ishead) {
            /* head block */
            if (headcrc(hn, 12ul)) {
               anonym->dlen = (uint32_t)(uint8_t)(X2C_LSH(hn[0U]&0xFU,8,4)|hn[1U]&0xFU);
               anonym->withcrc = (0x1U & hn[2U])!=0;
               anonym->crfromhead = (uint32_t)(4U+(uint8_t)(X2C_LSH(hn[2U],8,-1)&0x7U));
               if (anonym->crfromhead>8UL) anonym->crfromhead = 8UL;
               tmp = sf-1UL;
               i0 = 5UL;
               if (i0<=tmp) for (;; i0++) {
                  /* 5 header nibbles copy rest to data */
                  anonym->nibbs[anonym->nibbc] = hn[i0]&0xFU;
                  ++anonym->nibbc;
                  if (i0==tmp) break;
               } /* end for */
            }
            else {
               if (verb2) osi_WrStrLn("head crc error", 15ul);
               anonym->dlen = 0UL; /* show metadata and stop frame soon */
               anonym->withcrc = 0;
            }
         }
         else if (dcd) {
            /* data block */
            tmp = sf-1UL;
            i0 = 0UL;
            if (i0<=tmp) for (;; i0++) {
               anonym->nibbs[anonym->nibbc] = hn[i0]&0xFU;
               if (anonym->nibbc<522UL) ++anonym->nibbc;
               if (i0==tmp) break;
            } /* end for */
         }
      }
      if (anonym->chirpc==0UL) {
         /* block complete dcd-loss over 1 block */
         if (explicit) {
            /* len from header */
            if (datalen && anonym->dlen>datalen) anonym->dlen = datalen;
            fulllen = anonym->dlen;
            if (anonym->withcrc) {
               fulllen += 2UL;
            }
         }
         else if (datalen==0UL) {
            /* len from dcd */
            anonym->dlen = anonym->nibbc/2UL;
            if (dcd) fulllen = 255UL;
            else fulllen = anonym->dlen;
            /*          fulllen:=dlen; */
            if (anonym->withcrc && anonym->dlen>=2UL) anonym->dlen -= 2UL;
         }
         else {
            /* fixed len */
            anonym->dlen = datalen;
            fulllen = datalen;
            if (anonym->withcrc) fulllen += 2UL;
         }
         if (!dcd || anonym->nibbc>=fulllen*2UL) {
            /* frame complete or implicit variable len dcd out */
            if (anonym->nibbc>1UL) {
               crctry = 0UL;
               for (;;) {
                  tmp = anonym->nibbc/2UL-1UL;
                  i0 = 0UL;
                  if (i0<=tmp) for (;; i0++) {
                     s = anonym->nibbs[i0*2UL]&0xFU|X2C_LSH(anonym->nibbs[i0*2UL+1UL],8,4)&0xF0U;
                     if (i0<anonym->dlen) s = s^(uint8_t)_cnst3[i0];
                     text[i0] = (char)s;
                     if (i0==tmp) break;
                  } /* end for */
                  if (anonym->dlen>anonym->nibbc/2UL) {
                     anonym->dlen = anonym->nibbc/2UL; /* remove dcd lost junk */
                  }
                  crcok = 0;
                  if (!anonym->withcrc) break;
                  i0 = 0UL;
                  if (anonym->dlen>2UL) {
                     i0 = crc(text, 261ul, 0UL, anonym->dlen-2UL, 0UL);
                  }
                  if (anonym->dlen>1UL) {
                     i0 = (uint32_t)((uint16_t)i0^(uint16_t)((uint32_t)(uint8_t)text[anonym->dlen-2UL]*256UL))
                ;
                  }
                  if (anonym->dlen>0UL) {
                     i0 = (uint32_t)((uint16_t)i0^(uint16_t)(uint32_t)(uint8_t)text[anonym->dlen-1UL]);
                  }
                  crcok = (char)(i0&255UL)==text[anonym->dlen] && (char)(i0/256UL)==text[anonym->dlen+1UL];
                  if ((crcok || anonym->oneerrs<=1UL) || crctry>=4UL) break;
                  trycrc(anonym->nibbs, anonym->oneerr, 12ul, &anonym->oneerrs, &crctry, sf);
               }
               if (crctry>0UL) ++anonym->fecbits;
               if (anonym->oneerrs>1UL && crctry>0UL) {
                  i0 = 0UL;
                  for (;;) {
                     if (anonym->fecinfo[i0]==0) break;
                     if (anonym->fecinfo[i0]=='~') {
                        anonym->fecinfo[i0] = 'c';
                        break;
                     }
                     if (anonym->fecinfo[i0]=='b') {
                        anonym->fecinfo[i0] = 'C';
                        break;
                     }
                     ++i0;
                  }
               }
               frameout(frame, anonym->fecinfo, 96ul, anonym->withcrc, crcok, !dcd, opti, cr, text, 261ul);
            }
            return 1;
         }
      }
   }
   return 0;
} /* end decodechirp() */

static float fasejumps(struct Complex b[], uint32_t b_len, uint32_t guess, uint32_t mid, uint32_t sf)
{
   uint32_t jj;
   uint32_t j1;
   uint32_t i0;
   struct Complex ff = {0};
   struct Complex f;
   float co;
   float si;
   uint16_t wgi;
   struct Complex * anonym;
   uint32_t tmp;
   jj = sf-guess%sf;
   j1 = (jj*65536UL)/sf;
   f.Re = 0.0f;
   f.Im = 0.0f;
   wgi = 0U;
   tmp = sf-1UL;
   i0 = 0UL;
   if (i0<=tmp) for (;; i0++) {
      si = DDS[wgi];
      co = DDS[(uint16_t)(wgi+16384U)];
      { /* with */
         struct Complex * anonym = &b[i0];
         f.Re = (f.Re+anonym->Im*co)-anonym->Re*si;
         f.Im = f.Im+anonym->Re*co+anonym->Im*si;
      }
      wgi += (uint16_t)j1;
      if (i0==mid) {
         ff = f; /* store left part from peak */
         f.Re = 0.0f;
         f.Im = 0.0f;
      }
      if (i0==tmp) break;
   } /* end for */
   return ff.Re*ff.Re+ff.Im*ff.Im+f.Re*f.Re+f.Im*f.Im;
} /* end fasejumps() */


static void getbin(struct Complex c[], uint32_t c_len, struct BINS * bins, uint32_t sf, float offset,
                char rev, char opt, char sort, char invers, uint32_t * corrcnt)
{
   uint32_t bufsize;
   uint32_t imax = 0;
   uint32_t jj;
   uint32_t j1;
   uint32_t i0;
   uint16_t wgi;
   int32_t ii;
   float vvvv = 0;
   float vvv;
   float vf;
   float mnois;
   float vv;
   float v;
   float nois;
   float co;
   float si;
   float max0;
   float *amp = buffers->amp;
   struct Complex *tmp = buffers->scratch;
   struct Complex * anonym;
   struct Complex * anonym0;
   uint32_t tmp0;
   bufsize = (uint32_t)(1UL<<sf);
   ii = (int32_t)(65536UL/bufsize);
   if (rev!=invers) ii = -ii;
   j1 = (uint32_t)(32768L-(int32_t)X2C_TRUNCI(offset*(float)ii,X2C_min_longint,X2C_max_longint));
                /* fine tune frequ */
   wgi = 0U;
   tmp0 = bufsize-1UL;
   i0 = 0UL;
   if (i0<=tmp0) for (;; i0++) {
      /* dechirp */
      si = DDS[wgi];
      co = DDS[(uint16_t)(wgi+16384U)];
      { /* with */
         struct Complex * anonym = &c[i0];
         v = anonym->Im*co-anonym->Re*si;
         anonym->Im = anonym->Re*co+anonym->Im*si;
         anonym->Re = v;
      }
      wgi += (uint16_t)j1;
      j1 += (uint32_t)ii;
      if (i0==tmp0) break;
   } /* end for */
   if (outdechirped>=0L) {
      osi_WrBin(outdechirped, (char *)c, (c_len*sizeof(struct Complex))/1u, c_len*sizeof(struct Complex));
   }
   X2C_MOVE((char *)c,(char *)tmp,c_len*sizeof(struct Complex));
   Transform(c, c_len, sf, 0);
   memset((char *)bins,(char)0,sizeof(struct BINS));
   max0 = (-1.0f);
   nois = 0.0f;
   j1 = 0UL;
   ii = 1L;
   if (invers) {
      j1 = bufsize-1UL;
      ii = -1L;
   }
   max0 = (-1.0f);
   tmp0 = bufsize-1UL;
   i0 = 0UL;
   if (i0<=tmp0) for (;; i0++) {
      { /* with */
         struct Complex * anonym0 = &c[i0];
         v = anonym0->Re*anonym0->Re+anonym0->Im*anonym0->Im;
      }
      amp[j1] = v;
      nois = nois+v;
      if (v>max0) {
         max0 = v; /* find strongest bin */
         imax = j1;
      }
      j1 += (uint32_t)ii;
      if (i0==tmp0) break;
   } /* end for */
   mnois = max0*0.8f;
   /*
     IF invers THEN
       imax:=modbs-1-imax;
       FOR i:=0 TO modbs DIV 2-1 DO v:=amp[i]; amp[i]:=amp[modbs-1-i]; amp[modbs-1-i]:=v END;
     END;
   */
   /*
   IF verb2 THEN
   WrInt(imax,1);WrStr("::");
   FOR i:=0 TO 4 DO
     WrFixed(amp[(imax+bufsize-2+i) MOD bufsize]*0.000001,0,1); WrStr(" ");
   END;
   END;
   */
   vv = X2C_DIVR(nois,(float)bufsize);
   for (i0 = 0UL; i0<=4UL; i0++) {
      v = amp[(((imax+bufsize)-2UL)+i0)%bufsize]-vv; /* subtract data bins from noise sum */
      if (v>0.0f && nois>v) nois = nois-v;
   } /* end for */
   nois = X2C_DIVR(nois,(float)bufsize);
   if (binsview>0UL) {
      /* show bins around best */
      osic_WrINT32(imax, 4UL);
      if (rev) osi_WrStr("- ", 3ul);
      else if (sort) osi_WrStr("> ", 3ul);
      else osi_WrStr(": ", 3ul);
      v = X2C_DIVR(1.0f,amp[imax]+1.E-6f);
      tmp0 = binsview;
      i0 = 0UL;
      if (i0<=tmp0) for (;; i0++) {
         osic_WrFixed((float)sqrt((double)(amp[((bufsize+i0+imax)-binsview/2UL)%bufsize]*v)), 2L, 4UL);
         osi_WrStr(" ", 2ul);
         if (i0==tmp0) break;
      } /* end for */
      osi_WrStrLn("", 1ul);
   }
   /*- find fase jump */
   if (!nomultipath && sort) {
      if (imax*4UL>bufsize && imax*4UL<bufsize*3UL) {
         /* no advantage with small wrap around part */
         jj = imax;
         if (invers) jj = (bufsize-imax)-1UL;
         v = fasejumps(tmp, 4096ul, jj, bufsize-imax, bufsize);
         ii = 0L;
         if (fasejumps(tmp, 4096ul, jj+1UL, bufsize-imax, bufsize)>v) {
            ii = 1L;
         }
         else if (fasejumps(tmp, 4096ul, jj-1UL, bufsize-imax, bufsize)>v) ii = -1L;
         if (ii) {
            if (invers) ii = -ii;
            v = amp[imax];
            amp[imax] = amp[(int32_t)imax+ii];
            imax += (uint32_t)ii;
            amp[imax] = v;
            bins->splt = -v; /* for -V view only */
            ++*corrcnt; /* for monitoring only */
         }
      }
   }
   bins->noise = nois;
   bins->halfnoisc = 0UL;
   jj = 0UL;
   for (;;) {
      bins->b[jj].lev = max0;
      vf = amp[((imax+bufsize)-1UL)%bufsize];
      v = amp[(imax+1UL)%bufsize];
      bins->b[jj].sharpness = 0.0f;
      vvv = max0-flmin(v, vf);
      if (vvv>0.0f) {
         vvvv = X2C_DIVR(v-vf,vvv);
         bins->b[jj].sharpness = X2C_DIVR(v+vf,vvv);
      }
      if (vvvv>0.99f) vvvv = 0.999f;
      else if (vvvv<(-0.999f)) vvvv = (-0.999f);
      vv = (float)(sqrt((double)(float)fabs(vvvv))*(double)fsign(vvvv));
      vv = vv*0.5f+0.5f+(float)imax;
      if (opt) vv = vv*0.25f+0.375f;
      bins->b[jj].freq = vv;
      if (!sort || jj>=3UL) break;
      ++jj;
      vv = max0;
      max0 = (-1.0f);
      tmp0 = bufsize-1UL;
      i0 = 0UL;
      if (i0<=tmp0) for (;; i0++) {
         v = amp[i0];
         if (v>max0 && v<vv) {
            /* find next lesser bin */
            max0 = v;
            imax = i0;
         }
         if (v>mnois) ++bins->halfnoisc;
         if (i0==tmp0) break;
      } /* end for */
   }
} /* end getbin() */

union _3;


union _3 {
   struct Complex c[2048];
   short i0[8192];
   uint8_t b[16384];
};


static char getsamps(struct Complex c[], uint32_t c_len, uint32_t * iqread, uint32_t jump)
{
   uint32_t i0;
   uint32_t newsamps;
   newsamps = (iqwrite+8192UL)-*iqread&8191UL;
   if (newsamps<jump) return 0;
   *iqread = (*iqread+jump+8192UL)-((c_len-1)+1UL)&8191UL;
   if (*iqread+(c_len-1)+1UL>8192UL) {
      /* wraps around */
      i0 = 8192UL-*iqread;
      X2C_MOVE((char *) &iqbuf[*iqread],(char *)c,i0*8UL);
      if (i0<=c_len-1) X2C_MOVE((char *)iqbuf,(char *) &c[i0],(((c_len-1)+1UL)-i0)*8UL);
   }
   else X2C_MOVE((char *) &iqbuf[*iqread],(char *)c,((c_len-1)+1UL)*8UL);
   *iqread = *iqread+(c_len-1)+1UL&8191UL;
   return 1;
} /* end getsamps() */


static float squelch(const struct BINS bins)
{
   return X2C_DIVR(bins.b[0U].lev,bins.noise+1.E-9f);
} /* end squelch() */


static char nextchirp(struct FFRAME * frame)
{
   struct BINS bins;
   uint32_t blocksize;
   uint32_t i0;
   float sq;
   float fi;
   char opt;
   pCB anonym;
   pCB anonym0;
   blocksize = (uint32_t)(1UL<<frame->cfgsf);
   /*  LOOP */
   if (frame->state==lorarx_sSLEEP) {
      frame->jp = blocksize;
      frame->cnt = 0UL;
      frame->dcnt = 0UL;
      frame->iqread = iqwrite; /* start decode not from old data */
      frame->state = lorarx_sHUNT;
      frame->fc = 0.0f;
      frame->fci = 0.0f;
      frame->fcfix = 0.0f;
   }
   if (frame->jp==0UL) frame->jp = blocksize;
   if (!(anonym = fftbufs[frame->cfgsf],getsamps(anonym->Adr, anonym->Len0, &frame->iqread, frame->jp))) return 1;
   frame->jp = blocksize;
   opt = frame->state==lorarx_sDATA && (frame->optimize || frame->cfgcr==0UL && frame->dcnt<8UL);
   anonym0 = fftbufs[frame->cfgsf];
   getbin(anonym0->Adr, anonym0->Len0, &bins, frame->cfgsf, frame->fci+frame->fc+frame->fcfix,
                frame->state==lorarx_sREV1 || frame->state==lorarx_sREV2, opt, frame->state==lorarx_sDATA,
                frame->invertiq, &frame->fasecorrs);
   frame->fcfix = frame->fcfix+frame->dataratecorr; /* correct known samplerate error */
   /*- afc */
   if (frame->state>=lorarx_sSYNRAW) {
      fi = bins.b[0U].freq-0.5f;
      if (frame->state==lorarx_sSYNRAW || frame->state==lorarx_sID) {
         if ((float)(uint32_t)(1UL<<frame->cfgsf)-fi<=4.0f) {
            fi = fi-(float)(uint32_t)(1UL<<frame->cfgsf);
         }
         else {
            fi = fi-fsign(fi)*(float)(uint32_t)X2C_TRUNCC(((float)fabs(fi)+4.0f)*0.125f,0UL,
                X2C_max_longcard)*8.0f;
         }
         if (frame->state==lorarx_sID && (float)fabs(fi)>1.0f) fi = 0.0f;
      }
      else if (opt) fi = (fi-ftrunc(fi+0.5f))*4.0f;
      else fi = fi-ftrunc(fi+0.5f);
      if (fi>1.0f) fi = 1.0f;
      else if (fi<(-1.0f)) fi = (-1.0f);
      /*IF verb2 THEN WrStr("f,fc,fci="); WrFixed(bins.b[0].freq, 2,1); WrStr(" "); WrFixed(frame.fc, 2,1); WrStr(" ");
                WrFixed(frame.fci, 2,1); WrStr(" "); END; */
      if (frame->state>=lorarx_sDATA) {
         frame->eye = frame->eye+(float)fabs(X2C_DIVR(fi,(float)(1UL+3UL*(uint32_t)opt))); /* for statistics */
      }
      fi = fi*frame->afcspeed;
      if (frame->state==lorarx_sREV1 || frame->state==lorarx_sREV2) fi = 0.0f;
      /*      fi:=fi*(0.2+6.0/FLOAT(frame.cnt+4));                   (* lower pll loop gain after lock *) */
      fi = fi*(0.4f+X2C_DIVR(6.0f,(float)(frame->cnt+4UL))); /* lower pll loop gain after lock */
      /*      IF (frame.cfgsf<=8) & (frame.state>sSYNRAW) THEN fi:=0.0 END; */
      if (frame->state>=lorarx_sDATA && !opt) {
         if (frame->cnt>16UL) {
            fi = fi*flmax(0.0f, 1.0f-bins.b[0U].sharpness*2.0f); /* exclude noisy or echo distorted bins */
         }
      }
      /*
            IF ((frame.state<>sSYNRAW) OR (ABS(fi)>4.0)) & NOT opt & (frame.cnt>16)
                THEN (* afc only with min 4 step bins *)
              fi:=fi*flmax(0.0, 1.0-bins.b[0].sharpness*3.0);      (* exclude noisy or echo distorted bins *)
            END;
      */
      /*WrFixed(bins.b[0].sharpness,2,1);WrStr("=sh "); */
      /*      frame.fc:=frame.fc-frame.fci-fi*(8.0+50.0/FLOAT(frame.cnt+10));
                (* datarate lead-lag loop filter stability*) */
      frame->fc = (frame->fc-frame->fci)-fi*10.0f; /* datarate lead-lag loop filter stability*/
      frame->fci = frame->fci+fi;
   }
   /*WrFixed(frame.fc, 3,1); WrStr(" "); WrFixed(frame.fci, 4,1); WrStr(" "); WrFixed(fi, 4,1); WrStr(" ");
                WrFixed(bins.b[0].sharpness, 2,1); WrStrLn("=fc, fci, f, sharp");  */
   /*WrStr("/"); WrFixed(frame.fci, 4,1); WrStr(" "); WrFixed(fi, 4,1); WrStr(" "); WrFixed(bins.b[0].sharpness, 2,1);
                WrStrLn("=fci, fi, sharp");  */
   /*- afc */
   if (frame->state==lorarx_sHUNT) {
      if (frame->cnt==1UL && (float)fabs(freqmod(frame->lastbin-bins.b[0U].freq, (int32_t)blocksize))<=1.0f) {
         /*      & (ABS(freqmod(frame.lastbin-bins.b[0].freq,
                blocksize))<=FLOAT(1+ORD(frame.optimize)*3)) THEN     (* 2 good peamble chirps *) */
         /* 2 good peamble chirps */
         frame->jp = blocksize-(uint32_t)X2C_TRUNCC(bins.b[0U].freq,0UL,X2C_max_longcard);
         frame->state = lorarx_sSYNRAW;
         frame->idfound = 0UL;
         frame->eye = 0.0f;
         /*        frame.fcfix:=-(bins.b[0].freq-VAL(REAL, TRUNC(bins.b[0].freq))); */
         frame->fc = 0.0f;
         frame->fci = 0.0f;
         if (verb2) {
            osic_WrINT32(frame->label, 1UL);
            osi_WrStr(" jump:", 7ul);
            osic_WrINT32(frame->jp, 1UL);
            osi_WrStrLn("", 1ul);
         }
      }
      frame->cnt = 0UL;
      frame->lastbin = bins.b[0U].freq;
   }
   else if (frame->state==lorarx_sSYNRAW) {
      /*IF frame.cnt=10 THEN frame.fcfix:=frame.fcfix-0.47 END;  (* stress test datarate pll *) */
      fi = bins.b[0U].freq;
      if ((float)blocksize-fi<=4.0f) fi = fi-(float)blocksize;
      if ((float)fabs(fi)>=4.0f) {
         i0 = (uint32_t)X2C_TRUNCC((bins.b[0U].freq+3.5f)*0.125f,0UL,X2C_max_longcard);
         if (i0>15UL || (frame->synfilter>=256UL && (frame->synfilter&255UL)>=16UL) && i0!=(frame->synfilter&255UL)
                /16UL) {
            if (verb2) {
               osic_WrINT32(frame->label, 1UL);
               osi_WrStr(" ", 2ul);
               osi_WrStrLn("wrong first syn nibble", 23ul);
            }
            if (frame->idfound) {
               /* second wrong id */
               frame->state = lorarx_sHUNT;
            }
            frame->idfound = 1UL; /* set is not first sync exception */
         }
         else {
            if (verb2) {
               osic_WrINT32(frame->label, 1UL);
               osi_WrStr(" ", 2ul);
               osic_WrFixed(fi-0.5f, 2L, 1UL);
               osi_WrStrLn(" state=SYN 1 OK", 16ul);
            }
            frame->idfound = i0;
            frame->state = lorarx_sID;
         }
      }
      else {
         /* good syn frame */
         frame->idfound = 0UL;
         /*IF frame.cnt=2 THEN frame.fcfix:=frame.fcfix-fi+0.5 END; */
         if (verb2) {
            osic_WrINT32(frame->label, 1UL);
            osi_WrStr(" ", 2ul);
            osic_WrFixed(fi-0.5f, 2L, 1UL);
            osi_WrStrLn(" state=SYN", 11ul);
         }
      }
   }
   else if (frame->state==lorarx_sID) {
      if (verb2) {
         osic_WrINT32(frame->label, 1UL);
         osi_WrStr(" ", 2ul);
         osic_WrFixed(bins.b[0U].freq-0.5f, 2L, 1UL);
         osi_WrStrLn(" state=NETID", 13ul);
      }
      i0 = (uint32_t)X2C_TRUNCC((bins.b[0U].freq+3.5f)*0.125f,0UL,X2C_max_longcard);
      if (i0==0UL) {
         frame->state = lorarx_sSYNRAW; /* syn sequence with 1 exception */
         frame->idfound = 0UL;
      }
      else {
         frame->state = lorarx_sREV1;
         fi = (float)(i0*8UL); /* use sync pattern for median zero freq */
         frame->idfound = frame->idfound*16UL+i0;
         if (i0>15UL || (frame->synfilter>=256UL && (frame->synfilter&15UL)>0UL) && i0!=(frame->synfilter&15UL)) {
            frame->state = lorarx_sHUNT;
            if (verb2) {
               osic_WrINT32(frame->label, 1UL);
               osi_WrStrLn(" wrong second syn nibble", 25ul);
            }
         }
      }
   }
   else if (frame->state==lorarx_sREV1) {
      if (verb2) {
         osic_WrINT32(frame->label, 1UL);
         osi_WrStrLn(" state=REVERS1", 15ul);
      }
      frame->lastbin = freqmod(bins.b[0U].freq, (int32_t)blocksize)-0.5f;
      frame->lastsq = squelch(bins);
      frame->state = lorarx_sREV2;
   }
   else if (frame->state==lorarx_sREV2) {
      if (verb2) {
         osic_WrINT32(frame->label, 1UL);
         osi_WrStr(" ", 2ul);
         osic_WrFixed(bins.b[0U].freq-0.5f, 2L, 1UL);
         osi_WrStrLn(" state=REVERS2", 15ul);
      }
      fi = freqmod(bins.b[0U].freq, (int32_t)blocksize)-0.5f;
      sq = squelch(bins);
      if ((float)fabs(freqmod(frame->lastbin-fi, (int32_t)blocksize))>1.0f) {
         /* 2 good rev frames */
         if (frame->lastsq>squelch(bins)) {
            /* else use best of the 2 */
            fi = frame->lastbin;
            sq = frame->lastsq;
         }
      }
      else fi = freqmod(fi+frame->lastbin, (int32_t)blocksize)*0.5f;
      if (sq>frame->datasquelch) {
         /* usable reverse chirp */
         fi = fi*0.5f; /* real freq halfway between forward & rev frames */
         frame->df = (int32_t)X2C_TRUNCI(fi*baud(frame->cfgsf, bwnum),X2C_min_longint,X2C_max_longint);
         frame->jp = (uint32_t)((int32_t)(blocksize+(blocksize>>2))+(int32_t)X2C_TRUNCI(fi,X2C_min_longint,
                X2C_max_longint));
         if (verb2) {
            osic_WrINT32(frame->label, 1UL);
            osi_WrStr(" jump/4:", 9ul);
            osic_WrINT32(frame->jp, 1UL);
            osi_WrStrLn("", 1ul);
         }
         frame->fcfix = (frame->fcfix-(float)(int32_t)X2C_TRUNCI(fi,X2C_min_longint,X2C_max_longint))-1.0f;
         frame->state = lorarx_sDATA;
         frame->dcnt = 0UL;
         frame->txdel = frame->cnt; /* store for show preamble time */
         frame->timeout = 0UL;
         frame->fp = frame->iqread;
         frame->fasecorrs = 0UL;
         frame->sigsum = 0.0f;
         frame->sigmin = X2C_max_real;
         frame->sigmax = 0.0f;
         frame->noissum = 0.0f;
         frame->noismax = 0.0f;
         frame->noismin = X2C_max_real;
      }
      else {
         frame->state = lorarx_sHUNT;
         if (verb2) osi_WrStrLn("rev chirp timeout", 18ul);
      }
   }
   else {
      /* data */
      if (verb2) {
         osic_WrINT32(frame->label, 1UL);
         osi_WrStr(" ", 2ul);
         osic_WrINT32(frame->cnt, 1UL);
         osi_WrStrLn(" state=DATA", 12ul);
      }
      sq = squelch(bins);
      if (!frame->nodcdlost && sq<=frame->datasquelch) {
         ++frame->timeout;
         if (verb2) {
            osic_WrINT32(frame->label, 1UL);
            osi_WrStr(" ", 2ul);
            osi_WrStr(" dcd-lost-count=", 17ul);
            osic_WrINT32(frame->timeout, 1UL);
            osi_WrStrLn("", 1ul);
         }
      }
      else frame->timeout = 0UL;
      frame->lastbin = bins.b[0U].freq;
      frame->sigsum = frame->sigsum+bins.b[0U].lev;
      if (bins.b[0U].lev>frame->sigmax) frame->sigmax = bins.b[0U].lev;
      if (bins.b[0U].lev<frame->sigmin) frame->sigmin = bins.b[0U].lev;
      frame->noissum = frame->noissum+bins.noise;
      if (bins.noise>frame->noismax) frame->noismax = bins.noise;
      if (bins.noise<frame->noismin) frame->noismin = bins.noise;
      if (decodechirp(frame, bins, opt)) frame->state = lorarx_sSLEEP;
      ++frame->dcnt;
   }
   ++frame->cnt;
   return 0;
} /* end nextchirp() */


bool lorarx_init(void)
{
    if (buffers) return true;
    buffers = CORE_ALLOC(sizeof(*buffers));
    if (!buffers) return false;
    float angle = 3.14159265359f;
    for (unsigned i = 0; i < 25; i++, angle *= 0.5f) SINTAB[i] = sinf(angle);
    MakeDDS();
    return true;
}

void lorarx_reset(unsigned sf, unsigned bandwidth, bool inverted)
{
    if (!buffers || sf < 7 || sf > 12) return;
    fft_view = (struct CB){buffers->fft, 1u << sf};
    fftbufs[sf] = &fft_view;
    iqwrite = 0;
    bwnum = bandwidth == 125000 ? 7 : bandwidth == 250000 ? 8 : 9;
    frame_state = (struct FFRAME){
        .cfgsf = sf, .invertiq = inverted, .optimize = bandwidth / (float)(1u << sf) < 62.5f,
        .afcspeed = 0.02f, .datasquelch = 11 - 0.79f * sf,
    };
    packet.length = 0;
    nextchirp(&frame_state);
}

void lorarx_feed(float i, float q)
{
    if (!buffers || !frame_state.cfgsf) return;
    iqbuf[iqwrite] = (struct Complex){i, q};
    iqwrite = (iqwrite + 1) & 8191u;
    while (!nextchirp(&frame_state)) {}
}

bool lorarx_take(lorarx_packet_t *out)
{
    if (!packet.length) return false;
    *out = packet;
    packet.length = 0;
    return true;
}

bool lorarx_receiving(void)
{
    return frame_state.state >= lorarx_sID;
}
