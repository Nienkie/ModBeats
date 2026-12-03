#include <string.h>
#include "mbaudio.h"
#include <stdio.h>
#include <stdlib.h>
static uint8_t*rd(const char*f,size_t*n){FILE*F=fopen(f,"rb");fseek(F,0,SEEK_END);*n=ftell(F);rewind(F);uint8_t*b=malloc(*n);fread(b,1,*n,F);fclose(F);return b;}
int main(int c,char**v){size_t n;
 if(!strcmp(v[1],"ogg")){uint8_t*b=rd(v[2],&n);int16_t*p;long m=mb_decode_ogg(b,n,&p);printf("frames %ld\n",m);
  size_t s;uint8_t*w=mb_make_wav(p,0,m,&s);FILE*F=fopen(v[3],"wb");fwrite(w,1,s,F);fclose(F);}
 else {uint8_t*b=rd(v[2],&n);size_t s;uint8_t*o=mb_cover_png(b,n,512,&s);FILE*F=fopen(v[3],"wb");fwrite(o,1,s,F);fclose(F);printf("png %zu\n",s);}
}
