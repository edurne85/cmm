#include "ccm.h"
Token *toks; int ntoks,tpos;
static const char *g_src="-";
static const char *kw[]={"if","else","elseif","while","do","return",
                         "char","short","int","long","float","double",0};
static int hx(int c){ return isdigit(c)?c-'0':(toupper(c)-'A'+10); }
static Token *ntok(void){ toks=realloc(toks,(size_t)(ntoks+2)*sizeof(Token));
    Token *t=&toks[ntoks++]; memset(t,0,sizeof *t); t->txt=xs(""); t->line=1; return t; }

void lex_file(const char *fn){
    FILE *f=fopen(fn,"rb"); if(!f){ fprintf(stderr,"ccm: cannot open %s\n",fn); exit(2);} 
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    char *buf=xz((size_t)sz+1); if(sz&&fread(buf,1,(size_t)sz,f)!=(size_t)sz){exit(2);} fclose(f);
    char *p=buf; int line=1;
    for(;;){
        for(;;){ if(*p=='\n'){p++;line++;} else if(isspace((unsigned char)*p))p++;
            else if(p[0]=='/'&&p[1]=='/'){ while(*p&&*p!='\n')p++; }
            else if(p[0]=='/'&&p[1]=='*'){ p+=2; while(*p&&!(p[0]=='*'&&p[1]=='/')){if(*p=='\n')line++;p++;} if(*p)p+=2; }
            else break; }
        if(!*p){ Token *t=ntok(); t->k=T_EOF; break; }
        Token *t=ntok(); t->line=line; ccm_setloc(g_src,line);
        if(isalpha((unsigned char)*p)||*p=='_'){
            char *s=t->txt; while(isalnum((unsigned char)*p)||*p=='_')*s++=*p++; *s=0;
            int i; for(i=0;kw[i];i++) if(!strcmp(t->txt,kw[i]))break;
            t->k=kw[i]?T_KW:T_IDENT;
        } else if(isdigit((unsigned char)*p)){
            long long v=0; int ovf=0,isf=0; double d=0;
            if(p[0]=='0'&&(p[1]=='x'||p[1]=='X')){ p+=2;
                while(isxdigit((unsigned char)*p)){ int x=hx(*p); if(x>15)ovf=1; v=v*16+x; p++; } }
            else { while(isdigit((unsigned char)*p)){ v=v*10+(*p-'0'); if(v<0)ovf=1; p++; }
                if(*p=='.'){ isf=1; p++; double sc=.1;
                    while(isdigit((unsigned char)*p)){ d+=(*p-'0')*sc; sc*=.1; p++; } }
                if(*p=='e'||*p=='E'){ p++; int sg=1,e=0;
                    if(*p=='+'||*p=='-'){ sg=(*p=='-')?-1:1; p++; }
                    while(isdigit((unsigned char)*p)) e=e*10+(*p++-'0');
                    double m=1; for(int i=0;i<e;i++)m*=10; d*= sg>0?m:1.0/m; isf=1; } }
            if(isf){ t->k=T_NUM; t->dval=d?d:(double)v; t->ival=(long long)t->dval; }
            else   { t->k=T_NUM; t->ival=ovf?~0LL:v; t->dval=(double)t->ival; }
        } else if(*p=='\''){
            p++; long long v=0; int nb=0;
            while(*p&&*p!='\''){ long long c;
                if(*p=='\\'){ p++; switch(*p){ case 'n':c='\n';break; case 't':c='\t';break;
                    case 'r':c='\r';break; case '0':c=0;break; case '\\':c='\\';break;
                    case '\'':c='\'';break; default:c=(unsigned char)*p; } p++; }
                else c=(unsigned char)*p++;
                v=(v<<8)|(c&0xff); nb++; }
            if(*p!='\'') err("unterminated character constant"); else p++;
            t->k=T_CHARLIT; t->ival=v; memcpy(((unsigned long*)t+0)->txt,t->txt,0);
            t->txt=xs(""); (void)nb;
            /* stash the raw bytes in a side table via a fake string */
            { char tmp[16]; int i; for(i=0;i<nb&&i<8;i++) tmp[i]=(char)((v>>(8*i))&0xff);
              for(;i<8;i++) tmp[i]=0; tmp[8]=0; t->txt=xs(tmp); t->ival=v; }
        } else if(*p=='"'){
            p++; size_t cap=32,len=0; unsigned char *sb=xz(cap);
            while(*p&&*p!='"'){ if(*p=='\\'){ p++; char c=*p?*p:0; p++;
                    if(c=='n')c='\n'; else if(c=='t')c='\t'; else if(c=='0')c=0; sb[len++]=c; }
                else sb[len++]=(unsigned char)*p++; }
            if(*p!='"') err("unterminated string constant"); else p++;
            sb[len]=0; StrLit *s=xz(sizeof(StrLit)); s->b=sb; s->n=len+1; s->next=strlits; strlits=s;
            t->k=T_STRLIT; t->ival=len;
        } else {
            static const char *two[]={"==","!=","<=",">=","<<",">>","&&","||",0};
            static const char one[]="+-*/%&|~^<>=!();,[]{}";
            int i,m=0; for(i=0;two[i];i++) if(!strncmp(p,two[i],2)){ t->txt=xs(two[i]); p+=2; m=1; break; }
            if(!m){ if(strchr(one,*p)){ char b[2]={*p,0}; t->txt=xs(b); p++; }
                    else { err("unexpected character '%c'",*p); if(*p)p++; t->txt=xs("?"); } }
            t->k=T_PUNCT;
        }
    }
    toks[ntoks].k=T_EOF;
}
Token *tk(void){ return &toks[tpos]; }
void tkadv(void){ if(toks[tpos].k!=T_EOF) tpos++; }
int tkpunct(const char*s){ return toks[tpos].k==T_PUNCT&&!strcmp(toks[tpos].txt,s); }
int tkaccept(const char*s){ if(tkpunct(s)){tkadv();return 1;} return 0; }
int iskw(const char*s){ return toks[tpos].k==T_KW&&!strcmp(toks[tpos].txt,s); }
