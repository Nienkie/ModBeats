#include "mbaudio.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
extern int stb_vorbis_decode_memory(const unsigned char *mem, int len, int *channels, int *sample_rate, short **output);
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "third_party/stb_image.h"

long mb_decode_ogg(const uint8_t *ogg, size_t len, int16_t **out){
    int ch, rate; short *pcm;
    int n = stb_vorbis_decode_memory(ogg, (int)len, &ch, &rate, &pcm);
    if(n <= 0 || ch < 1) return -1;
    /* to stereo */
    float *l = malloc(sizeof(float)*n), *r = malloc(sizeof(float)*n);
    if(!l||!r) return -1;
    for(int i=0;i<n;i++){
        if(ch==1){ l[i]=r[i]=pcm[i]; }
        else { l[i]=pcm[i*ch]; r[i]=pcm[i*ch+1]; }
    }
    free(pcm);
    long m = (rate==44100)? n : (long)((double)n*44100.0/rate + 0.5);
    int16_t *o = malloc(sizeof(int16_t)*2*(size_t)m);
    if(!o) return -1;
    if(rate==44100){
        for(long i=0;i<n;i++){ o[2*i]=(int16_t)l[i]; o[2*i+1]=(int16_t)r[i]; }
    } else {
        /* windowed-sinc resampler (Lanczos a=8) */
        double ratio=(double)rate/44100.0, cutoff = ratio>1?1.0/ratio:1.0; int a=8;
        double span = a/cutoff;
        for(long i=0;i<m;i++){
            double c=i*ratio; long lo=(long)floor(c-span), hi=(long)ceil(c+span);
            double sl=0,sr=0,ws=0;
            for(long j=lo;j<=hi;j++){
                double x=(j-c)*cutoff, w;
                if(x==0) w=1; else if(fabs(x)>=a) continue;
                else w=(sin(M_PI*x)/(M_PI*x))*(sin(M_PI*x/a)/(M_PI*x/a));
                ws+=w; long jj=j<0?0:(j>=n?n-1:j);
                sl+=w*l[jj]; sr+=w*r[jj];
            }
            if(ws==0) ws=1;
            double a1=sl/ws, b1=sr/ws;
            if(a1>32767)a1=32767; if(a1<-32768)a1=-32768;
            if(b1>32767)b1=32767; if(b1<-32768)b1=-32768;
            o[2*i]=(int16_t)lrint(a1); o[2*i+1]=(int16_t)lrint(b1);
        }
    }
    free(l); free(r);
    *out=o; return m;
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
    int w,h,c; uint8_t *px=stbi_load_from_memory(img,(int)len,&w,&h,&c,3);
    if(!px) return NULL;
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
