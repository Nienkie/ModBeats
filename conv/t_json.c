#include "mbjson.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c,char**v){FILE*F=fopen(v[1],"rb");fseek(F,0,SEEK_END);long n=ftell(F);rewind(F);char*b=malloc(n);fread(b,1,n,F);char e[128];JV*j=jparse(b,n,e,128);if(!j){fprintf(stderr,"ERR %s\n",e);return 1;}size_t l;char*o=jdump(j,&l);fwrite(o,1,l,stdout);}
