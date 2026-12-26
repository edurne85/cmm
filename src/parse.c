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
