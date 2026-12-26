#include "ccm.h"
int g_errors,g_warnings,g_quiet; long g_ptrsize=2;
int main(int argc,char**argv){
    int t65=0,tx86=0; const char *obase=NULL; const char *src=NULL;
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"-t")&&i+1<argc){ const char *a=argv[++i];
            if(!strcmp(a,"6502"))t65=1; else if(!strcmp(a,"x86"))tx86=1;
            else if(!strcmp(a,"both"))t65=tx86=1; else {fprintf(stderr,"bad target\n");return 2;} }
        else if(!strcmp(argv[i],"-o")&&i+1<argc) obase=argv[++i];
        else if(!strcmp(argv[i],"-q")) g_quiet=1;
        else if(!strncmp(argv[i],"-t",2)) { const char*a=argv[i]+2;
            if(!strcmp(a,"6502"))t65=1; else if(!strcmp(a,"x86"))tx86=1; else t65=tx86=1; }
        else src=argv[i];
    }
    if(!src){ fprintf(stderr,"usage: ccm -t 6502|x86|both [-o out] file.cmm\n"); return 2; }
    if(!t65&&!tx86) t65=tx86=1;
    lex(src); parse(); sema();
    if(g_errors) return 1;
    if(!obase){ const char *d=strrchr(src,'/'); obase=d?d+1:src; }
    if(t65){ g_ptrsize=2; FILE *f=fopen(xf("%s.6502.s",obase),"w"); ... TGT6502 ... }
    if(tx86){ g_ptrsize=8; FILE *f=fopen(xf("%s.x86.s",obase),"w"); ... TGTX86 ... }
    return g_errors?1:0;
}
