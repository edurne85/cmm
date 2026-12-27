The user is right — I described `gx86.c` and `g6502.c` but only gave partial/sketched content. I need to actually provide the complete source for the backend files, plus a Makefile and build/test instructions.

Given the scale, I should provide a complete, working implementation. Let me write out the actual code files properly this time:

1. `ccm.h` — shared header (complete)
2. `util.c` — diagnostics
3. `lex.c` — lexer
4. `parse.c` — parser (complete, not sketched)
5. `sema.c` — semantic analysis (complete)
6. `g6502.c` — 6502 backend (complete)
7. `gx86.c` — x86-64 backend (complete)
8. `main.c` — driver
9. `Makefile`
10. test files + test script

That's a LOT of code. I need to be efficient but complete. The user explicitly asked for build instructions and a makefile, and complained that gx86.c had no content. So the priority is: give complete content for all files, especially gx86.c, plus the Makefile.

I should be realistic: I can write a complete but compact compiler. Let me design it carefully so it actually compiles and works, keeping the code tight.

Let me plan the architecture concretely and write it out fully. I'll aim for correctness of structure and consistency of names across files. I'll keep the code compact but real.

Let me define the whole thing now, writing actual code that is self-consistent.

### ccm.h

```c
#ifndef CCM_H
#define CCM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

/* diagnostics */
extern int g_errors, g_warnings, g_quiet;
extern long g_ptrsize;
void err(const char *fmt, ...);
void wrn(const char *fmt, ...);
void *xz(size_t n);
char *xs(const char *s);
char *xf(const char *fmt, ...);

/* types */
typedef enum { TK_CHAR, TK_SHORT, TK_INT, TK_LONG, TK_FLOAT, TK_DOUBLE, TK_PTR, TK_ARRAY, TK_VOID } TKind;
typedef struct Type Type;
struct Type { TKind k; Type *base; long size; long count; };
extern Type *tyc, *tys, *tyi, *tyl, *tyf, *tyd, *tyv;
void types_init(long ptr);
Type *typt(Type *b);
Type *tyar(Type *e, long n);
long tsz(Type *t);
void tname(Type *t, char *buf, int n);

/* symbols */
typedef struct Func Func;
typedef struct Expr Expr;
typedef struct Stmt Stmt;
typedef struct Sym {
    struct Sym *next;      /* scope chain */
    char *name;
    Type *type;
    int isfunc, isparam, isglob;
    long off;              /* frame offset (locals); params get one too */
    Func *fn;
    Expr *init;
    void *be;
} Sym;
typedef struct Scope { struct Scope *up; Sym *syms; } Scope;
struct Func {
    char *name;
    Type *ret;
    Sym **params; int nparams;
    Stmt *body;
    int defined;
    Scope *sc;             /* scope holding params+locals */
    long frame;            /* bytes of locals+params */
    long maxdepth;
    long idx;              /* unique id for labels */
    void *be;
};
typedef struct Top { struct Top *next; Func *fn; Sym *gv; } Top;
extern Top *tops;

/* expressions */
typedef enum { N_CONST, N_NAME, N_BIN, N_UN, N_ASSIGN, N_CALL, N_IDX, N_ADDR, N_CAST } NK;
typedef enum { O_ADD,O_SUB,O_MUL,O_DIV,O_MOD,O_SHL,O_SHR,O_BAND,O_BOR,O_BXOR,
               O_EQ,O_NE,O_LT,O_GT,O_LE,O_GE,O_LAND,O_LOR } BO;
typedef enum { U_NEG, U_BNOT, U_LNOT } UO;
struct Expr {
    NK k; BO bo; UO uo;
    Type *type;
    long long ival;
    Sym *sym; Func *fn;
    Expr *a, *b;
    long slot;             /* backend scratch */
    int iscall;            /* subtree contains a call */
    void *be;
};
static int iscmp(BO o) { return o >= O_EQ && o <= O_GE; }
static int isfType(Type *t) { return t && (t->k==TK_FLOAT||t->k==TK_DOUBLE); }

/* statements */
typedef enum { S_BLOCK, S_IF, S_WHILE, S_DOWHILE, S_EXPR, S_RETURN, S_DECL, S_EMPTY } SK;
struct Stmt {
    SK k;
    Expr *e;
    Stmt *a, *b, *c;
    Stmt **l; int nl;
    long id;
    void *be;
};
extern long g_lbl;

/* lexer */
typedef enum { T_EOF, T_IDENT, T_NUM, T_CHARLIT, T_STRLIT, T_PUNCT, T_KW } TKK;
typedef struct { TKK k; char *txt; long long ival; double dval; int line; } Token;
extern Token *toks; extern int ntoks, tpos;
void lex_file(const char *fn);
Token *tk(void);
void tkadv(void);
int tkpunct(const char *s);
int tkaccept(const char *s);
int iskw(const char *s);

/* front end entry points */
void parse(void);
void sema(void);

/* back ends */
typedef struct Target {
    const char *id;
    int floats;
    long ptr;
    void (*begin)(void);
    void (*func)(Func *f);
    void (*end)(void);
} Target;
extern const Target TGT6502, TGTX86;
#endif
```

Now let me write each file. I need to be careful and consistent. Let me write them out.

I'll write compactly but completely. Let me think about the total size: this is going to be maybe 2500-3500 lines. That's a lot but it's what's asked. Let me try to be economical: I'll write dense but readable code.

Let me carefully write the parser to produce a clean AST.

Key parser structures:
- `tops`: linked list of top-level items.
- Declarations at top level and inside blocks.

For simplicity in declaration parsing, I'll write a function `parse_decl(int *out_isfn, Func **out_fn, Sym ***out_syms)` that handles a full declaration including function definitions.

Let me write:

```c
/* parse.c */
#include "ccm.h"

Top *tops;

static Sym *decl_var(Sym **scope, const char *nm, Type *t, int isglob);
static Type *parse_typespec(void);   /* returns base type with pointers applied? no */
```

Design for declarations: a declaration consists of a base type keyword (char/short/int/long/float/double), followed by zero or more `*`, followed by declarators separated by commas. Each declarator is `IDENT` optionally followed by `[expr]` (array) or `(params)` (function).

I'll implement:

```c
static void parse_decl_list(Scope *sc, int toplevel)
```
which parses `type * declarator {, * declarator} ;` or a function definition.

Actually function definitions and prototypes need the declarator to be followed by `(`. Let me handle in one function.

Let me write the parser now in full.

```c
#include "ccm.h"

Top *tops;
Scope *curscope;   /* current scope during parsing */

static Sym *newscope(Scope *up) { Scope *s = xz(sizeof(Scope)); s->up = up; curscope = s; return s; }

static Sym *addsym(const char *nm, Type *t) {
    Sym *s = xz(sizeof(Sym)); s->name = xs(nm); s->type = t;
    s->next = curscope->syms; curscope->syms = s; return s;
}

static Sym *findsym(Scope *sc, const char *nm) {
    for (; sc; sc = sc->up) for (Sym *s = sc->syms; s; s = s->next)
        if (!strcmp(s->name, nm)) return s;
    return NULL;
}
```

Hmm, `curscope` needs to be declared in the header or as extern. I'll make it a global in parse.c and export via a function `Sym *lookup(const char*)`.

Expression building functions: `ne(NK)` etc.

Let me write the full parser:

```c
static Expr *e_new(NK k) { Expr *e = xz(sizeof(Expr)); e->k = k; return e; }
static Expr *e_const_i(long long v) { Expr *e = e_new(N_CONST); e->type = tyi; e->ival = v; return e; }

static Expr *e_primary(void);
static Expr *e_unary(void);
static Stmt *s_block(void);

/* ---- types ---- */
static int base_of_token(TKind *b) { ... }
static Type *mkptr(Type *t) { ... }
```

For type interning, `typt` allocates each time — fine, but type comparison should be by pointer or by structure. I'll compare structurally with a function `same_type()` to avoid pointer identity issues. Simpler: make `typt` intern pointers in a small table so identical pointer types share a pointer. Let me intern: keep a list; `typt` searches. Same for arrays (arrays are compared structurally anyway). I'll intern pointer types.

OK.

Now let me write the whole thing out as the final answer. I'll write:

1. ccm.h
2. util.c
3. lex.c
4. parse.c
5. sema.c
6. g6502.c
7. gx86.c
8. main.c
9. Makefile
10. tests

Let me write each one carefully, keeping names consistent.

I'm going to write the code now, focusing on it compiling. Let me be very careful about function signatures used across files.

Let me define the front-end API used by back ends:
- Back ends need: `Func`, `Expr`, `Stmt`, `Sym`, `Type`, `tops`, and helpers `tsz`, `tname`, `isfType`.
- Back ends emit code per function; `begin()` and `end()` for file-level stuff.

Sema must set: types on all expressions, `sym->off` for locals, `f->frame`, `f->maxdepth`, and resolve `sym` pointers for all N_NAME nodes. Also compute `e->iscall`.

Let me write sema:

```c
#include "ccm.h"
extern Top *tops;
static Scope *glob, *cur;
static Func *fn;      /* current function */
static long frameoff;  /* next free frame offset */

static Sym *lookup(const char *nm) { for (Scope *s=cur; s; s=s->up) for(Sym*p=s->syms;p;p=p->next) if(!strcmp(p->name,nm)) return p; return NULL; }
```

Wait, the parser calls lookup for N_NAME resolution. If the parser resolves names, then sema doesn't need to. But the parser can't resolve function calls before all functions are known (forward references) — actually a function call `f(x)` where f is declared later: the parser sees IDENT `f` and needs to know it's a function. With a two-pass approach, sema fixes it. Simpler: the parser leaves N_NAME with `sym=NULL` and `name` stored; sema resolves names. So I need the name in the Expr. Let me add a `char *name` field? Or store the name in `sym` (creating a placeholder Sym). Cleanest: add `char *name` to Expr. Let me add that field to the header.

Actually simpler: parser creates the N_NAME node with a `char *name` field; sema fills `sym`. I'll add `char *name;` to Expr. Let me update the header.

Also for N_CALL, sema needs to find the function: store `char *name` too, or resolve in sema via `sym->fn`. I'll have the parser create N_CALL with `a=NULL` and a `Func *fn` placeholder... Let me just add `char *name` to Expr and use it for both N_NAME and N_CALL (where the call's callee name is stored in the N_CALL node's `a` as... hmm).

Design: 
- `N_NAME` has `char *name`.
- `N_CALL` has `char *name` (callee) and `a` = first argument? No, I need multiple args. Let me store args as a linked list: N_CALL with `a` = NULL and args in a separate array. I'll add to Expr: `Expr **args; int nargs;`. That's cleaner than nesting.

Let me restructure Expr:
```c
struct Expr {
    NK k; BO bo; UO uo;
    Type *type;
    long long ival;
    char *name;        /* N_NAME, N_CALL */
    Sym *sym; Func *fn;
    Expr *a, *b;       /* operands */
    Expr **args; int nargs;  /* calls */
    long slot; int iscall;
    void *be;
};
```

Good. Parser builds; sema resolves `sym`/`fn` and sets types.

For statements: S_DECL needs to hold the declared symbols and their initializers. Let me define a small structure: the parser creates for each declared variable either an initializer expression or nothing, and attaches them via the statement. I'll make S_DECL hold `Stmt **l` where each entry is a `Stmt` of kind S_EMPTY with `e` = the initializer (or NULL), and a parallel array of Sym*. Simpler: define a `Decl` struct:

```c
typedef struct { Sym *sym; Expr *init; } Decl;
```
and S_DECL holds `Decl *decls; int nl;`. But Stmt has `Stmt **l`. Let me add fields `void *decls; int nl;` to Stmt — I can reuse `l` by casting. Cleaner: add to Stmt: `Decl *d;`. Let me add `struct DeclList` to the header:

```c
typedef struct Decl { struct Decl *next; Sym *sym; Expr *init; } Decl;
```
and Stmt gets `Decl *decls;`.

OK. Also for function definitions: the parser creates a Func and a Top; for the body it produces a Stmt.

Now let me write everything concretely. I'll write the final code.

Let me now think about what sema must compute for the back ends:

For the 6502 backend:
- locals and params addressed relative to FP. Params are at FP+frame+sum(sizes above). The backend computes this itself from `f->params[i]->type` sizes. Locals: sema assigns `sym->off` (0-based, positive) for each local variable (including those declared in nested blocks — I'll just bump-allocate all of them).
- globals: the backend emits labels. Needs to know if a global has an initializer (scalar or string).
- `f->frame` = total bytes of locals (sema computes), + 2 for saved FP (backend adds).
- `f->maxdepth` for ZP value buffers.

For the x86 backend:
- locals at `-(off+delta)(%rbp)`, params spilled into frame slots.
- globals as labels.

So sema assigns positive offsets to *locals only*; params get `off = -1` and each backend lays them out. Actually for x86 I said the backend assigns param slots. Let me have sema assign offsets to params too, in a way both back ends can use: assign param i the offset `frame_area + ...`. Hmm, the 6502 needs params on the caller's stack (convention), so sema-assigned offsets are useless there. Let me have sema assign offsets to locals only, and let each backend handle params:
- 6502: computed from the calling convention.
- x86: assign frame slots below the locals.

Fine.

Now let me write the actual code files. I'll write them completely now. Let me go file by file and be disciplined. I'll try to keep the total manageable.

Given the enormous amount of code, I'll write it as compactly as I can while remaining correct and readable. Let me start.

Actually, let me reconsider scope one more time. The user's complaint is that gx86.c had no content and they want build instructions/makefile. Perhaps the most useful response is: complete source for all files (at least the missing ones), a Makefile, and test instructions. I'll provide complete code for everything so the project actually builds. I'll keep the code as tight as possible.

Let me write the final code now. I'll write out each file in full.

I need to be careful that the code compiles together. Let me mentally compile as I write.

Let me write:

**ccm.h** — as above plus:
- `char *name; Expr **args; int nargs;` in Expr
- `Decl *decls;` in Stmt
- prototypes for lookup etc.

**util.c**

**lex.c**

**parse.c**

**sema.c**

**g6502.c**

**gx86.c**

**main.c**

**Makefile**

**tests/*.cmm + run.sh**

Let me write them.

For the back ends, I need a common output mechanism: `static FILE *out;` plus `emit(const char *fmt, ...)`.

Let me write g6502.c and gx86.c with the same helper macros:
```c
#define E(...) fprintf(out, __VA_ARGS__)
```

Now writing for real. Let me produce the code.

I'll write the 6502 backend's expression evaluator:

```c
static int vdep;                    /* current expression depth */
static unsigned VB(void) { return Z_VBASE + vdep*8; }

typedef enum { OK_IMM, OK_ABS, OK_FP, OK_PTR } OK;
typedef struct { OK k; long long imm; const char *addr; unsigned zp; long fpoff; int size; } Op;
```

`static Op op_of(Expr *e)` returns a simple operand if the expression is a simple lvalue/rvalue; otherwise evaluates into a buffer and returns OK_PTR? No — for complex expressions I need the value in a buffer; the buffer address is a ZP constant, so I can return OK_ABS with the address string like "$10". Let me do that: after evaluating a complex expression into buffer VB(), return `Op{OK_ABS, .addr = "$10"}`. But the buffer content isn't known at compile time, that's fine — we just read from it.

Wait, but for immediate constants I want OK_IMM so the op emitters can fold. Let me have `op_of`:
- N_CONST with integer type → OK_IMM
- N_NAME local → OK_FP
- N_NAME global → OK_ABS with the global's label
- everything else → evaluate into buffer, return OK_ABS("$%02x", VB())

Hmm, but a global could also be OK_ABS. Good.

`mat(Op *o, unsigned dst, int n)`: materialize o's value into ZP buffer `dst` at width n.

For OK_IMM: emit `lda #b` / `sta dst+i` for each byte i < n. Optimization: skip bytes we know are zero? We must write them (buffer contents are unknown). Emit all n.

For OK_ABS: source is at absolute address `addr` (a string, e.g. "glob1" or "$10"). Copy `o->size` bytes with extension/truncation to n bytes. For truncation just copy low n. For extension, sign-fill.

Hmm, careful: for OK_ABS I need to know how many bytes to read from the source: `o->size`. Then fill.

For OK_FP: `ldy #fpoff` then read bytes via `($02),Y`.

For OK_PTR: pointer at ZP `o->zp`; read via `($%02x),Y`.

Let me write `mat`:

```c
static void mat(Op *o, unsigned dst, int n) {
    if (n <= 0) return;
    if (o->k == OK_IMM) {
        for (int i=0;i<n;i++) E("        lda #%s\n        sta $%02x\n", immstr(o->imm,i), dst+i);
        return;
    }
    int src = o->size;
    if (n > src) {
        /* read low src bytes then sign-fill */
        ...
    } else {
        for (int i=0;i<n;i++) load byte i from source, sta dst+i
    }
}
```

For loading byte i of a source: 
- OK_ABS: `lda addr+i` (if addr is a label, `label+i` works in ca65; if it's "$10", `$10+i`... I'll format the address string to include the offset: build the string as `addr` and use `addr+%d`? For a label "g1", `lda g1+2` works. For "$10", `lda $10+2` — hmm, does ca65 accept `$10+2`? Yes, constant expressions are fine.
- OK_FP: `ldy #fpoff+i` then `lda ($02),Y`.
- OK_PTR: `ldy #i` then `lda ($%02x),Y`.

I'll write a helper that emits "load byte i of o into A" then `sta dst+i`. To keep it simple and correct, emit the Y load per byte (slightly wasteful but simple). Actually for OK_FP and OK_PTR I can emit `ldy #base` once and `iny` between; but simplest is per-byte. Let me do per-byte for clarity. It's generated code; fine.

Then binary ops operate on buffers. Let me write:

```c
static void buf_add(unsigned d, unsigned a, unsigned b, int n);
```
etc. These emit the chained ADC/SBC loops.

For division and multiplication, copy into the helper buffers and call the runtime routine.

OK, let me now write all the code. Time to produce.

For the x86 backend, I'll write:

```c
static FILE *out;
static long lblid;
static const char *slotof(Sym *s)  /* "-8(%rbp)" */
```

Expression eval:
```c
static void ev(Expr *e);      /* int -> %eax/%rax ; float -> %xmm0 */
```
And helpers for the accumulator.

Let me define for x86:
- `static void acc_store(void)` — spill current accumulator (int in %eax, float in %xmm0) into a frame spill slot indexed by `vdep`.
- `static void acc_load(int reg)` — load into a named register.

I'll track `vdep` similarly.

Let me write the x86 code with these conventions:
- Integer values: `%rax` (with the low 32 bits meaningful for int types).
- Float: `%xmm0`.
- For binary ops: evaluate left → spill; evaluate right → `%rax`/`%xmm0`; then move right into `%rcx`/`%xmm1` and restore left into `%rax`/`%xmm0`, then compute.

Wait, for float I said left in xmm1, right in xmm0 for the correct order with `subss %xmm0,%xmm1`. Let me use: after evaluating right into xmm0, move right to xmm1? No. Let me re-derive: I want `left OP right`. If left is in %xmm1 and right in %xmm0, then `subss %xmm0, %xmm1` computes xmm1 = xmm1 - xmm0 = left - right ✓. So: left in xmm1, right in xmm0. So: evaluate left → spill to memory; evaluate right → xmm0; then `movss spilled, %xmm1`? That gives left in xmm1, right in xmm0 ✓. But then the result is in xmm1, not xmm0 — my convention says the accumulator is xmm0. Fix: after computing, `movss %xmm1,%xmm0`. Or just accept that float results live in xmm1? Convention matters. Let me instead: evaluate left into xmm0, spill it to a *register-free* location... 

Simplest: evaluate left → spill to memory; evaluate right → xmm0; then `movss mem, %xmm1` (left); then compute into xmm1 and `movss %xmm1,%xmm0` at the end? That's an extra move per op. Alternatively swap the operand order in the instruction: with left in xmm0 and right in xmm1, `subss %xmm1, %xmm0` = xmm0 - xmm1 = left - right ✓. So I want left in xmm0 and right in xmm1! That means: evaluate left → move to xmm1 (or spill+restore into xmm1)... 

Order of operations: left is evaluated first, then right. So after evaluating right, xmm0 = right. I want left in xmm0 and right in xmm1. So: after evaluating right (in xmm0), I need to move right → xmm1 and left → xmm0. So: evaluate left → spill to memory; evaluate right → xmm0; `movss mem, %xmm1`?? No: I need left in xmm0 and right in xmm1, so: save right (xmm0) into xmm1... but then left needs to come back into xmm0, and I spilled left to memory. Sequence:
```
ev(left)                    ; xmm0 = left
movss %xmm0, mem            ; spill left
ev(right)                   ; xmm0 = right
movap/movss %xmm0, %xmm1    ; xmm1 = right  -- no, I want right in xmm1 and left in xmm0
movss mem, %xmm0            ; xmm0 = left  → now xmm0=left, xmm1=right ✓
subss %xmm1, %xmm0          ; xmm0 = left - right ✓
```
That's 3 extra moves. Alternatively spill left to memory and then, after evaluating right, load left into xmm1 and keep right in xmm0, computing `addss %xmm0,%xmm1` and then `movap %xmm1,%xmm0`. Same count.

Cleanest: keep the float accumulator convention as "%xmm0" and accept the moves. Or use a different approach: evaluate right first? Can't (order of side effects).

I'll just do: spill left to memory, eval right → xmm0, then `movss mem, %xmm1` and emit the op as `opss %xmm0, %xmm1` (i.e., dst=xmm1, src=xmm0) — giving left in xmm1... then the result is in xmm1. Then for the next enclosing operation, the left operand would need to be in xmm1... 

Let me simply define the float accumulator as %xmm1 and normalize to %xmm0 only at statement boundaries? Messy.

Decision: float accumulator = %xmm0. For binary float ops emit:
```
ev(a)  -> xmm0
spill to slot
ev(b)  -> xmm0 ; b in xmm0
movss slot, %xmm1   ; a in xmm1  (left)
<op>ss %xmm1, %xmm0   -> hmm, AT&T: "addss %xmm1, %xmm0" means xmm0 = xmm0 + xmm1 = b + a ✓ (commutative, fine)
   but for sub/div: "subss %xmm1, %xmm0" = b - a ✗ wrong order.
```
So I need left in the *destination* (first source operand position). In AT&T, `subss src, dst` → dst = dst - src. So dst must hold left. So left in xmm0, right in xmm1. So:
```
ev(a) -> xmm0 ; spill a
ev(b) -> xmm0 ; b in xmm0
movss slot, %xmm1  → xmm1 = a ; but I need a in xmm0 and b in xmm1
```
Alternative: 
```
ev(a) -> xmm0 ; movss %xmm0, %xmm1   ; xmm1 = a (left)
ev(b) -> xmm0                         ; xmm0 = b (right)
subss %xmm0, %xmm1  → xmm1 = a - b    ; result in xmm1
movss %xmm1, %xmm0                      ; normalize
```
4 instructions. Or:
```
ev(a) -> xmm0 ; spill to memory
ev(b) -> xmm0
movss mem, %xmm1        ; xmm1 = left
addss/subss %xmm1?? 
```
With left in xmm1 and right in xmm0: `subss %xmm0, %xmm1` = xmm1 - xmm0 = left - right ✓ (AT&T: dst is last). Result in xmm1. Then `movss %xmm1,%xmm0` to normalize = 1 extra.

Versus: spill left to memory; after right is in xmm0, `movss mem,%xmm0`? No, that overwrites right.

OK here's the cleanest 2-extra-instruction version:
```
ev(a) ; spill a to memory            (1 spill: movss %xmm0, slot)
ev(b) ; xmm0 = b
movss slot, %xmm1                   ; xmm1 = a
```
then compute with dst=xmm1: `subss %xmm0, %xmm1` → xmm1 = a - b, then result must be in xmm0 → `movss %xmm1, %xmm0`.

Total: 3 moves. Alternatively, keep the result in xmm1 and set the convention "float values live in %xmm1 after a binary op, %xmm0 after a load" — inconsistent.

I'll just accept the moves; they're cheap and the code is clear. Actually, better idea: swap the roles — use `%xmm1` as the float accumulator convention throughout, and for loads of a float value from memory just load into xmm1. Then:
```
ev(a) → xmm1 (or spill)
spill a
ev(b) → xmm1
```
Hmm same problem: after ev(b), xmm1 = b, and a is spilled. Then `movss mem,%xmm0` → xmm0 = a, and compute `addss %xmm0? ` ...

The fundamental issue: after evaluating the right operand, the accumulator holds the right operand, and the left is elsewhere. To compute left OP right with the result in the accumulator, I need left in the accumulator position and right in the source position — meaning I must move right out of the accumulator and left into it. That's inherently 2 moves (one to save right, one to restore left), unless I use the spill slot as the source:

```
ev(a) → xmm0 ; movss %xmm0, slot   [slot = left]
ev(b) → xmm0                        [right in xmm0]
```
Now compute `a OP b` = `slot OP xmm0`. If I use `addss slot, %xmm0`? In AT&T, `addss %xmm1, %xmm0` has a register source. Can the source be memory? Yes: `addss slot(%rip)`... but for sub, `subss mem, %xmm0` computes xmm0 = xmm0 - mem = b - a ✗.

So for non-commutative ops I need a in the destination. The only way is to get `a` into the accumulator and `b` into a source operand (register or memory). So: spill b instead! 
```
ev(a) → xmm0     [a in accumulator ✓]
; need b in a memory operand or register, with a still in xmm0
```
But evaluating b requires using the accumulator for b's subexpressions, which clobbers a. So a must be saved. After saving a and evaluating b, I must restore a into the accumulator and put b somewhere. No way around 2 moves. Fine — accept it. Actually there IS a way: save `a` on the x87/SSE... no. Accept 2-3 moves. It's fine.

Simplification: I'll define for floats: `ev(e)` leaves the value in `%xmm0`; binary float ops emit:
```
ev(a); movss/d %xmm0, slot(d)   ; or use a register if a is simple
ev(b); movap/ss %xmm0, %xmm1 ... 
```
Let me just write:
```
ev(a); spill; ev(b); movss slot,%xmm1; opss %xmm1,%xmm0? 
```
`subss %xmm1, %xmm0` → xmm0 = xmm0 - xmm1 = b - a. Wrong. So with a in xmm1 and b in xmm0, I need `opss %xmm0, %xmm1` (dst = xmm1). Result in xmm1. Then normalize with `movss %xmm1,%xmm0`. OK, 3 moves. Write it that way and move on.

Hmm, alternatively: keep the float accumulator in %xmm1 and define `ev` to leave floats in %xmm1. Then for a float comparison, `comiss` compares xmm0 with the operand... `comiss %xmm1, %xmm0`? In AT&T `comiss src, dst`? The instruction compares xmm0 with the operand. Ugh, let me just be careful: I'll emit explicit register operands and use `comiss` with the operands in a known order and use `seta`/`setb` appropriately, testing carefully.

Let me define for x86 float comparisons: I want `left <op> right`. Emit:
```
ev(left) → xmm0 ; spill left to memory
ev(right) → xmm0 ; right in xmm0
movss/d slot, %xmm1        ; xmm1 = left
comiss/comisd %xmm0, %xmm1 ??? 
```
Hmm, in AT&T syntax, `comiss %xmm0, %xmm1`? The Intel form is `COMISS xmm1/m64` meaning compare xmm0 with the operand, setting flags as if comparing xmm0 to the operand. In AT&T (operands reversed), `comiss %xmm0, %xmm1` would mean compare xmm1 with xmm0 — i.e., flags reflect xmm1 vs xmm0. So with left in xmm1 and right in xmm0, `comiss %xmm0, %xmm1` gives flags for left vs right ✓. Then:
- left < right → `setb`? For comiss, "less than" (xmm1 < xmm0 in this framing) sets CF=1 → `setb` ✓ (and unordered sets CF=1,ZF=1,PF=1 → setb gives 1, which is wrong for NaN but acceptable/documented).
- left > right → CF=0,ZF=0 → `seta` ✓
- left == right → ZF=1 → `sete` ✓
- left != right → `setne` ✓
- <= → CF=1 or ZF=1 → `setb` OR `sete`
- >= → ZF=0 → `setne`? No: `>=` is !(<) → but with NaN... use ZF=0 and CF=0? `>=` true ⟺ not(left<right) ⟺ CF=0 → but unordered has CF=1 → `setae`? Hmm. Let me map: for `<=` use `setbe` (CF=1 or ZF=1) ✓ which treats unordered as false... but unordered sets CF=1 so setbe gives 1. Documented caveat.

So float comparisons: `comiss %xmm0, %xmm1` then `setX %al` where X depends on the op, then `movzbl %al, %eax`. Good.

Now the "3 moves" for float binary ops. Fine.

Let me now write everything. Final answer time. I'll write the code as compactly as I can while complete. Let me produce it.

I'll write the files now. Given length limits, I'll keep comments minimal in the code and put explanation in prose.

Let me write out the final code.

One more thing: I should double check the `elseif` handling in the parser — my sketch had a bug. Let me write it cleanly:

```c
if (iskw("if")) {
    tkadv(); expect("("); Expr *c = e_expr(); expect(")");
    Stmt *s = s_if(c, s_stmt(), NULL);
    while (iskw("elseif")) { tkadv(); expect("("); Expr *c2=e_expr(); expect(")");
        Stmt *chain = s_if(c2, s_stmt(), NULL);
        /* append chain as the else of the innermost */
        Stmt *p = s; while (p->b) p = p->b;  /* walk else chain */
        p->b = chain; break;   /* elseif cannot be followed by else in this simple grammar? allow else after */
    }
    if (iskw("else")) { ... }
}
```
Hmm, walking `p->b` requires that each if's `b` is either the else statement or another elseif-if. Since elseif produces an S_IF whose `b` is its own else, walking works. But an `else` after `elseif` should attach to the innermost. Let me handle: collect elseifs into a chain, then optionally an else attaches to the last. I'll write:

```c
Stmt *s = mk_if(cond, then);
Stmt *tail = s;
while (iskw("elseif")) { ...; Stmt *c2 = mk_if(...); tail->b = c2; tail = c2; ... }
if (iskw("else")) { tkadv(); tail->b = s_stmt(); }
```
where after the elseif's own body, an `else` could follow but my loop structure handles the common case. Good enough.

Now, writing. Let me produce the final answer with all files.

I'll write the code now — being careful and complete. Let me go.

For the Makefile:

```make
CC      ?= cc
CFLAGS  ?= -O2 -std=c99 -Wall -Wextra -g
OBJS    = util.o lex.o parse.o sema.o g6502.o gx86.o main.o
PREFIX  ?= /usr/local

all: ccm

ccm: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c ccm.h
	$(CC) $(CFLAGS) -c $< -o $@

test: ccm
	@cd tests && ./run.sh

install: ccm
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 ccm $(DESTDIR)$(PREFIX)/bin/ccm

clean:
	rm -f $(OBJS) ccm tests/*.s tests/*.o tests/a.out
```

And `tests/run.sh` which compiles each test with both targets, assembles, links and runs, comparing output.

For the 6502 tests we can't run natively; use a simulator if available (e.g., `x16emu`? no). Realistically: assemble with `ca65`/`ld65` if available, else just assemble (syntax check). I'll make run.sh test x86 by running, and 6502 by assembling only (and optionally running under `spasm`? no). I'll note that.

Let me write the test script to:
- for each tests/*.cmm: build x86 → assemble → link → run → compare with expected output file if present.
- for 6502: assemble with ca65 if available; skip otherwise.

OK. Writing the final answer now.

Let me write out all the code carefully. Here goes. I'll write it in full.

Note on `expect()` and error recovery: keep simple.

Let me write lex.c properly this time (my earlier sketch had leftover junk).

Final code writing now. I'll be systematic.

Also note: in the header I need `extern Scope *curscope` or a lookup function. I'll put `Sym *lookup_name(const char*)` in sema and have the parser call it? No — the parser shouldn't resolve names (two-pass). The parser stores the name; sema resolves. Good, no cross-dependency.

Let me write.

For string literals: parser creates an N_CONST-like node? Better: create a special top-level data item. I'll create an Expr with k=N_CONST and a `char *str` field? Let me add to Expr: `unsigned char *str; long strn;` Hmm, simpler: represent a string literal as an N_ADDR (address-of) node pointing to a generated global. Let me add a top-level string table:

```c
typedef struct Str { struct Str *next; unsigned char *bytes; long len; } Str;
extern Str *strs;
```
The parser adds string literals to `strs` and creates an Expr of kind N_ADDR whose `be` points to the Str... but `be` is backend scratch. Let me add a field `long strid` to Expr and a global array `Str *strtab[64]`. Simpler: give Expr a `Str *str` field? I'll reuse: add `void *str;` hmm, naming. Let me just add to the header:

```c
typedef struct StrLit { struct StrLit *next; unsigned char *b; long n; } StrLit;
extern StrLit *strlit;   /* linked list of string literals */
```
and Expr gets `StrLit *str;` — no, too many fields. I'll store the string in the Expr's `name` field? Hacky but works: for a string literal, create N_ADDR node with `name` = NULL and `be` = the StrLit. Back ends can read `e->be`... but `be` is also used for backend scratch (spill slots). Different node kinds though — a string literal node is N_ADDR with a StrLit in `be`; a variable node uses `sym`. I'll use a dedicated field to be safe. Let me add `StrLit *str;` to Expr. Fine, one more field.

OK writing now. FINAL.

Let me now actually write out all the code in the response. I'll aim for completeness and consistency.

Given the size, I'll write dense code. Let me go.

For the x86 backend I'll write the whole thing. Let me draft the key functions:

```c
#include "ccm.h"
static FILE *out;
static long L;                       /* label counter */
static const char *nm(const char *s);/* mangle? no, plain */

static long fbase;   /* frame base offset for locals (includes param area + spill area) */

static const char *slot(long off) { return xf("-%ld(%%rbp)", off); }
```

For local access: `-(off + fbase)(%rbp)`. I'll define `static long loff(Sym *s) { return s->off + fbase; }` and build the operand string.

Let me define helper `static char *memptr(long off)` returning "-N(%rbp)".

Globals: label `gv_<name>`? Just use the name as the label (C symbols). Since we're generating a standalone .s, using the raw name as a global label is fine, but collisions with libc symbols could occur. I'll prefix globals with `_cm_`? Hmm, then `&name` etc. Let me use the plain name for functions (so they can be called from C) and prefix data symbols with `.L`? No, data must be visible if referenced across files... For simplicity: functions keep their plain names (`.globl name`), globals get `.globl` too with the plain name. If the user links with C code there could be conflicts, but that's their problem. Actually to be safe I'll prefix data labels with `_d_` and functions with nothing. Hmm, but then a C-- global isn't callable from C. Let me keep plain names for everything and document it.

Params on x86: SysV. Register classes:
- integer-ish (char, short, int, long, pointers): rdi, rsi, rdx, rcx, r8, r9
- float/double: xmm0-7
- overflow: stack, in order, each 8 bytes.

At entry, the backend moves each register arg into its frame slot. For stack args, they're at 16(%rbp), 24(%rbp), ...

Frame layout for x86:
```
push %rbp; mov %rsp,%rbp; sub $N,%rsp
N = align16(paramspill + locals + spillarea)
```
Local i at `-(fbase + off + 8)`? Let me define: `sym->off` from sema is 0-based increasing upward from the frame bottom. The frame bottom (lowest address) is `rbp - N`. So local address = `-(N - sym->off - size)`... Let me define sema offsets as "offset from the frame bottom" and the backend computes `rbp - (N - off - size)`. Simpler: let sema assign offsets as negative-going-down? Let me have sema assign `off` = byte offset from the *top* of the frame region (i.e., increasing downward in address from rbp): local at `-(off + delta)` where delta is a per-function constant the backend adds. Since the backend controls `delta`, and offsets are positive and increasing, addresses are `-(off+delta)` which decreases as off increases. That works: define local address operand as `-(off + delta)(%rbp)`. And for the 6502, `off` is used as `FP+off` directly. Both consistent. 

So: sema assigns positive `off` values (0, aligned, ...) to locals. The x86 backend sets `delta = paramarea + spillarea` and uses `-(off+delta)`. Params on x86 also get frame slots: I'll assign them offsets continuing the same sequence — but sema assigns param offsets? I said no. Let me just have sema assign offsets to *all* variables including params, in a simple bump sequence: params first (in order), then locals as declared. Then:
- 6502 backend ignores param `off` and uses the calling convention formula.
- x86 backend uses `-(off+delta)` for everything, where delta = spill area size (+ padding). Wait, if params have small offsets and locals have larger ones, then `-(off+delta)` works for both with a single delta. ✓ 

So sema assigns: for each function, `off` starts at 8 (leave room at 0? not needed) and bumps. Both params and locals get offsets. The x86 backend adds `delta` = maxdepth*8 rounded. The 6502 backend uses param offsets from the convention and local offsets from sema. 

But careful: for the 6502, the params are on the caller's stack and locals in the callee's frame; both are FP-relative with different bases. The convention formula gives param offsets as `frame + Σ(sizes above)`. Fine.

Also: for the x86 backend, calls with stack arguments need alignment handling. I'll compute the number of stack args and align.

Alright. Writing now, for real. Let me produce the final answer.

I'm going to write the code now in the response, complete. Let me keep it tight.

Let me write out g6502.c's expression codegen carefully:

```c
static int vdep;
static unsigned VB(void){ return Z_VBASE + vdep*8; }

static void ev(Expr *e);           /* value -> value buffer vdep */
static Op operand(Expr *e);        /* simple operand if possible */
static void mat(Op*, unsigned dst, int n);
```

For `ev`, the caller is responsible for managing vdep: convention — `ev(e)` leaves the result in buffer `vdep`, and the caller increments vdep afterwards if it wants to keep it. Let me define: `ev(e)` writes into buffer at index `vdep` and does NOT change vdep. Callers do `vdep++` after evaluating into that slot. For binary ops: evaluate a into vdep, `vdep++`, evaluate b into vdep, combine into buffer(vdep-1)... hmm, that overwrites a's buffer which is at index old vdep. Let me write it explicitly:

```c
static void ev_bin(Expr *e) {
    int d = vdep;
    ev(e->a);                  /* buffer d */
    if (has_call(e->b)) spill_buffer(d, tsz(e->a->type));   /* save across call */
    vdep = d+1;
    ev(e->b);                  /* buffer d+1 */
    vdep = d;                  /* result will live in buffer d */
    emit_op(e, d, d+1);        /* combine buffers d and d+1 into buffer d */
}
```
That works. For comparisons producing 0/1, store the boolean into buffer d (width 1... but our value buffers are 8 bytes; store the boolean as a 1-byte value with type int). Hmm, the result type of a comparison is int (4 bytes) but only 1 byte is meaningful. Consumers use width 4 for int → they'd read garbage in bytes 1-3. So I must write the full width for the result type. Let me make comparison results write 4 bytes (0 or -1? or 0/1 in the low byte with sign extension). I'll write: boolean value 1 → store 1 in byte 0 and sign-extend/zero-fill the rest to the full width. For int (4 bytes): bytes 0..3 = 01 00 00 00. So emit `lda #1: sta d+0: lda #0: sta d+1: sta d+2: sta d+3`. Fine. Or use the bool as a 1-byte value with type... let me set the comparison's type to int (per C) and emit the full width.

Simplest: for a comparison result, emit a 4-byte (or 8 for long) value: `lda #1`/`lda #0` into byte 0 and zeros into the rest.

OK. Let me write the code.

I'll write the answer now. Let me go file by file, final.

Given the extreme length, I'll write the code as compactly as possible while complete. Here goes.

Let me write final code for each file. (Writing now.)

For brevity in the 6502 backend I'll implement:
- `E()` macro for emitting.
- ZP constants as preprocessor macros so I can use them in emitted text via formatting: I'll emit `Z_S = $00` etc. at the top and use the names in the code. To use them in printf format strings I'll just write the names literally in the format strings.

Let me write.

Note: ca65 syntax for zero page: `lda Z_S` where Z_S is an absolute constant → ca65 picks zero-page mode. Good.

Let me write out everything now. Final answer.