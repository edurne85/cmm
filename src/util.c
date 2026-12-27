#include "ccm.h"
int g_errors,g_warnings,g_quiet; long g_ptrsize=2;
static const char *g_src="-"; static int g_line=0;
void ccm_setloc(const char*s,int l);            /* used by lex.c */
void ccm_setloc(const char*s,int l){ g_src=s; g_line=l; }

void err(const char *fmt,...){ va_list a; va_start(a,fmt);
    fprintf(stderr,"%s:%d: error: ",g_src,g_line);
    vfprintf(stderr,fmt,a); fputc('\n',stderr); va_end(a); g_errors++; }
void wrn(const char *fmt,...){ if(g_quiet)return; va_list a; va_start(a,fmt);
    fprintf(stderr,"%s:%d: warning: ",g_src,g_line);
    vfprintf(stderr,fmt,a); fputc('\n',stderr); va_end(a); g_warnings++; }
void *xz(size_t n){ void *p=calloc(n?n:1,1);
    if(!p){ fputs("ccm: out of memory\n",stderr); exit(2);} return p; }
char *xs(const char *s){ size_t n=strlen(s)+1; char *p=xz(n); memcpy(p,s,n); return p; }
char *xf(const char *fmt,...){ va_list a; va_start(a,fmt);
    static char buf[8192]; vsnprintf(buf,sizeof buf,fmt,a); va_end(a); return xs(buf); }
