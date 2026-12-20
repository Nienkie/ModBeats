#include "mbaudio.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb_vorbis.c"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "third_party/stb_image.h"

/* The samples sit MB_PCM_HEAD bytes into the allocation, so the game's audio container can be made in place (see mb_fsb5_pcm16). */
typedef struct { int16_t *o; long n, cap; int bad; } Pcm;
static void pcm_room(Pcm *p, long add){
    if(p->bad || p->n + add <= p->cap) return;
    long cap = p->n + add + p->cap / 4;
    uint8_t *g = realloc(p->o ? (uint8_t *)p->o - MB_PCM_HEAD : NULL, MB_PCM_HEAD + (size_t)cap * 4);
    if(!g){ p->bad = 1; return; }
    p->o = (int16_t *)(g + MB_PCM_HEAD); p->cap = cap;
}
void mb_pcm_free(int16_t *pcm){ if(pcm) free((uint8_t *)pcm - MB_PCM_HEAD); }
static long gcd_(long a, long b){ while(b){ long t = a % b; a = b; b = t; } return a; }

/* Decodes block by block, straight into the final 44.1 kHz buffer: a five minute song takes 53 MB instead of about 220. */
long mb_decode_ogg(const uint8_t *ogg, size_t len, int16_t **out){
    int e = 0; stb_vorbis *v = stb_vorbis_open_memory(ogg, (int)len, &e, NULL);
    if(!v) return -1;
    stb_vorbis_info in = stb_vorbis_get_info(v); int ch = in.channels; long rate = (long)in.sample_rate;
    Pcm p = {0}; short *tmp = NULL; float *win = NULL, *tab = NULL;
    if(ch < 1 || ch > 16 || rate < 1000 || rate > 384000){ stb_vorbis_close(v); return -1; }
    { double total = (double)stb_vorbis_stream_length_in_samples(v) * 44100.0 / rate; if(total > 0 && total < 3600.0 * 44100) pcm_room(&p, (long)total + 8192); }
    enum { BLOCK = 8192 };
    tmp = malloc(sizeof *tmp * BLOCK * (size_t)ch); if(!tmp) p.bad = 1;
    /* windowed sinc (Lanczos, a = 8) with the weights of every possible position worked out beforehand */
    long g = gcd_(rate, 44100), up = 44100 / g, down = rate / g; int taps = 0, half = 0; long wn = 0, wbase = 0, made = 0, seen = 0, wcap = 0;
    if(rate != 44100 && !p.bad){
        double cutoff = down > up ? (double)up / down : 1.0; const int a = 8;
        half = (int)ceil(a / cutoff); taps = 2 * half + 1; wcap = BLOCK + 4L * taps + 4096;
        tab = malloc(sizeof *tab * (size_t)up * taps); win = malloc(sizeof *win * 2 * (size_t)wcap);
        if(!tab || !win) p.bad = 1;
        for(long ph = 0; ph < up && !p.bad; ph++){
            double sum = 0; float *row = tab + ph * taps;
            for(int k = 0; k < taps; k++){
                double x = (k - half - (double)ph / up) * cutoff, c = fabs(x) >= a ? 0 : x == 0 ? 1 : (sin(M_PI * x) / (M_PI * x)) * (sin(M_PI * x / a) / (M_PI * x / a));
                row[k] = (float)c; sum += c;
            }
            for(int k = 0; k < taps; k++) row[k] = (float)(row[k] / sum);
        }
    }
    for(int more = 1; more && !p.bad; ){
        int n = stb_vorbis_get_frame_short_interleaved(v, ch, tmp, BLOCK * ch);
        if(n <= 0){ more = 0; n = 0; }
        if(rate == 44100){
            pcm_room(&p, n); if(p.bad) break;
            for(int i = 0; i < n; i++){ p.o[2 * p.n] = tmp[i * ch]; p.o[2 * p.n + 1] = tmp[i * ch + (ch > 1)]; p.n++; }
            continue;
        }
        if(!seen && n){ for(; wn < half; wn++){ win[2 * wn] = tmp[0]; win[2 * wn + 1] = tmp[ch > 1]; } wbase = -half; }   /* before the start: the first sample */
        for(int i = 0; i < n; i++){ win[2 * wn] = tmp[i * ch]; win[2 * wn + 1] = tmp[i * ch + (ch > 1)]; wn++; }
        seen += n;
        if(!more){ if(!seen) break; float l = win[2 * wn - 2], r = win[2 * wn - 1]; for(int k = 0; k <= half; k++){ win[2 * wn] = l; win[2 * wn + 1] = r; wn++; } }
        long stop = (long)((double)seen * 44100.0 / rate + 0.5);
        pcm_room(&p, (long)((double)wn * up / down) + 4); if(p.bad) break;
        for(;; made++){
            long long at = (long long)made * down; long c = (long)(at / up), lo = c - half - wbase;
            if(lo + taps > wn || (!more && made >= stop)) break;
            const float *row = tab + (at % up) * taps, *s = win + 2 * lo; float l = 0, r = 0;
            for(int k = 0; k < taps; k++){ l += row[k] * s[2 * k]; r += row[k] * s[2 * k + 1]; }
            l = l > 32767 ? 32767 : l < -32768 ? -32768 : l; r = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
            p.o[2 * p.n] = (int16_t)lrintf(l); p.o[2 * p.n + 1] = (int16_t)lrintf(r); p.n++;
        }
        long keep = (long)((long long)made * down / up) - half - wbase;   /* first sample still needed */
        if(keep > wn) keep = wn;
        if(keep > 0){ memmove(win, win + 2 * keep, sizeof *win * 2 * (size_t)(wn - keep)); wn -= keep; wbase += keep; }
    }
    stb_vorbis_close(v); free(tmp); free(win); free(tab);
    if(p.bad || p.n <= 0){ mb_pcm_free(p.o); return p.bad ? -2 : -1; }
    *out = p.o; return p.n;
}

static void le32(uint8_t*p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static void le16(uint8_t*p,uint16_t v){p[0]=v;p[1]=v>>8;}
uint8_t *mb_make_wav(const int16_t *pcm, long start, long n, size_t *size){
    size_t data=(size_t)n*4; uint8_t *b=malloc(44+data); if(!b) return NULL;
    memcpy(b,"RIFF",4); le32(b+4,36+data); memcpy(b+8,"WAVEfmt ",8); le32(b+16,16);
    le16(b+20,1); le16(b+22,2); le32(b+24,44100); le32(b+28,44100*4); le16(b+32,4); le16(b+34,16);
    memcpy(b+36,"data",4); le32(b+40,data);
    for(long i=0;i<n*2;i++) le16(b+44+2*i,(uint16_t)pcm[start*2+i]);
    *size=44+data; return b;
}

/* ---- PNG writer (stored deflate) ---- */
static uint32_t crc_t[256]; static int crc_init;
static uint32_t crc32u(uint32_t c,const uint8_t*p,size_t n){
    if(!crc_init){for(uint32_t i=0;i<256;i++){uint32_t x=i;for(int k=0;k<8;k++)x=x&1?0xEDB88320u^(x>>1):x>>1;crc_t[i]=x;}crc_init=1;}
    c=~c; while(n--) c=crc_t[(c^*p++)&255]^(c>>8); return ~c;
}
static void be32(uint8_t*p,uint32_t v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
static size_t chunk(uint8_t*o,const char*t,const uint8_t*d,size_t n){
    be32(o,n); memcpy(o+4,t,4); if(n) memcpy(o+8,d,n);
    be32(o+8+n,crc32u(0,o+4,n+4)); return n+12;
}
uint8_t *mb_cover_png(const uint8_t *img,size_t len,int S,size_t *outlen){
    int w,h,c; uint8_t *px=img&&len?stbi_load_from_memory(img,(int)len,&w,&h,&c,3):NULL;
    if(!px){ w = h = S; c = 3; px = malloc((size_t)S * S * 3); if(!px) return NULL; memset(px, 0x28, (size_t)S * S * 3); }   /* no usable picture: plain grey */
    /* fit: scale so shorter side = S, center crop; box/bilinear area filter */
    double sc=(double)S/(w<h?w:h); double cw=S/sc, ch=S/sc;
    double ox=(w-cw)/2, oy=(h-ch)/2;
    size_t row=1+(size_t)S*3, raw=row*S;
    uint8_t *rawb=malloc(raw); if(!rawb) return NULL;
    double step=1.0/sc;
    for(int y=0;y<S;y++){
        rawb[y*row]=0;
        for(int x=0;x<S;x++){
            double x0=ox+x*step,x1=x0+step,y0=oy+y*step,y1=y0+step;
            double acc[3]={0,0,0},wt=0;
            int ix0=(int)floor(x0),ix1=(int)ceil(x1),iy0=(int)floor(y0),iy1=(int)ceil(y1);
            if(step<=1.0){ /* upscale: bilinear */
                double fx=(x0+x1)/2-0.5, fy=(y0+y1)/2-0.5; int xi=(int)floor(fx),yi=(int)floor(fy);
                double tx=fx-xi,ty=fy-yi;
                for(int dy=0;dy<2;dy++)for(int dx=0;dx<2;dx++){
                    int px_=xi+dx,py_=yi+dy; px_=px_<0?0:px_>=w?w-1:px_; py_=py_<0?0:py_>=h?h-1:py_;
                    double ww=(dx?tx:1-tx)*(dy?ty:1-ty);
                    for(int k=0;k<3;k++) acc[k]+=ww*px[(py_*w+px_)*3+k]; wt+=ww;
                }
            } else {
                for(int yy=iy0;yy<iy1;yy++)for(int xx=ix0;xx<ix1;xx++){
                    double wx=(xx+1<x1?xx+1:x1)-(xx>x0?xx:x0), wy=(yy+1<y1?yy+1:y1)-(yy>y0?yy:y0);
                    if(wx<=0||wy<=0) continue;
                    int cx=xx<0?0:xx>=w?w-1:xx, cy=yy<0?0:yy>=h?h-1:yy;
                    for(int k=0;k<3;k++) acc[k]+=wx*wy*px[(cy*w+cx)*3+k]; wt+=wx*wy;
                }
            }
            for(int k=0;k<3;k++){ double v=acc[k]/(wt?wt:1); rawb[y*row+1+x*3+k]=(uint8_t)(v<0?0:v>255?255:v+0.5); }
        }
    }
    stbi_image_free(px);
    /* zlib stored */
    size_t blocks=(raw+65534)/65535, zl=2+raw+blocks*5+4;
    uint8_t *z=malloc(zl), *zp=z; *zp++=0x78; *zp++=0x01;
    size_t off=0; uint32_t s1=1,s2=0;
    for(size_t i=0;i<raw;i++){ s1=(s1+rawb[i])%65521; s2=(s2+s1)%65521; }
    while(off<raw||off==0){ size_t n=raw-off>65535?65535:raw-off; int last=(off+n>=raw);
        *zp++=last; *zp++=n&255; *zp++=n>>8; *zp++=~n&255; *zp++=(~n>>8)&255;
        memcpy(zp,rawb+off,n); zp+=n; off+=n; if(last)break; }
    be32(zp,(s2<<16)|s1); zp+=4; zl=zp-z; free(rawb);
    uint8_t *o=malloc(zl+100), *p=o; memcpy(p,"\x89PNG\r\n\x1a\n",8); p+=8;
    uint8_t ih[13]; be32(ih,S); be32(ih+4,S); ih[8]=8; ih[9]=2; ih[10]=ih[11]=ih[12]=0;
    p+=chunk(p,"IHDR",ih,13); p+=chunk(p,"IDAT",z,zl); p+=chunk(p,"IEND",NULL,0);
    free(z); *outlen=p-o; return o;
}
