#include "ccm.h"
Token *toks; int ntoks,tpos;
static const char *g_ln; static int g_line=1;
static char *kwlist[]={"if","else","elseif","while","do","return","sizeof",
                       "char","short","int","long","float","double",0};
static Token *nt(int cap){ toks=realloc(toks,(cap+1)*sizeof(Token)); return &toks[ntoks++]; }
static void push(Token *t){ if(ntoks+2>ntoks+1){} t->k=tk()->k; }
static int hexv(int c){ return isdigit(c)?c-'0':(toupper(c)-'A'+10); }

void lex(const char *fn){
    FILE *f=fopen(fn,"rb"); if(!f){ err("cannot open %s",fn); exit(2);} 
    static char *buf; long sz; fseek(f,0,SEEK_END); sz=ftell(f); fseek(f,0,SEEK_SET);
    buf=xz(sz+1); if(fread(buf,1,sz,f)!=(size_t)sz){err("read error");exit(2);} buf[sz]=0; fclose(f);
    g_line=1; char *p=buf;
    for(;;){
        while(*p){ if(*p=='\n'){p++;g_line++;} else if(isspace((unsigned char)*p)) p++;
            else if(p[0]=='/'&&p[1]=='/'){ while(*p&&*p!='\n')p++; }
            else if(p[0]=='/'&&p[1]=='*'){ p+=2; while(*p&&!(p[0]=='*'&&p[1]=='/')){ if(*p=='\n')g_line++; p++;} if(*p)p+=2; }
            else break; }
        if(!*p){ Token *t=nt(ntoks+1); t->k=T_EOF; t->txt=xs(""); t->line=g_line; break; }
        Token *t=nt(ntoks+1); t->line=g_line; t->txt=xs("");
        if(isalpha((unsigned char)*p)||*p=='_'){
            char *s=t->txt; while(isalnum((unsigned char)*p)||*p=='_'){*s++=*p++;} *s=0;
            int i; for(i=0;kwlist[i];i++) if(!strcmp(t->txt,kwlist[i])) break;
            t->k = kwlist[i]?T_KW:T_IDENT;
        } else if(isdigit((unsigned char)*p)){
            long long v=0; double d=0; int isf=0,ovf=0;
            if(p[0]=='0'&&(p[1]=='x'||p[1]=='X')){ p+=2;
                while(isxdigit((unsigned char)*p)){ int v2=hexv(*p); if(v2>15)ovf=1; v=v*16+v2; p++; } }
            else { while(isdigit((unsigned char)*p)){ v=v*10+(*p-'0'); if(v>0x7fffffffffffffffLL)ovf=1; p++; }
                if(p[0]=='.'||((p[0]=='e'||p[0]=='E')&&isalnum((unsigned char)p[1]))){
                    isf=1; d=(double)v;
                    if(p[0]=='.'){ p++; double sc=0.1;
                        while(isdigit((unsigned char)*p)){ d+=(*p-'0')*sc; sc*=0.1; p++; } }
                    if(p[0]=='e'||p[0]=='E'){ p++; int exp=0,sgn=1;
                        if(*p=='+'||*p=='-'){ sgn=(*p=='-')?-1:1; p++; }
                        while(isdigit((unsigned char)*p)) exp=exp*10+(*p++-'0');
                        { double m=1; int i; for(i=0;i<exp;i++)m*=10; d*= (sgn>0?m:1.0/m); } } } }
            if(isf){ t->k=T_NUM; t->dval=d; t->ival=(long long)d;
                      *(long long*)t->bytes=0; t->nb=0; t->txt=xs(""); }
            else { t->k=T_NUM; t->ival=ovf?~0LL:v; t->dval=(double)t->ival;
                   memcpy(t->bytes,&t->ival,8); t->nb=8; t->txt=xs(""); }
        } else if(*p=='\''){
            p++; long long v=0; int nb=0;
            while(*p&&*p!='\''){ long long c;
                if(*p=='\\'){ p++; switch(*p){case 'n':c='\n';break;case 't':c='\t';break;
                    case 'r':c='\r';break;case '0':c=0;break;case '\\':c='\\';break;
                    case '\'':c='\'';break;default:c=(unsigned char)*p;} p++; }
                else { c=(unsigned char)*p++; }
                v=(v<<8)|(c&0xff); nb++; }
            if(*p!='\''){ err("unterminated character constant"); }
            p++; t->k=T_CHARLIT; t->ival=v; memcpy(t->bytes,&v,8); t->nb=nb?nb:1;
        } else if(*p=='"'){
            p++; static char *sb; size_t cap=64,len=0; sb=xz(cap);
            while(*p&&*p!='"'){ if(*p=='\\'){ p++;
                    char c=*p? *p:0; p++;
                    if(c=='n')c='\n'; else if(c=='t')c='\t'; else if(c=='0')c=0;
                    sb[len++]=c; }
                else sb[len++]=*p++; }
            if(*p!='"'){ err("unterminated string constant"); } p++;
            sb[len]=0; sb=realloc(sb,len+1); t->k=T_STRLIT; t->txt=sb;
        } else {
            static const char *ops2[]={"==","!=","<=",">=","<<",">>","&&","||","++","--",0};
            static const char ops1[]="+-*/%&|~^<>=!();,[]{}";
            int i,matched=0;
            for(i=0;ops2[i];i++) if(!strncmp(p,ops2[i],2)){ t->txt=xs(ops2[i]); p+=2; matched=1; break; }
            if(!matched){ if(strchr(ops1,*p)){ char b[2]; b[0]=*p; b[1]=0; t->txt=xs(b); p++; }
                          else { err("unexpected character '%c' (0x%02x)",*p,(unsigned char)*p); p++; t->txt=xs("?"); } }
            t->k=T_PUNCT;
        }
    }
}
Token *tk(void){ return &toks[tpos]; }
void tkadv(void){ if(toks[tpos].k!=T_EOF) tpos++; }
int tkis(TKK k){ return toks[tpos].k==k; }
int tkpunct(const char *s){ return toks[tpos].k==T_PUNCT&&!strcmp(toks[tpos].txt,s); }
int tkaccept(const char *s){ if(tkpunct(s)){tkadv();return 1;} return 0; }
void expect(const char *s){ if(!tkaccept(s)){ err("expected '%s' got '%s'",s,
        toks[tpos].k==T_PUNCT?toks[tpos].txt:"token"); } }
int iskw(const char *s){ return toks[tpos].k==T_KW&&!strcmp(toks[tpos].txt,s); }
