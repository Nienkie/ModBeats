#include "mbbundle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t*rd(const char*f,size_t*n){FILE*F=fopen(f,"rb");if(!F){perror(f);exit(2);}fseek(F,0,SEEK_END);*n=ftell(F);rewind(F);uint8_t*b=malloc(*n+1);if(fread(b,1,*n,F)!=*n)exit(2);b[*n]=0;fclose(F);return b;}
int main(int c,char**v){ /* tpl specdir out */
 size_t n; uint8_t*t=rd(v[1],&n); Unity u; char e[160]; if(unity_load(t,n,&u,e,160)){puts(e);return 1;}
 char p[512]; snprintf(p,512,"%s/meta.txt",v[2]); FILE*F=fopen(p,"r"); char id[100],cab[100]; fscanf(F,"%99s %99s",id,cab);
 MbMap maps[16]; int nm=0; char mode[32]; int diff; static const char*DN[]={"Easy","Normal","Hard","Expert","ExpertPlus"};
 while(fscanf(F,"%31s %d",mode,&diff)==2){ MbMap*m=&maps[nm]; snprintf(m->mode,16,"%s",mode); m->diff=diff;
   if(!strcmp(mode,"Standard")) snprintf(m->key,40,"%s",DN[diff]); else snprintf(m->key,40,"%s/%s",mode,DN[diff]);
   size_t k; snprintf(p,512,"%s/m%d.beat.json",v[2],nm); uint8_t*b=rd(p,&k); m->beatmap=jparse((char*)b,k,e,160); if(!m->beatmap){puts(e);return 1;}
   snprintf(p,512,"%s/m%d.light.json",v[2],nm); b=rd(p,&k); m->lightshow=jparse((char*)b,k,e,160); nm++; }
 snprintf(p,512,"%s/audio.json",v[2]); size_t k; uint8_t*b=rd(p,&k); JV*aj=jparse((char*)b,k,e,160);
 snprintf(p,512,"%s/fsb.bin",v[2]); size_t fl; uint8_t*fsb=rd(p,&fl);
 size_t ol; uint8_t*o=mb_build_bundle(&u,id,cab,fsb,fl,(long)((fl-125)/4),aj,maps,nm,&ol,e,160); if(!o){puts(e);return 1;}
 F=fopen(v[3],"wb");fwrite(o,1,ol,F);fclose(F);printf("ok %zu\n",ol);}
