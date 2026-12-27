#include "ccm.h"
static FILE *out;
#define E(...) fprintf(out,__VA_ARGS__)
static long L;                      /* label counter */
static long delta;                  /* frame bias: local off -> -(off+delta)(%rbp) */
static int  vdep;

/* ---------- operand helpers ---------- */
static const char *slot(long off){ return xf("%ld(%%rbp)",-(off+delta)); }
static const char *slotx(long off){return xf("-%ld(%%rbp)",off+delta); }
static const char *glab(Sym *s){ return s->name; }

/* ---------- integer value handling ----------
   int  values live in %eax (32-bit semantics, upper bits are don't care)
   long values live in %rax
*/
static void ev(Expr *e);                       /* -> %eax/%rax or %xmm0 */
static void spill(void){ E("        mov%s %%a%s, %s\n","", 0,0); }      /* see below */

static void acc_spill(void){                     /* current int acc -> frame slot */
    E("        movq %%rax, %s\n", slotx(vdep)); vdep++; vdep--; }
static void acc_restore(void){ E("        movq %s, %%rax\n", slotx(vdep-1)); }
static void ev(Expr *e){
    switch(e->k){
    case N_CONST:
        if(isfl(e->type)) E("        movq %s, %%xmm0\n", slot(e->sym?e->sym->off:0));
        else              E("        movq %s, %%rax\n", "const");  /* see fold below */
        break;
    case N_NAME: {
        Sym *s=e->sym;
        if(s->isglob){
            if(s->type->k==TK_CHAR) E("        movsbl %s, %%eax\n", s->name);
            else if(s->type->k==TK_SHORT) E("        movswl %s, %%eax\n", s->name);
            else if(s->type->k==TK_INT)   E("        movl %s, %%eax\n", s->name);
            else                          E("        movq %s, %%rax\n", s->name);
        } else {
            const char *o=slot(s->off);
            if(s->type->k==TK_CHAR)   E("        movsbl %s, %%eax\n", o);
            else if(s->type->k==TK_SHORT) E("        movswl %s, %%eax\n", o);
            else if(s->type->k==TK_INT)   E("        movl %s, %%eax\n", o);
            else                          E("        movq %s, %%rax\n", o);
        }
        break; }
    case N_UN:
        ev(e->a);
        if(e->uo==U_NEG){ if(e->type->size==4)E("        negl %%eax\n");else E("        negq %%rax\n"); }
        else if(e->uo==U_BNOT){ if(e->type->size==4)E("        notl %%eax\n");else E("        notq %%rax\n"); }
        else { E("        testq %%rax,%%rax\n        sete %%al\n        movzbl %%al,%%eax\n"); }
        break;
    case N_ASSIGN: ev_assign(e); break;
    case N_BIN:    ev_bin(e); break;
    case N_CALL:   ev_call(e); break;
    default: err("bad expression"); break;
    }
}
static void ev_call(Expr *e){
    long iregs=0,fregs=0,nstack=0;
    /* evaluate arguments left-to-right into registers/stack slots */
    for(int i=0;i<e->nargs;i++){
        Expr *a=e->args[i]; Type *pt=e->fn->params[i]->type;
        if(isfl(pt)){
            ev(a);
            if(fregs<8){ E("        mov%s %%xmm0,%%%%xmm%d\n",
                          pt->size==4?"ss":"sd", fregs); fregs++; }
            else { E("        mov%s %%xmm0, %s\n", pt->size==4?"ss":"sd", stackslot(nstack)); nstack++; }
        } else {
            ev(a);
            if(iregs<6){ E("        mov%s %%%%r%s\n", pt->size==4?"l":"q",
                          (const char*[]){"di","si","dx","cx","8","9"}[iregs]); iregs++; }
            else { E("        mov%s %%rax, %s\n", pt->size==4?"l":"q", stackslot(nstack)); nstack++; }
        }
    }
    if(nstack&1) E("        subq $8,%%rsp\n");            /* keep 16-byte alignment */
    E("        call %s\n", e->fn->name);
    if(nstack&1) E("        addq $8,%%rsp\n");
    if(e->fn->ret->k!=TK_VOID){
        if(isfl(e->fn->ret)) E("        mov%s %%xmm0,%%%%xmm0\n", e->fn->ret->size==4?"ss":"sd");
        else if(e->fn->ret->size==4) E("        movl %%eax,%%eax\n");
    }
}
static void gen_func(Func *f){
    long locals=0; for(int i=0;i<f->nparams;i++) locals+=tsz(f->params[i]->type);
    delta = (f->maxdepth*8 + 15) & ~15L;                  /* spill area */
    E("\n        .globl %s\n%s:\n", f->name, f->name);
    E("        pushq   %%rbp\n        movq    %%rsp,%%rbp\n");
    long N = locals + delta; N=(N+15)&~15;
    E("        subq    $%ld,%%rsp\n", N);
    /* park register arguments in their frame slots */
    ...
}
