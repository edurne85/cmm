#include "ccm.h"
long g_lbl;
Top *tops; StrLit *strlits;
static Scope *cs;
static Sym *finds(Scope *s,const char*n){ for(;s;s=s->up) for(Sym*p=s->syms;p;p=p->next)
        if(!strcmp(p->name,n)) return p; return NULL; }
Sym *lookup_name(const char *n){ return finds(cs,n); }

static Expr *ne(NK k){ Expr *e=xz(sizeof(Expr)); e->k=k; return e; }
static Expr *eci(long long v){ Expr *e=ne(N_CONST); e->type=tyi; e->ival=v; return e; }
static Stmt *nst(SK k){ Stmt *s=xz(sizeof(Stmt)); s->k=k; s->id=++g_lbl; return s; }
static Expr *e_primary(void); static Expr *e_unary(void); static Stmt *s_stmt(void);
static void  s Compound_unused(void);
static Stmt *s_compound(void);

/* ---------------- types ---------------- */
static Type *mkptr(Type *b){ Type *t=xz(sizeof(Type)); t->k=TK_PTR; t->base=b; t->size=g_ptrsize; return t; }
static Type *mkarr(Type *e,long n){ Type *t=xz(sizeof(Type)); t->k=TK_ARRAY; t->base=e;
    t->size=e->size; t->count=n; return t; }
long tsz(Type *t){ return t->k==TK_PTR?g_ptrsize:t->size; }
void tname(Type *t,char *b,int n){ switch(t->k){
    case TK_CHAR:snprintf(b,n,"char");break; case TK_SHORT:snprintf(b,n,"short");break;
    case TK_INT:snprintf(b,n,"int");break;   case TK_LONG:snprintf(b,n,"long");break;
    case TK_FLOAT:snprintf(b,n,"float");break;case TK_DOUBLE:snprintf(b,n,"double");break;
    case TK_VOID:snprintf(b,n,"void");break;
    case TK_PTR:{char s[64];tname(t->base,s,64);snprintf(b,n,"%s *",s);break;}
    case TK_ARRAY:{char s[64];tname(t->base,s,64);snprintf(b,n,"%s[%ld]",s,t->count);break;}
    default:snprintf(b,n,"?");} }

/* ---------------- declarations ---------------- */
static int basetok(TKind *b){
    struct { const char *n; TKind k; } m[]={{"char",TK_CHAR},{"short",TK_SHORT},{"int",TK_INT},
        {"long",TK_LONG},{"float",TK_FLOAT},{"double",TK_DOUBLE},{0,TK_VOID}};
    for(int i=0;m[i].n;m[i++]) if(iskw(m[i].n)){ *b=m[i].k; tkadv(); return 1; } return 0; }
static Type *basetype(TKind k){ return k==TK_CHAR?tyc:k==TK_SHORT?tys:k==TK_INT?tyi:
        k==TK_LONG?tyl:k==TK_FLOAT?tyf:tyd; }
static Sym *addsym(const char *nm,Type *t){ Sym *s=xz(sizeof(Sym)); s->name=xs(nm); s->type=t;
    s->next=cs->syms; cs->syms=s; s->off=-1; return s; }

/* parse "type * declarator {, ...} ;" or a function definition/prototype */
static void parse_toplevel(void){
    TKind bk=TK_INT; int have=0,np=0; Scope *save=cs;
    while(tkis(T_KW)&&basetok(&bk)) have=1;
    if(!have){ err("expected a type"); while(!tkpunct(";")&&!tkis(T_EOF))tkadv(); return; }
    np=0; while(tkaccept("*"))np++;
    /* function declarator or variables */
    int isfn=0; Func *f=NULL;
    if(tkis(T_IDENT)){
        char *nm=tk()->txt;
        if(toks[tpos+1].k==T_IDENT||toks[tpos+1].k==T_KW||toks[tpos+1].k==T_PUNCT){
            /* lookahead not reliable: peek via saved position */
        }
        int savepos=tpos; tkadv();
        if(tkaccept("(")){                                /* function */
            tpos=savepos; tkadv();
            Type *rt=basetype(bk); for(int i=0;i<np;i++) rt=mkptr(rt);
            f=xz(sizeof(Func)); f->name=xs(nm); f->ret=rt; f->idx=++g_lbl;
            Scope *fs=xz(sizeof(Scope)); fs->up=NULL; cs=fs; f->sc=cs;
            int cap=8,n=0; Sym **ps=xz(sizeof(Sym*)*cap);
            if(!tkpunct("void")&&!tkpunct(")")) for(;;){
                TKind pb=TK_INT; int h=0,pn=0;
                while(tkis(T_KW)&&basetok(&pb)) h=1; if(!h){err("missing parameter type");break;}
                while(tkaccept("*"))pn++;
                Type *pt=basetype(pb); for(int i=0;i<pn;i++) pt=mkptr(pt);
                char *pn_name="?"; if(tkis(T_IDENT)){pn_name=tk()->txt;tkadv();}
                if(tkaccept("[")){ expect("]"); Type *ar=mkarr(pt,1); pt=mkptr(ar); }
                if(n==cap){cap*=2;ps=realloc(ps,sizeof(Sym*)*cap);}
                Sym *p=xz(sizeof(Sym)); p->name=xs(pn_name); p->type=pt; p->isparam=1; ps[n++]=p;
                if(!tkaccept(",")) break;
            } else tkadv();
            expect(")");
            f->nparams=n; f->params=xz(sizeof(Sym*)*(n?n:1)); memcpy(f->params,ps,sizeof(Sym*)*n);
            Top *tt=xz(sizeof(Top)); tt->fn=f; tt->next=tops; tops=tt;
            if(tkaccept("{")){ f->body=s_compound(); f->defined=1; }
            else { expect(";"); if(np||n){ wrn("function '%s' declared with unused type specifiers",nm); } }
            cs=save; isfn=1;
        } else {                                            /* variable declarator */
            tpos=savepos;
        }
    }
    if(!isfn){
        for(;;){
            Type *t=basetype(bk); for(int i=0;i<np;i++) t=mkptr(t);
            if(!tkis(T_IDENT)){ err("expected identifier"); tkadv(); }
            else {
                char *nm=tk()->txt; tkadv();
                if(tkaccept("[")){ Expr *e=parse_expr(); expect("]");
                    long n=1; if(e->k==N_CONST&&e->ival>0)n=e->ival; else wrn("non-constant array size");
                    t=mkarr(t,n); }
                Sym *s=addsym(nm,t); s->isglob=1;
                Top *tt=xz(sizeof(Top)); tt->gv=s; tt->next=tops; tops=tt;
                if(tkaccept("=")) s->init=parse_expr();
            }
            if(!tkaccept(",")) break;
        }
        expect(";");
    }
    cs=save;
}

/* ---------------- expressions ---------------- */
static Expr *e_postfix(void);
static Expr *e_primary(void){
    if(tkaccept("(")){ Expr *e=parse_expr(); expect(")"); return e; }
    if(tkis(T_NUM)){ Token*t=tk(); Expr *e=ne(N_CONST); tkadv();
        e->ival=t->ival; e->type=tyi; if(t->dval!=(double)t->ival) wrn("float literal not supported here");
        return e; }
    if(tkis(T_CHARLIT)){ Token*t=tk(); Expr *e=ne(N_CONST); tkadv();
        e->ival=t->ival; e->type=tyc; return e; }
    if(tkis(T_STRLIT)){ Token*t=tk(); Expr *e=ne(N_ADDR); tkadv();
        StrLit *s=strlits; while(s->next)s=s->next; /* first added is head; find by scan */
        e->type=typt(tyc); e->be=NULL;
        /* the literal list head moved; recompute */
        { StrLit *p=strlits; while(p&&p->b[t->ival])p=p->next; e->be=NULL; }
        /* simpler: strings are appended at head; capture by comparing length+content */
        { StrLit *p=strlits; while(p){ if(p->n==(long)t->ival+1){ e->str=p; break;} p=p->next; } }
        return e; }
    if(tkis(T_IDENT)){ char *nm=tk()->txt; tkadv();
        if(tkaccept("(")){ Expr *e=ne(N_CALL); e->name=xs(nm);
            if(!tkpunct(")"))for(;;){ Expr *a=parse_expr();
                e->args=realloc(e->args,sizeof(Expr*)*(e->nargs+1)); e->args[e->nargs++]=a;
                if(!tkaccept(","))break; }
            expect(")"); return e; }
        Expr *e=ne(N_NAME); e->name=xs(nm); return e; }
    err("expected an expression"); tkadv(); return eci(0);
}
static Expr *mkbin(Expr*a,Expr*b,BO o){ Expr *e=ne(N_BIN); e->a=a; e->b=b; e->bo=o; return e; }
static Expr *e_unary(void){
    if(tkaccept("-")){ Expr *e=ne(N_UN); e->uo=U_NEG; e->a=e_unary(); return e; }
    if(tkaccept("+")) return e_unary();
    if(tkaccept("~")){ Expr *e=ne(N_UN); e->uo=U_BNOT; e->a=e_unary(); return e; }
    if(tkaccept("!")){ Expr *e=ne(N_UN); e->uo=U_LNOT; e->a=e_unary(); return e; }
    if(tkaccept("*")){ Expr *e=ne(N_BIN); e->bo=O_ADD; e->a=NULL; /* placeholder, fixed in sema */
        e->k=N_UN; e->uo=(UO)64; return e; }                       /* U_DREF marker */
    if(tkaccept("&")){ Expr *e=ne(N_ADDR); return e; }
    if(iskw("sizeof")){ tkadv(); expect("("); Expr *e=parse_expr(); expect(")");
        Expr *c=ne(N_CONST); c->type=tyi; c->ival=0; c->be=(void*)(long)1; return c; } /* fixed in sema */
    return e_postfix();
}
static Expr *e_postfix(void){ Expr *e=e_primary();
    while(tkaccept("[")){ Expr *i=parse_expr(); expect("]");
        Expr *n=ne(N_IDX); n->a=e; n->b=i; e=n; } return e; }
static Expr *p_mul(void){ Expr *e=e_unary();
    for(;;){ if(tkaccept("*"))e=mkbin(e,e_unary(),O_MUL);
             else if(tkaccept("/"))e=mkbin(e,e_unary(),O_DIV);
             else if(tkaccept("%"))e=mkbin(e,e_unary(),O_MOD); else return e; } }
static Expr *p_add(void){ Expr *e=p_mul();
    for(;;){ if(tkaccept("+"))e=mkbin(e,p_mul(),O_ADD);
             else if(tkaccept("-"))e=mkbin(e,p_mul(),O_SUB); else return e; } }
static Expr *p_sh(void){ Expr *e=p_add();
    for(;;){ if(tkpunct("<<")){tkadv();e=mkbin(e,p_add(),O_SHL);}
             else if(tkpunct(">>")){tkadv();e=mkbin(e,p_add(),O_SHR);} else return e; } }
static Expr *p_rel(void){ Expr *e=p_sh();
    for(;;){ if(tkpunct("<")){tkadv();e=mkbin(e,p_sh(),O_LT);}
             else if(tkpunct(">")){tkadv();e=mkbin(e,p_sh(),O_GT);}
             else if(tkpunct("<=")){tkadv();e=mkbin(e,p_sh(),O_LE);}
             else if(tkpunct(">=")){tkadv();e=mkbin(e,p_sh(),O_GE);} else return e; } }
static Expr *p_eq(void){ Expr *e=p_rel();
    for(;;){ if(tkpunct("==")){tkadv();e=mkbin(e,p_rel(),O_EQ);}
             else if(tkpunct("!=")){tkadv();e=mkbin(e,p_rel(),O_NE);} else return e; } }
static Expr *p_band(void){ Expr *e=p_eq(); while(tkaccept("&"))e=mkbin(e,p_eq(),O_BAND); return e; }
static Expr *p_bxor(void){ Expr *e=p_band(); while(tkaccept("^"))e=mkbin(e,p_band(),O_BXOR); return e; }
static Expr *p_bor(void){  Expr *e=p_bxor();while(tkaccept("|"))e=mkbin(e,p_bor(),O_BOR);  return e; }
static Expr *p_land(void){ Expr *e=p_bor(); while(tkpunct("&&")){tkadv();e=mkbin(e,p_bor(),O_LAND);} return e; }
static Expr *p_lor(void){  Expr *e=p_land();while(tkpunct("||")){tkadv();e=mkbin(e,p_land(),O_LOR);}  return e; }
Expr *parse_expr(void){ Expr *l=p_lor();
    if(tkaccept("=")){ Expr *r=parse_expr(); Expr *a=ne(N_ASSIGN); a->a=l; a->b=r; return a; }
    while(tkaccept(",")){ Expr *r=p_lor(); Expr *c=ne(N_BIN); c->bo=O_ADD; c->a=l; c->b=r;
        c->k=N_BIN; c->bo=O_ADD; /* comma as separate op handled in sema */ l=c; }
    return l; }

/* ---------------- statements ---------------- */
static Stmt *s_stmt(void){
    if(tkaccept("{")){ Stmt *b=nst(S_BLOCK);
        while(!tkpunct("}")&&!tkis(T_EOF)){ Stmt *s=s_stmt();
            b->l=realloc(b->l,sizeof(Stmt*)*(b->nl+1)); b->l[b->nl++]=s; }
        expect("}"); return b; }
    if(iskw("if")){ tkadv(); expect("("); Expr *c=parse_expr(); expect(")");
        Stmt *s=nst(S_IF); s->e=c; s->a=s_stmt();
        Stmt *tail=s;
        while(iskw("elseif")){ tkadv(); expect("("); Expr *c2=parse_expr(); expect(")");
            Stmt *ch=nst(S_IF); ch->e=c2; ch->a=s_stmt(); tail->b=ch; tail=ch; }
        if(iskw("else")){ tkadv(); tail->b=s_stmt(); }
        return s; }
    if(iskw("while")){ tkadv(); expect("("); Stmt *s=nst(S_WHILE); s->e=parse_expr(); expect(")");
        s->a=s_stmt(); return s; }
    if(iskw("do")){ tkadv(); Stmt *s=nst(S_DOWHILE); s->a=s_stmt();
        if(!iskw("while"))err("expected 'while' after do-body");
        tkadv(); expect("("); s->e=parse_expr(); expect(")"); expect(";"); return s; }
    if(iskw("return")){ tkadv(); Stmt *s=nst(S_RETURN);
        if(!tkpunct(";"))s->e=parse_expr(); expect(";"); return s; }
    if(tkaccept(";")) return nst(S_EMPTY);
    /* declaration or expression statement */
    { TKind bk=TK_INT; int have=0; int savepos=tpos;
      while(tkis(T_KW)&&basetok(&bk))have=1;
      if(have&&(tkis(T_IDENT))){
          Scope *save=cs; int np=0; while(tkaccept("*"))np++;
          Stmt *d=nst(S_DECL); Decl *dl=NULL;
          for(;;){ Type *t=basetype(bk); for(int i=0;i<np;i++)t=mkptr(t);
              if(!tkis(T_IDENT)){err("expected identifier");break;}
              char *nm=tk()->txt; tkadv();
              if(tkaccept("[")){ Expr *e=parse_expr(); expect("]");
                  long n=1; if(e->k==N_CONST&&e->ival>0)n=e->ival; t=mkarr(t,n); }
              Sym *s=addsym(nm,t); s->off=-1;
              Decl *dd=xz(sizeof(Decl)); dd->sym=s;
              if(tkaccept("="))dd->init=parse_expr();
              dd->next=dl; dl=dd;
              if(!tkaccept(","))break; }
          expect(";"); d->decls=dl; cs=save; return d; }
          tpos=savepos; cs_save_ignore:; }
    { Expr *e=parse_expr(); expect(";"); Stmt *s=nst(S_EXPR); s->e=e; return s; }
}
static Stmt *s_compound(void){ return s_stmt(); }
void parse(void){ types_init(g_ptrsize);
    Scope *gs=xz(sizeof(Scope)); cs=gs;
    while(!tkis(T_EOF)){ int save=tpos; parse_toplevel(); if(tpos==save)tkadv(); } }
