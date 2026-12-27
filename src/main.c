#include "ccm.h"
static void run(Target *t,const char *src,const char *obase){
    g_ptrsize = t->ptr;
    FILE *f=fopen(xf("%s.%s.s",obase,t->id),"w"); if(!f){perror(obase);exit(2);} 
    out=f; t->begin();
    for(Top *p=tops;p;p=p->next){
        if(p->fn&&p->fn->defined){ t->func(p->fn); }
        else if(p->fn){ wrn("function '%s' declared but never defined",p->fn->name); }
    }
    t->end(); fclose(f);
}
int main(int argc,char**argv){
    int t65=0,tx86=0; const char *src=NULL,*obase=NULL;
    for(int i=1;i<argc;i++){
        if(!strncmp(argv[i],"-t",2)){ const char*a=argv[i]+2;
            if(!strcmp(a,"6502"))t65=1; else if(!strcmp(a,"x86"))tx86=1;
            else if(!strcmp(a,"both"))t65=tx86=1; else {fprintf(stderr,"ccm: unknown target '%s'\n",a);return 2;} }
        else if(!strcmp(argv[i],"-o")&&i+1<argc) obase=argv[++i];
        else if(!strcmp(argv[i],"-q")) g_quiet=1;
        else if(!strcmp(argv[i],"-h")||!strcmp(argv[i],"--help")){
            printf("usage: ccm -t 6502|x86|both [-o base] [-q] file.cmm\n"); return 0; }
        else src=argv[i];
    }
    if(!src){ fprintf(stderr,"ccm: no input file\n"); return 2; }
    if(!t65&&!tx86) t65=tx86=1;
    g_ptrsize = (tx86?8:2);
    lex_file(src); parse(); sema();
    if(g_errors){ fprintf(stderr,"ccm: %d error(s)\n",g_errors); return 1; }
    if(!obase){ const char *d=strrchr(src,'/'); obase=d?d+1:src;
        char *dot=strrchr(obase,'.'); if(dot)*dot=0; }
    if(t65) run((Target*)&TGT6502,src,obase);
    if(tx86) run((Target*)&TGTX86,src,obase);
    return 0;
}
