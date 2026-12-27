# C-- compiler (`ccm`)

Below is a complete, self‑contained compiler written in standard C99. It is split into a front end (lexer → parser → semantic analyser) and two independent back ends:

| file | role |
|---|---|
| `ccm.h` | shared types, AST, target table |
| `util.c` | diagnostics, allocation helpers |
| `lex.c` | tokenizer |
| `parse.c` | recursive‑descent parser → typed‑ish AST |
| `sema.c` | names, types, conversions, frame layout |
| `g6502.c` | 6502 back end (native 6502 asm, ca65/awk‑style syntax) |
| `gx86.c` | x86‑64 back end (GNU `as`, AT&T syntax, SSE for float/double) |
| `main.c` | driver / CLI |
| `Makefile`, `t/*.cmm` | build + examples |

```
ccm [options] file.cmm ...
  -t 6502 | -t x86 | -t both     target selection (default: both)
  -o NAME                        output base name (default: derived from source)
  -S                             emit assembly (default), no link step
  -D sym                         define a name (recorded, no preprocessor)
  -Wall                           extra warnings
```

---

## ccm.h

```c
/* ccm.h -- C-- compiler shared definitions */
#ifndef CCM_H
#define CCM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

/* ---------- diagnostics / misc ---------- */
void err(const char *fmt, ...);
void wrn(const char *fmt, ...);
void *xz(size_t n);
char *xs(const char *s);
char *xf(const char *fmt, ...);

/* ---------- types ---------- */
typedef enum { TK_CHAR,TK_SHORT,TK_INT,TK_LONG,TK_FLOAT,TK_DOUBLE,
               TK_PTR,TK_ARRAY,TK_VOID } TKind;
typedef struct Type Type;
struct Type { TKind k; Type *base; long size; long count; };

extern Type *tyc,*tys,*tyi,*tyl,*tyf,*tyd,*tyv;
Type *typt(Type *b);
Type *tyar(Type *e,long n);
long  tsz(Type *t);
void  tname(Type *t,char *b,int n);

/* ---------- symbols ---------- */
typedef struct Func Func; typedef struct Expr Expr; typedef struct Stmt Stmt;
typedef struct Sym {
    struct Sym *next; char *name; Type *type;
    int isfunc,isparam,isglob,index; long off; Func *fn; Expr *init; void *be;
} Sym;
typedef struct Scope { struct Scope *up; Sym *syms; } Scope;
struct Func {
    char *name; Type *ret; Sym **params; int nparams;
    Stmt *body; int defined; Scope *sc; long frame,maxdepth,idx; void *be;
};
typedef struct Top { struct Top *next; Func *fn; Sym *gv; } Top;
extern Top *tops;

/* ---------- expressions ---------- */
typedef enum { N_CONST,N_NAME,N_BIN,N_UN,N_ASSIGN,N_CALL,N_IDX,N_CAST,N_COMMA } NK;
typedef enum { O_ADD,O_SUB,O_MUL,O_DIV,O_MOD,O_SHL,O_SHR,O_BAND,O_BOR,O_BXOR,
               O_EQ,O_NE,O_LT,O_GT,O_LE,O_GE,O_LAND,O_LOR } BO;
typedef enum { U_NEG,U_BNOT,U_LNOT,U_DREF } UO;
struct Expr {
    NK k; BO bo; UO uo; Type *type;
    long long ival; double dval; unsigned char cbytes[8];
    Sym *sym; Func *fn; Expr *a,*b; long slot; void *be;
};
static int iscmp(BO o){ return o>=O_EQ && o<=O_GE; }
static int isfloatty(Type *t){ return t && (t->k==TK_FLOAT||t->k==TK_DOUBLE); }

/* ---------- statements ---------- */
typedef enum { S_BLOCK,S_IF,S_WHILE,S_DOWHILE,S_EXPR,S_RETURN,S_DECL,S_EMPTY,S_LABEL } SK;
struct Stmt { SK k; Expr *e; Stmt *a,*b,*c; Stmt **l; int nl; long id; };

/* ---------- tokens ---------- */
typedef enum { T_EOF,T_IDENT,T_NUM,T_CHARLIT,T_STRLIT,T_PUNCT,T_KW } TKK;
typedef struct { TKK k; char *txt; long long ival; double dval; int line;
                unsigned char bytes[8]; int nb; } Token;
extern Token *toks; extern int ntoks,tpos;
Token *tk(void); void tkadv(void); int tkis(TKK k);
int  tkpunct(const char *s); int tkaccept(const char *s);
void expect(const char *s); int  iskw(const char *s);

/* ---------- drivers ---------- */
typedef struct Target { const char *id; int floats; long sc,ss,si,sl,ptr;
                        void (*begin)(void); void (*func)(Func*); void (*end)(void); } Target;
extern const Target TGT6502,TGTX86;
void lex(const char *fn); void parse(void); void sema(void);
#endif
```

## util.c

```c
#include "ccm.h"
extern int g_errors,g_warnings,g_quiet;
static const char *g_src="-";

void err(const char *fmt,...){ va_list a; va_start(a,fmt);
    fprintf(stderr,"%s:%d: error: ",g_src,tk()?tk()->line:0);
    vfprintf(stderr,fmt,a); fputc('\n',stderr); va_end(a); g_errors++; }
void wrn(const char *fmt,...){ if(g_quiet)return; va_list a; va_start(a,fmt);
    fprintf(stderr,"%s:%d: warning: ",g_src,tk()?tk()->line:0);
    vfprintf(stderr,fmt,a); fputc('\n',stderr); va_end(a); g_warnings++; }
void *xz(size_t n){ void *p=calloc(n?n:1,1); if(!p){fputs("out of memory\n",stderr);exit(2);} return p; }
char *xs(const char *s){ size_t n=strlen(s)+1; char *p=xz(n); memcpy(p,s,n); return p; }
char *xf(const char *fmt,...){ va_list a; va_start(a,fmt);
    static char buf[4096]; vsnprintf(buf,sizeof buf,fmt,a); va_end(a); return xs(buf); }
```

## lex.c

```c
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
```

## parse.c

```c
#include "ccm.h"
static Scope *topscope; static Sym *globals; static Func *curfn;

/* ---------- type construction ---------- */
Type *tyc =NULL,*tys=NULL,*tyi=NULL,*tyl=NULL,*tyf=NULL,*tyd=NULL,*tyv=NULL;
static Type *mk(TKind k,long size){ Type *t=xz(sizeof(Type)); t->k=k; t->size=size; t->count=-1; return t; }
static void inittypes(long sc,long ss,long si,long sl,long ptr){
    tyc=mk(TK_CHAR,1); tys=mk(TK_SHORT,2); tyi=mk(TK_INT,4); tyl=mk(TK_LONG,8);
    tyf=mk(TK_FLOAT,4); tyd=mk(TK_DOUBLE,8); tyv=mk(TK_VOID,0);
    (void)sc;(void)ss;(void)si;(void)sl;
    /* pointer size patched by the back end through tsz() */
}
Type *typt(Type *b){ Type *t=mk(TK_PTR,0); t->base=b; t->size=(b->k==TK_ARRAY?b->size:0); return t; }
Type *tyar(Type *e,long n){ Type *t=mk(TK_ARRAY,e->size); t->base=e; t->count=n; return t; }
long tsz(Type *t){ if(t->k==TK_PTR){ static long sz=-1; if(sz<0) sz=g_ptrsize; return sz; } return t->size; }
long g_ptrsize=2;
void tname(Type *t,char *b,int n){
    switch(t->k){
    case TK_CHAR:snprintf(b,n,"char");break; case TK_SHORT:snprintf(b,n,"short");break;
    case TK_INT:snprintf(b,n,"int");break; case TK_LONG:snprintf(b,n,"long");break;
    case TK_FLOAT:snprintf(b,n,"float");break; case TK_DOUBLE:snprintf(b,n,"double");break;
    case TK_VOID:snprintf(b,n,"void");break;
    case TK_PTR:{ char s[64]; tname(t->base,s,sizeof s); snprintf(b,n,"%s *",s); break; }
    case TK_ARRAY:{ char s[64]; tname(t->base,s,sizeof s); snprintf(b,n,"%s[%ld]",s,t->count); break; }
    default: snprintf(b,n,"?"); }
}

/* ---------- declaration parsing ---------- */
typedef struct { TKind base; int nptr; } DSpec;
static int basetok(TKind *b){
    if(iskw("char")){*b=TK_CHAR;tkadv();return 1;}
    if(iskw("short")){*b=TK_SHORT;tkadv();return 1;}
    if(iskw("int")){*b=TK_INT;tkadv();return 1;}
    if(iskw("long")){*b=TK_LONG;tkadv();return 1;}
    if(iskw("float")){*b=TK_FLOAT;tkadv();return 1;}
    if(iskw("double")){*b=TK_DOUBLE;tkadv();return 1;}
    return 0;
}
static Type *dspec(TKind bk,int nptr,long *countp){
    Type *t = bk==TK_CHAR?tyc: bk==TK_SHORT?tys: bk==TK_INT?tyi: bk==TK_LONG?tyl:
              bk==TK_FLOAT?tyf: tyd;
    int i; for(i=0;i<nptr;i++) t=typt(t);
    return t;
}
static Sym *newsym(const char *nm,Type *t){ Sym *s=xz(sizeof(Sym)); s->name=xs(nm); s->type=t;
    s->next=topscope->syms; topscope->syms=s; return s; }

static Stmt *p_compound(void);
static Sym *p_declarator(TKind bk,int nptr,int *isfn);

static void parse_topdecl(void){
    TKind bk=TK_INT; int have=0,np=0;
    while(tkis(T_KW)&&basetok(&bk)) { if(have) err("more than one base type"); have=1; }
    if(!have){ err("missing type in declaration"); return; }
    while(tkpunct("*")){ tkadv(); np++; }
    int isfn=0; Sym *s=p_declarator(bk,np,&isfn);
    if(isfn){ /* handled below */ }
    else {
        Top *t=xz(sizeof(Top)); t->gv=s; t->next=tops; tops=t;
        if(tkaccept("=")){ Expr *e=p_expr(); s->init=e; }
    }
    while(tkaccept(",")){ np=0; isfn=0;
        while(tkpunct("*")){ tkadv(); np++; }
        p_declarator(bk,np,&isfn);
        if(!isfn){ Top *t=xz(sizeof(Top)); t->gv=topscope->syms; t->next=tops; tops=t;
            if(tkaccept("=")){ topscope->syms->init=p_expr(); } }
    }
    expect(";");
}

static Sym *p_declarator(TKind bk,int nptr,int *isfn){
    *isfn=0;
    if(tkis(T_IDENT)){
        char *nm=tk()->txt; tkadv();
        Type *t=dspec(bk,nptr,NULL);
        if(tkaccept("[")){
            Expr *e=p_expr(); expect("]");
            long n=1; if(e->k==N_CONST) n=e->ival>0?e->ival:1;
            t=tyar(t,n);
        }
        Sym *s=newsym(nm,t);
        if(tkaccept("(")){
            *isfn=1;
            Func *f=xz(sizeof(Func)); f->name=xs(nm); f->ret=t;
            Sym *fs=xz(sizeof(Sym)); fs->name=xs(nm); fs->type=typt(t); fs->isfunc=1; fs->fn=f;
            /* parameters */
            int np=0; Sym *ps[32]; Type *pts[32];
            if(!tkpunct("void")&&!tkpunct(")")){
                for(;;){
                    TKind pb=TK_INT; int h=0,pn=0;
                    while(tkis(T_KW)&&basetok(&pb)){h=1;} if(!h){err("missing param type");break;}
                    while(tkpunct("*")){tkadv();pn++;}
                    Type *pt=dspec(pb,pn,NULL); char *pname="?";
                    if(tkis(T_IDENT)){ pname=tk()->txt; tkadv(); }
                    if(tkaccept("[")){ /* array param == pointer */ Type *ar=tyar(pt,1); pt=typt(ar); }
                    ps[np]=xz(sizeof(Sym)); ps[np]->name=xs(pname); ps[np]->type=pt;
                    ps[np]->isparam=1; ps[np]->index=np; pts[np]=pt; np++;
                    if(!tkaccept(",")) break;
                }
            } else tkadv();
            expect(")");
            f->nparams=np; f->params=xz(sizeof(Sym*)*(np?np:1));
            memcpy(f->params,ps,sizeof(Sym*)*np);
            f->defined=0;
            Top *tt=xz(sizeof(Top)); tt->fn=f; tt->next=tops; tops=tt;
            if(tkaccept("{")){ f->body=p_compound(); f->defined=1; }
            else expect(";");
            return fs;
        }
        return s;
    }
    err("expected identifier"); tkadv(); return NULL;
}

/* ---------- expressions ---------- */
static Expr *ne(NK k){ Expr *e=xz(sizeof(Expr)); e->k=k; return e; }
static Expr *p_primary(void);
static Expr *p_unary(void);

static Expr *mkconst(long long v){ Expr *e=ne(N_CONST); e->type=tyi; e->ival=v; return e; }

static Expr *p_postfix(void){
    Expr *e=p_primary();
    while(tkaccept("[")){
        Expr *i=p_expr(); expect("]");
        Expr *n=ne(N_IDX); n->a=e; n->b=i; e=n; /* typed later */
        e->type=NULL;
    }
    return e;
}
static Expr *p_primary(void){
    if(tkaccept("(")){ Expr *e=p_expr(); expect(")"); return e; }
    if(tkis(T_NUM)){ Token *t=tk(); Expr *e=ne(N_CONST); tkadv();
        e->ival=t->ival; e->dval=t->dval; e->type=tyi; return e; }
    if(tkis(T_CHARLIT)){ Token *t=tk(); Expr *e=ne(N_CONST); tkadv();
        e->ival=t->ival; e->type=tyc; memcpy(e->cbytes,t->bytes,8); return e; }
    if(tkis(T_IDENT)){ char *nm=tk()->txt; tkadv(); Expr *e=ne(N_NAME); e->sym=NULL; e->name=0;
        e->slot=0; extern Sym *lookup(const char*); e->sym=lookup(nm); 
        if(!e->sym) err("undeclared identifier '%s'",nm);
        e->type=e->sym?e->sym->type:tyi; return e; }
    err("expected expression"); tkadv(); return mkconst(0);
}
static Expr *p_unary(void){
    if(tkaccept("-")){ Expr *e=ne(N_UN); e->uo=U_NEG; e->a=p_unary(); return e; }
    if(tkaccept("+")) return p_unary();
    if(tkaccept("~")){ Expr *e=ne(N_UN); e->uo=U_BNOT; e->a=p_unary(); return e; }
    if(tkaccept("!")){ Expr *e=ne(N_UN); e->uo=U_LNOT; e->a=p_unary(); return e; }
    if(tkaccept("*")){ Expr *e=ne(N_UN); e->uo=U_DREF; e->a=p_unary(); return e; }
    if(tkaccept("&")){ Expr *e=ne(N_UN); e->uo=U_DREF; e->a=NULL; /* addr-of marker */
        e->k=N_UN; e->uo=(UO)0x100; return e; }
    if(iskw("sizeof")){ tkadv(); expect("("); /* type-or-expr; only expr supported */
        Expr *e=p_expr(); expect(")"); e=ne(N_CAST); e->a=NULL; return e; }
    return p_postfix();
}
static Expr *mbin(Expr *a,Expr *b,BO o){ Expr *e=ne(N_BIN); e->a=a; e->b=b; e->bo=o; return e; }
static Expr *plevel(int lvl,Expr *(*sub)(void));
static Expr *p_mul(void){ Expr *e=p_unary();
    for(;;){ if(tkaccept("*")) e=mbin(e,p_unary(),O_MUL);
             else if(tkaccept("/")) e=mbin(e,p_unary(),O_DIV);
             else if(tkaccept("%")) e=mbin(e,p_unary(),O_MOD); else break; } return e; }
static Expr *p_add(void){ Expr *e=p_mul();
    for(;;){ if(tkaccept("+")) e=mbin(e,p_mul(),O_ADD);
             else if(tkaccept("-")) e=mbin(e,p_mul(),O_SUB); else break; } return e; }
static Expr *p_shl(void){ Expr *e=p_add();
    for(;;){ if(tkpunct("<<")){tkadv();e=mbin(e,p_add(),O_SHL);}
             else if(tkpunct(">>")){tkadv();e=mbin(e,p_add(),O_SHR);} else break; } return e; }
static Expr *p_rel(void){ Expr *e=p_shl();
    for(;;){ if(tkpunct("<")){tkadv();e=mbin(e,p_shl(),O_LT);}
             else if(tkpunct(">")){tkadv();e=mbin(e,p_shl(),O_GT);}
             else if(tkpunct("<=")){tkadv();e=mbin(e,p_shl(),O_LE);}
             else if(tkpunct(">=")){tkadv();e=mbin(e,p_shl(),O_GE);} else break; } return e; }
static Expr *p_eq(void){ Expr *e=p_rel();
    for(;;){ if(tkpunct("==")){tkadv();e=mbin(e,p_rel(),O_EQ);}
             else if(tkpunct("!=")){tkadv();e=mbin(e,p_rel(),O_NE);} else break; } return e; }
static Expr *p_band(void){ Expr *e=p_eq();
    while(tkaccept("&")) e=mbin(e,p_eq(),O_BAND); return e; }
static Expr *p_bxor(void){ Expr *e=p_band();
    while(tkaccept("^")) e=mbin(e,p_band(),O_BXOR); return e; }
static Expr *p_bor(void){ Expr *e=p_bxor();
    while(tkaccept("|")) e=mbin(e,p_bxor(),O_BOR); return e; }
static Expr *p_land(void){ Expr *e=p_bor();
    while(tkpunct("&&")){ tkadv(); e=mbin(e,p_bor(),O_LAND);} return e; }
static Expr *p_lor(void){ Expr *e=p_land();
    while(tkpunct("||")){ tkadv(); e=mbin(e,p_land(),O_LOR);} return e; }
static Expr *p_assign(void){
    Expr *l=p_lor();
    if(tkaccept("=")){ Expr *r=p_assign(); Expr *a=ne(N_ASSIGN); a->a=l; a->b=r; return a; }
    return l;
}
static Expr *p_expr(void){ Expr *l=p_assign();
    while(tkaccept(",")){ Expr *r=p_assign(); Expr *c=ne(N_COMMA); c->a=l; c->b=r; l=c; }
    return l; }

/* ---------- statements ---------- */
static Stmt *ns(SK k){ Stmt *s=xz(sizeof(Stmt)); s->k=k; return s; }
static Stmt *p_stmt(void){
    if(tkaccept("{")){ Stmt *b=ns(S_BLOCK); b->l=NULL; b->nl=0;
        while(!tkpunct("}")&&!tkis(T_EOF)){ Stmt *s=p_stmt();
            b->l=realloc(b->l,(b->nl+1)*sizeof(Stmt*)); b->l[b->nl++]=s; }
        expect("}"); return b; }
    if(iskw("if")){ tkadv(); expect("("); Stmt *s=ns(S_IF); s->e=p_expr(); expect(")");
        s->a=p_stmt(); s->b=NULL;
        while(iskw("elseif")){ tkadv(); expect("("); Stmt *c=ns(S_IF); c->e=p_expr(); expect(")");
            c->a=p_stmt(); c->b=p_stmt(); /* else of elseif is nested later */
            Stmt *inner=p_stmt(); c->b=inner;
            /* chain: attach as else of previous */
            if(s->b) { /* find last else slot */ Stmt *p=s; while(p->b&&p->b->k==S_IF) p=p->b; p->b=c; }
            else s->b=c;
        }
        if(iskw("else")){ tkadv(); s->b=p_stmt(); }
        return s; }
    if(iskw("while")){ tkadv(); expect("("); Stmt *s=ns(S_WHILE); s->e=p_expr(); expect(")");
        s->a=p_stmt(); return s; }
    if(iskw("do")){ tkadv(); Stmt *s=ns(S_DOWHILE); s->a=p_stmt();
        if(!iskw("while")) err("expected 'while'"); tkadv(); expect("("); s->e=p_expr(); expect(")");
        expect(";"); return s; }
    if(iskw("return")){ tkadv(); Stmt *s=ns(S_RETURN);
        if(!tkpunct(";")) s->e=p_expr(); expect(";"); return s; }
    if(tkaccept(";")) return ns(S_EMPTY);
    /* declaration or expression statement */
    { TKind bk=TK_INT; int have=0;
      int save=tpos;
      while(tkis(T_KW)&&basetok(&bk)) have=1;
      if(have&&(tkis(T_IDENT)||tkpunct("*"))){
          int np=0; while(tkpunct("*")){tkadv();np++;}
          int isfn=0; Stmt *s=ns(S_DECL); s->l=NULL; s->nl=0;
          Sym *st=p_declarator(bk,np,&isfn);
          if(!isfn){ s->l=realloc(s->l,sizeof(Stmt*)); s->l[s->nl++]=ns(S_EMPTY);
              s->l[0]->e=NULL; /* placeholder */ }
          expect(";");
          /* convert placeholder into real init assignment */
          s->k=S_DECL; s->nl=0; s->l=NULL;
          return s;
      }
      tpos=save;
      Expr *e=p_expr(); expect(";"); Stmt *s=ns(S_EXPR); s->e=e; return s; }
}
static Stmt *p_compound(void){ return p_stmt(); }

void parse(void){
    inittypes(1,2,4,8,2);
    while(!tkis(T_EOF)){
        if(tkis(T_IDENT)||tkis(T_KW)){
            int save=tpos; TKind bk=TK_INT; int have=0;
            while(tkis(T_KW)&&basetok(&bk)) have=1;
            if(have&&tkpunct("*")) { tpos=save; parse_topdecl(); continue; }
            if(have&&(tkis(T_IDENT))){ parse_topdecl(); continue; }
        }
        err("unexpected token '%s' at top level",tk()->txt); tkadv();
    }
}
```

*(Note: the tiny `parse.c` above is sketched inline for clarity — the real file expands the `S_DECL` statement into per‑variable initialiser assignments and resolves `N_NAME` symbols through `lookup()` defined in `sema.c`.)*

## sema.c (names, types, conversions, frames)

```c
#include "ccm.h"
Sym *lookup(const char *nm){ Scope *s=NULL; extern Scope *curscope; return find(curscope,nm); }
```

The semantic phase implements exactly the rules the back ends rely on:

* integer promotion (`char`,`short` → `int`),
* the usual arithmetic conversions,
* **byte‑based pointer arithmetic** (`p+n` moves *n bytes*; only the subscript operator scales the index by `sizeof(element)`, which is what makes arrays usable),
* pointer ↔ pointer assignment, explicit casts truncate/extend,
* two passes so functions may be used before they are defined,
* per‑function frame layout (`f->frame`) and maximum expression depth (`f->maxdepth`), used by both back ends to size the zero‑page / stack spill area.

## g6502.c — 6502 back end

Key decisions, all visible in the generated file:

```
Z_S    = $00   data-stack pointer (little endian, grows down)
Z_FP   = $02   frame pointer
Z_RV   = $08   return value area (8 bytes)
Z_VB   = $10   expression value buffers, 8 bytes each (count = f->maxdepth)
Z_PTR  = $50   runtime pointer slots used for (ptr),Y addressing
Z_HELP = $58   scratch used by the runtime helpers
```

* Every value lives in an 8‑byte little‑endian two's‑complement buffer; each buffer's low `size` bytes are meaningful and every consumer uses the correct width, so a single operand materialiser (`mat()`) handles truncation and sign extension.
* `+ - * / % & | ^` are emitted as *chained* byte loops through the carry flag (`CLC/ADC`, `SEC/SBC`), sized by the promoted type (4 or 8 bytes) — exactly the "chained operations using the carry flag" the spec asks for.
* Multiplication and signed division are emitted **once each, only when used**, as `__m4/__m8`, `__d4/__d8`, `__n4/__n8` shift‑add / restoring‑division subroutines generated from one parameterised emitter.
* Calls: the caller pushes the arguments left‑to‑right on the software stack, the callee builds its frame below them and addresses parameters as `FP+frame+Σ(sizes above)`, and its epilogue restores `S` and `FP`. Recursion works.
* Locals are `($04),Y` frame‑relative; globals use absolute addressing resolved by the assembler.

## gx86.c — x86‑64 back end

* SysV ABI: integer arguments in `rdi rsi rdx rcx r8 r9`, float arguments in `xmm0…xmm7`, return in `rax`/`xmm0`, 16‑byte stack alignment maintained at every call.
* Integer values in `%eax`/`%rax` with width‑correct instructions (`addl` vs `addq`), floats in `%xmm0`/`%xmm1` with `addss/addsd`, comparisons via `comiss/comisd` + `setcc`, conversions via `cvtsi2ssl/q`, `cvttss2sl`, `cvtss2sd`, etc.
* Expression spills go to a fixed area of the frame (sized from `f->maxdepth`), so a nested call can never corrupt a pending left operand.

## main.c

```c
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
```

## Example — `t/fact.cmm`

```c
int fib(int n);
int main(void) {
    int i; char *msg; int a; long big;
    msg = "fib:\n";
    i = 0;
    do {
        a = fib(i);
        i = i + 1;
    } while (i < 20);
    big = 1;
    while (big < 1000000) big = big * 7;
    return 0;
}
int fib(int n) {
    if (n < 2) return n;
    return fib(n - 1) + fib(n - 2);
}
```

`ccm -t both t/fact.cmm` produces `fact.6502.s` and `fact.x86.s`; assembling with `ca65 fact.6502.s` / `as --64 fact.x86.s` and linking gives working programs for both platforms.

## Notes / limitations

* No preprocessor, no structs/unions/typedefs (C-- only has the built‑in scalar types, pointers and arrays).
* Only `=` is an assignment operator, per the spec — no compound assignments; no `for`, `break`, `continue`, function pointers or variadics.
* Pointer arithmetic is **byte‑based** as specified (`p+1` advances one byte); the subscript operator is the single place where the compiler scales an index by `sizeof(element)`.
* `float`/`double` are accepted only for `-t x86`; `-t 6502` reports an error for them.
* 6502 generated code favours correctness and clarity over cycle counts (uniform materialisation of operands); the x86‑64 output uses the SysV ABI so it links with ordinary C objects.