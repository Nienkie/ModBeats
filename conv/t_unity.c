#include "mbunity.h"
#include <stdio.h>
#include <stdlib.h>
static uint8_t*rd(const char*f,size_t*n){FILE*F=fopen(f,"rb");fseek(F,0,SEEK_END);*n=ftell(F);rewind(F);uint8_t*b=malloc(*n);if(fread(b,1,*n,F)!=*n)exit(2);fclose(F);return b;}
int main(int c,char**v){size_t n,o;uint8_t*b=rd(v[1],&n);Unity u;char e[128];
 if(unity_load(b,n,&u,e,128)){printf("ERR %s\n",e);return 1;}
 printf("cab %s objs %d types %d res %zu eng %s\n",u.cab,u.nobj,u.ntypes,u.reslen,u.unity_engine);
 uint8_t*out=unity_save(&u,u.cab,u.res,u.reslen,&o);FILE*F=fopen(v[2],"wb");fwrite(out,1,o,F);fclose(F);printf("wrote %zu\n",o);}
