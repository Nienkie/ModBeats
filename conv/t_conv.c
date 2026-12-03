#include "mbconv.h"
#include <stdio.h>
#include <stdlib.h>
static uint8_t*rd(const char*f,size_t*n){FILE*F=fopen(f,"rb");if(!F){perror(f);exit(2);}fseek(F,0,SEEK_END);*n=ftell(F);rewind(F);uint8_t*b=malloc(*n+1);if(fread(b,1,*n,F)!=*n)exit(2);fclose(F);return b;}
static void step(const char*w,int p,void*u){fprintf(stderr,"[%3d%%] %s\n",p,w);}
int main(int c,char**v){size_t zn,tn;uint8_t*z=rd(v[1],&zn),*t=rd(v[2],&tn);MbSong s;char e[256];
 if(mb_convert_zip(z,zn,t,tn,&s,step,0,e,256)){printf("FAILED: %s\n",e);return 1;}
 size_t l;uint8_t*o=mb_modsong_bytes(&s,&l);FILE*F=fopen(v[3],"wb");fwrite(o,1,l,F);fclose(F);printf("OK %s %s (%zu bytes)\n",s.title,s.level_id,l);}
