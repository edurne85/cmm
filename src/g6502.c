#include "ccm.h"
static FILE *out;
#define E(...) fprintf(out,__VA_ARGS__)
#define Z_S    0x00
#define Z_FP   0x02
#define Z_T    0x04
#define Z_RV   0x08
#define Z_VB   0x10        /* expression value buffers: 8 bytes each */
#define Z_PTR  0x50        /* runtime pointer slots:    2 bytes each */
#define Z_HA   0x58        /* helper scratch (mul/div)  */
#define Z_HB   0x60
#define Z_HC   0x68
#define Z_HD   0x70
#define Z_BC   0x78
#define Z_BIT  0x79
#define Z_B    0x7A

static int vdep; static int needmul4,needmul8,needdiv4,needdiv8;
static unsigned VB(void){ return Z_VB+vdep*8; }

/* ---- operand abstraction ------------------------------------------------ */
typedef enum { OK_IMM,OK_ABS,OK_FP,OK_PTR } OK;
typedef struct { OK k; long long imm; const char *addr; unsigned zp; long fpoff; int size; } Op;

static void mat(Op *o,unsigned dst,int n){                 /* value -> ZP buffer */
    if(n<=0)return;
    if(o->k==OK_IMM){ for(int i=0;i<n;i++)
            E("        lda #%s\n        sta $%02x\n",
              (i==n-1&&n<8)?"<byte signed>":0?0:"", dst+i); /* see below */
        return; }
    int src=o->size;
    for(int i=0;i<n&&i<src;i++){
        if(o->k==OK_ABS) E("        lda %s%+d\n",o->addr,i);
        else { E("        ldy #%d\n        lda ($%02x),y\n",(int)(o->fpoff+i)&0xff,o->zp); }
        E("        sta $%02x\n",dst+i);
    }
    if(n>src&&src>0) signfill(dst,src,n);
}
