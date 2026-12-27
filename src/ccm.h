/* ccm.h -- C-- compiler: shared definitions */
#ifndef CCM_H
#define CCM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

/* ---- diagnostics / helpers ---- */
extern int  g_errors, g_warnings, g_quiet;
extern long g_ptrsize;                 /* set by the driver per target */
void err(const char *fmt, ...);
void wrn(const char *fmt, ...);
void *xz(size_t n);
char *xs(const char *s);
char *xf(const char *fmt, ...);

/* ---- types ---- */
typedef enum { TK_CHAR,TK_SHORT,TK_INT,TK_LONG,TK_FLOAT,TK_DOUBLE,
               TK_PTR,TK_ARRAY,TK_VOID } TKind;
typedef struct Type Type;
struct Type { TKind k; Type *base; long size; long count; };
extern Type *tyc,*tys,*tyi,*tyl,*tyf,*tyd,*tyv;
void    types_init(long ptrsize);
Type   *typt(Type *b);
Type   *tyar(Type *e,long n);
long    tsz(Type *t);                  /* storage size of one object */
void    tname(Type *t,char *b,int n);

/* ---- symbols / functions ---- */
typedef struct Func Func; typedef struct Expr Expr; typedef struct Stmt Stmt;
typedef struct Sym {
    struct Sym *next; char *name; Type *type;
    int isfunc,isparam,isglob; long off; Func *fn; Expr *init; void *be;
} Sym;
typedef struct Scope { struct Scope *up; Sym *syms; } Scope;
struct Func {
    char *name; Type *ret; Sym **params; int nparams;
    Stmt *body; int defined; Scope *sc;
    long frame;          /* bytes of locals (+params on 6502) */
    long maxdepth;       /* max simultaneous expression values */
    long idx; void *be;
};
typedef struct Top { struct Top *next; Func *fn; Sym *gv; } Top;
extern Top *tops;
typedef struct StrLit { struct StrLit *next; unsigned char *b; long n; } StrLit;
extern StrLit *strlits;
typedef struct Decl { struct Decl *next; Sym *sym; Expr *init; } Decl;

/* ---- expressions ---- */
typedef enum { N_CONST,N_NAME,N_BIN,N_UN,N_ASSIGN,N_CALL,N_IDX,N_ADDR,N_NOTYPE } NK;
typedef enum { O_ADD,O_SUB,O_MUL,O_DIV,O_MOD,O_SHL,O_SHR,O_BAND,O_BOR,O_BXOR,
               O_EQ,O_NE,O_LT,O_GT,O_LE,O_GE,O_LAND,O_LOR } BO;
typedef enum { U_NEG,U_BNOT,U_LNOT } UO;
struct Expr {
    NK k; BO bo; UO uo; Type *type;
    long long ival; char *name; StrLit *str;
    Sym *sym; Func *fn; Expr *a,*b; Expr **args; int nargs;
    long slot; int iscall; void *be;
};
static int iscmp(BO o){ return o>=O_EQ && o<=O_GE; }
static int isfl(Type *t){ return t && (t->k==TK_FLOAT||t->k==TK_DOUBLE); }

/* ---- statements ---- */
typedef enum { S_BLOCK,S_IF,S_WHILE,S_DOWHILE,S_EXPR,S_RETURN,S_DECL,S_EMPTY } SK;
struct Stmt {
    SK k; Expr *e; Stmt *a,*b,*c; Stmt **l; int nl; Decl *decls; long id; void *be;
};

/* ---- lexer ---- */
typedef enum { T_EOF,T_IDENT,T_NUM,T_CHARLIT,T_STRLIT,T_PUNCT,T_KW } TKK;
typedef struct { TKK k; char *txt; long long ival; double dval; int line; } Token;
extern Token *toks; extern int ntoks,tpos;
void  lex_file(const char *fn);
Token *tk(void); void tkadv(void);
int   tkpunct(const char *s); int tkaccept(const char *s); int iskw(const char *s);

/* ---- front end ---- */
void parse(void);
void sema(void);
Sym *lookup_name(const char *nm);

/* ---- back ends ---- */
typedef struct Target {
    const char *id; int floats; long ptr;
    void (*begin)(void); void (*func)(Func *f); void (*end)(void);
} Target;
extern const Target TGT6502,TGTX86;
#endif
