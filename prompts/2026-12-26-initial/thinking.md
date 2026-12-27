The user wants a compiler in standard C for "C--" that targets 6502 and/or x86 assembly. This is a large project. I should produce a well-structured, reasonably complete implementation. Let me think about scope and what's feasible in a single response.

I need to write:
1. Lexer
2. Parser (producing an AST)
3. Semantic analysis (types, functions, globals, locals)
4. Code generation for 6502 and x86
5. Driver with flags

Given the constraints, I'll aim for a coherent, compilable single-file (or a few files) C program. Let me design it carefully but keep the code as tight as possible while still being functional.

Let me think about the architecture:

- `ccm.c` — main compiler. Or split into modules: `ccm.h`, `main.c`, `lex.c`, `parse.c`, `sema.c`, `gen6502.c`, `genx86.c`, `codegen.h`.

I'll write a multi-file design but present it clearly. Actually, presenting many files is a lot of output. Let me do a moderate split: a header, then files. I think I'll do:

- `ccm.h` — common definitions
- `main.c` — driver, CLI
- `lex.c`
- `parse.c`
- `sema.c` (type checking + lowering to a simple three-address / IR)
- `code6502.c`
- `codex86.c`
- `Makefile`

Hmm, that's a lot. Let me consider a single file ~2500 lines. That's probably too much for one response but let's try to be efficient. I think a moderate split into 4-5 files is good. Let me try to keep it tight.

Key design decisions:

**Types**: `char`, `short`, `int`, `long`, `float`, `double`, pointers, arrays. Arrays decay to pointers. Keep it simple: no structs (the spec says "doesn't support any types beyond the built-ins"). So only scalar types and pointers to them, and arrays of them. Functions returning scalars/pointers.

Actually, for practical code, we probably need at least arrays and pointers. Let's support: `char c; short s; int i; long l; float f; double d;` and `T*`, `T[]`. Arrays in declarations become pointers (with constant-folded initializers for globals... maybe skip initializers of aggregates to keep it simple, but support scalar global initializers).

**Storage classes**: globals, locals, parameters. `const`? Skip. Keep to spec.

**6502 ABI**: This is the hard part. Let's define:
- Arguments passed in a "zero-page-ish" stack-based approach. Simplest: a software stack in memory. Since we need recursion, we need a stack. Let's implement a straightforward stack machine convention:
  - `JSR` for calls, return value in a small accumulator area.
  - Arguments pushed onto the 6502 stack (hardware stack at $0100) — but the 6502 stack is only 256 bytes and pages cross. That's fine, it's the classic approach.
  - Actually pushing multi-byte values onto the hardware stack: push low byte then high byte, etc.

Let me design the 6502 ABI:
- All values are stored in memory as little-endian, 1/2/4/8 bytes.
- Locals live in a stack frame allocated by `JSR`-ed prologue: `PHA`... Actually let's do: prologue does `TSX / TXA / ...`? That's complex. 

Simpler approach for a demo compiler: use direct-page (zero page) temporaries and a "static frame" per function with a stack pointer maintained in zero page. Hmm.

Let me define a clean but simple ABI:

**Calling convention (6502)**:
- Arguments are pushed on the hardware stack by the caller, right-to-left? Or we could pass args in a sequence of memory locations at fixed addresses generated at compile time per call site — that requires a unique arg buffer per call site, which is easy and fast (no stack). But recursion works fine as long as we don't recurse into the same function... no, recursion would break because arg buffers are static per call site. Actually a recursive function calling itself: the call site's arg buffer would be overwritten. But if we allocate a fresh arg buffer per *call site*, then within one call site the buffer is filled before JSR and consumed by the callee immediately — recursion through different call sites is fine, but a recursive function where the recursive call is at the same call site: caller fills buffer, JSR, callee calls the same call site again, overwriting... but the callee already read args? No — the callee reads args from the buffer during its body, and if it calls back into the same call site, that overwrites the buffer while the outer frame still needs it. So that breaks recursion.

Better: proper stack-based. Use the hardware stack. 6502 stack page-crossing is a real issue for performance but correctness-wise we can handle it with careful `PEA`-like sequences. Since we're generating "informal pseudocode -> assembly", correctness matters more than speed. But we should handle page crossings.

Alternative: maintain our own software stack in a dedicated stack region (e.g., $0000-$0100 zero page + $0200-...). Use a 16-bit stack pointer in zero page ($00-$01, or a reserved pair). Push/pop routines: `push16`, `pop16` etc. with a call to a subroutine `__pushN`. That's more work but robust and easy to reason about.

Hmm. Let me simplify with a design that's implementable and understandable:

**6502 memory model**:
- Zero page `$0000..$00FF`: scratch. Reserve:
  - `$00-$01`: temporary 16-bit T1
  - `$02-$03`: temporary 16-bit T2 (result accumulator for multiply/divide)
  - `$04-$05`: SP (software stack pointer, absolute address of next free slot, pointing to lowest free byte... let's define SP = address one past the top of stack, i.e., top of stack is SP-2..SP-1 for a 16-bit value)
  - `$06-$07`: return address (we'll actually use the hardware stack for return addresses via JSR/RTS — simpler)
- Use the hardware stack for return addresses (JSR/RTS) and for passing args & locals.

OK here's a cleaner idea. Let me use the hardware stack for everything (args, locals, temporaries), and be careful about page-crossing penalties. Writing correct page-crossing-safe code is just: use `TSX` to snapshot SP, or add 1 extra cycle. Honestly, for generated code, the standard technique is to use `TXA; PHA` patterns... Let's define helper macros emitted at the top of the file:

```
; macro-free approach: use zero-page SP with an absolute-indirect-based stack
```

I think the cleanest correct approach that doesn't require me to hand-verify dozens of page-crossing sequences: **use a software stack in low memory with absolute addressing, and a 16-bit SP in zero page**. All addressing is absolute (`LDA $xxxx`) or absolute,X with X = offset into the frame. This makes generated code page-crossing-safe by construction (no `STA $xx,x` page wrap issues since we use absolute,X with explicit base, or absolute indexing... wait, absolute,X does wrap within page for zero-page base? No — absolute indexed addressing computes base+X as a 16-bit sum, no wrap. Only zero-page indexed (`$xx,x`) wraps within the page. So using absolute,X with a computed base avoids page-wrap bugs.)

So:
- `SP` at zero page `$02-$03` (16-bit, points to next free byte going down; top of stack occupies SP..SP+1).
- Software stack region: `$0200` downward? Let's say the stack starts at `$0300` and grows down, and locals frames too. Parameters are passed on this stack.
- Function prologue: `SEC / LDA SP / SBC #frameBytes / STA SP`... careful, need to decrement SP before writing. Actually: `LDA SP: SEC: SBC #imm: STA SP` for 8-bit low byte — but we need `LDA $03: SEC: LDA SP... ` hmm 16-bit subtract: 
  ```
  LDA SP        ; low
  SEC
  SBC #lo
  STA SP
  LDA SP+1
  SBC #hi        ; SBC propagates carry from previous
  STA SP+1
  ```
  Wait: after `SBC #lo`, carry is set if no borrow (6502 SBC uses carry as borrow-inverted). Then `LDA SP+1; SBC #hi` subtracts the carry. Yes that works if we don't clobber carry. Good.
- Epilogue: restore SP, `RTS`.
- Locals accessed via `ZP` base pointer? We can use absolute addressing computed at compile time relative to SP. E.g., local at frame offset `k` from frame base: address = SP + k (frame base = SP after prologue). Access via `LDA $xxxx` requires a known absolute address — not known at compile time. So we need indirect addressing through a "frame pointer". 

Option: keep a frame pointer `FP` in zero page ($04-$05). Access local `i` (size s, offset off) as `(FP+off)` — needs 16-bit add then absolute indirect load: 5 bytes, ~7 cycles. Acceptable but verbose.

Alternative: **use direct-page for locals in leaf functions** — no, recursion.

Alternative that's much nicer: put each function's locals at a *fixed absolute address* (static allocation) — breaks recursion but is what many toy compilers do. But the user explicitly wants recursion-friendly? Not explicitly. Hmm, "using chained operations and the processor's carry flag to handle operations on larger operands as needed" — they care about the arithmetic chaining. Nothing about recursion. But a compiler that can't do recursion is lame.

Compromise: Use the software stack for locals with a frame pointer in zero page, and use **absolute indexed** addressing with the frame pointer as base... but the base register would need to be X/Y (8-bit). We could keep `FP` low byte in zero page and use `LDA ($fp),Y`? That's zero-page indirect indexed: `LDY #off; LDA ($04),Y` — 2 bytes, 6 cycles (5 if not crossing page). Zero-page indirect indexed reads the pointer from $04-$05, adds Y with high byte from $05 — no page wrap since it uses the 16-bit high byte of $05. That's clean and fast! So:
- `$04-$05`: FP (frame base pointer, 16-bit). But we need FP preserved across JSR calls (callee sets its own FP). So each function must save/restore FP if it calls other functions. Standard: save FP on the stack in prologue, restore in epilogue.

Hmm wait, but if FP is at fixed zero page $04-$05, then within a function, after calling another function, FP is restored — fine as long as we always restore in the epilogue and the caller doesn't rely on FP across calls. Since we compute frame addresses as FP+offset at each access, and FP is restored after the call, that's correct. 

- Access local at offset `off` from FP: `LDY #off; LDA ($04),Y` — but for multi-byte ops we need multiple loads. We can also use `TYA; CLC; ADC base`... Let's keep it simple: generate `LDY #off` then use `($04),Y` addressing. For a 16-bit value: `LDY #off; LDA ($04),Y; STA zp0; INY; LDA ($04),Y; STA zp1`. Ugly but correct.

Actually simpler and cleaner: since the frame is 16-bit-addressed and offsets are constants, we could just use absolute addressing `LDA $xxxx` if we knew FP at compile time — we don't (stack-allocated).

Hmm, alternatively: **allocate each function's frame at a fixed absolute address given by a symbol table entry, and support recursion by having a small "recursion depth" guard**? No.

Let me reconsider: what if we allocate frames from the software stack but keep FP in zero page and use `($04),Y`? I'll go with that. It's correct and the code is understandable.

Actually, we can do better: after computing an address into a zero-page pointer, we can do absolute indexed... nah. Let's not over-engineer. `LDY #off` + `LDA ($04),Y` / `STA ($04),Y` is fine.

Hmm, but there's a subtlety: `LDY #off` where off can be > 127 → use `LDY #imm8` with wrapped value; that's fine since addressing is `($04),Y` which uses the 8-bit Y and zero page $04/$05 as pointer. Y wraps 0-255 naturally. So offsets > 255 within a frame break it. Frames are small; fine. Actually let's guard: if frame > 256 bytes, error out or use a different scheme. I'll note a limit.

Wait, careful: `($04),Y` — zero-page indirect with Y: effective address = ($0004) + Y (16-bit add using high byte at $0005). Yes correct, no wrap.

- Global variables: fixed absolute addresses from the assembler's `*=` / `.res`. Use absolute addressing `$xxxx` for globals (need to know address — emit with labels and let the assembler resolve; use `lda myvar` absolute or `lda $00` ... we can't know at compile time, but we can emit `LDA varname` absolute which the assembler resolves. But zero-page optimization not needed.) Actually we can emit `lda varname` and let the assembler handle it — absolute addressing. Good. But for pointer dereference we need runtime addresses → use absolute indirect `($ptr)` where ptr is a zero page pointer. Good.

- Pointers: 16-bit values (absolute addresses). "byte-based pointer arithmetic" per spec. Pointer + int → scale by element size? In C-- the spec says "only byte-based pointer arithmetics", so `p + n` moves n bytes. Hmm, that's unusual for C but stated. Let's follow the spec: pointer arithmetic is byte-based. I'll document it. Actually that makes `arr[i]` hard. Hmm. Let me re-read: "basic pointer functionality (`&` and `*` for reference and de-reference) with only byte-based pointer arithmetics." I'll interpret: pointer arithmetic operates on bytes (no scaling by type size), i.e., `p+n` where p is `int*` moves n bytes. Hmm, but then indexing arrays `a[i]` would be `*(a + i*sizeof(T))`... For a usable language, I think indexing should still scale. I'll make a decision: implement pointer arithmetic scaled by the pointee size (standard C semantics) — no wait, the spec explicitly says byte-based. 

Let me support both in a sensible way: follow the spec (byte-based), and document that `arr[i]` in C-- means `*(arr + i)` requires explicit scaling... that's awkward. Alternatively define: in C--, subscript `a[i]` is `*(a + i)` with byte-based addition, and pointers are typed, so we scale subscript by sizeof(element) — this is a reasonable hybrid: pointer arithmetic (`+`, `-`) is byte-based per spec, but subscript scales. Hmm, inconsistent.

I'll go with: **pointer arithmetic is byte-based as specified**, and array subscripting scales by the element type size (documented as the one place where scale is applied, because otherwise arrays are unusable). Actually no. Let me just do: arithmetic on pointers scales by pointee size, EXCEPT when the operand is explicitly... no.

Decision: I'll implement byte-based pointer arithmetic exactly as the spec says, and array subscript `a[i]` desugars to `*(a + i * sizeof(T))`. So the pointer arithmetic itself is byte-based (user writing `p+1` on an `int*` moves 1 byte), and the compiler inserts the scaling only for the subscript operator. I'll document this clearly. That's a defensible reading and keeps things usable.

Hmm, I worry I'm overthinking. Let me just do that and note it in the docs.

**6502 implementation of operations**:

Value representation: two's complement, little-endian, in memory at byte addresses. Sizes: char=1, short=2, int=4, long=8.

- Load a value of size s from address `a` into an expression evaluator. How do we evaluate expressions on 6502? Options: (a) full software stack machine — everything computed into a temp buffer; (b) tree-walking with a fixed set of registers/temporaries.

I'll implement a **stack-based expression evaluator emitting to a software expression stack** in a fixed area, e.g., `$0010..$00FF` scratch region used as an evaluation stack with a ZP pointer `E` ($06-$07) or fixed offsets. Since expression depth is small, use fixed zero-page addresses for the top of the expression stack: e.g., expression stack base at `$0100` growing up... conflict with hardware stack. Let's define memory map:

```
$0000-$000F : zero page scratch (ZP_T1..ZP_T8)
   $00-$01 : E   (expression stack pointer, 16-bit, points to next free slot; top is E-2..E-1)
   $02-$03 : S   (data/stack pointer for frames: locals & args)
   $04-$05 : FP  (frame pointer)
$0100-$01FF : expression evaluation stack (compile-time known absolute addresses!)
```
Since the expression stack base is a *constant* address, all its accesses can use absolute or ZP-indirect addressing. Even better: keep the expression stack top at a fixed base and use absolute addressing `LDA $01xx` — fully compile-time resolvable! Because expression stack depth at any point in straight-line code is known at compile time. But conditional branches (short-circuit `&&`, `||`) complicate depth tracking — but they don't actually change the depth persistently (each branch evaluates one operand and combines), so depth stays consistent if we track carefully. And `if` conditions: the condition evaluates to a boolean; we can pop it. I'll track expression depth in the compiler and emit absolute addressing into the region $0100-$01FF.

Hmm, but function calls: arguments must be pushed onto the data stack (S) — or better, into a contiguous argument block at a *fixed* address? For recursion safety, args must go on the stack. But with a hardware-ish software stack at S... Let's just push args onto the software data stack: the caller pushes each argument (right-to-left so arg0 ends up at lowest address), then `JSR func`; the callee's prologue allocates its frame below S (decrementing S), sets FP = S, copies params... wait, if args are already on the stack at [S..], and the callee decrements S by frameSize, then FP = S points below the args; so args are at FP+frameSize+... Actually simplest: caller pushes args; callee prologue: `S -= frameSize; FP = S` then params are at `[FP + frameSize + i*size]`? No — if S is decremented, the args (previously at old S) are now above FP at offset frameSize + offset. That works but frame layout = [locals][...][args] with args at the top. Hmm, but then the callee's frame is *below* the args, and the args region stays at old S. Since FP = oldS - frameSize, args are at FP+frameSize onward. Fine. But then the caller must clean up args after the call: `S += argc*size`. And with a fixed S in ZP, we can do it with immediate immediates.

Hmm, but actually there's a subtlety: variadic? Not supported. OK.

Alternatively simpler: caller pushes args, callee doesn't allocate frame below but rather *uses the args in place* and pushes its own locals below... same thing.

Let me simplify further: **The callee allocates a frame that contains its locals, and parameters are copied into the frame** — no, extra copies.

I'll go with: args pushed on stack by caller; callee frame = locals only, allocated below args; params addressed as `FP + frameSize + paramOffset` — but wait, then a param at `FP+frameSize+k` needs an extra base add. Using `($04),Y` addressing with Y being an 8-bit offset, frameSize+k must be < 256. Fine.

Hmm, actually, why not have the callee *not* allocate a frame and just use FP = S pointing at... Let's do: prologue: `S -= frameSize` (frameSize = size of locals rounded), `FP = S`? But we need FP in ZP anyway for the `($04),Y` addressing. So:

Prologue:
```
  LDA S: SEC: SBC #<frameSize: STA S: LDA S+1: SBC #>frameSize: STA S+1
  LDA S: STA FP: LDA S+1: STA FP+1     ; FP = S
  LDY #<argsBase ; ... 
```
Hmm, and then after the body, epilogue restores S. And we must save/restore FP because we use a single FP: the caller's FP must survive across JSR. So save FP on the stack? We can just save it in the callee's frame! I.e., frameSize includes 2 bytes for saved FP; prologue pushes old FP into the frame slot, sets FP=S. Epilogue restores FP from frame and restores S. 

But actually the caller doesn't need FP across calls if... the caller needs FP to address its own locals. If callee clobbers FP, caller must restore. So yes, save/restore in epilogue. Let's have the prologue store old FP at frame offset `frameSize` (i.e., just below the args)? Hmm, ordering. Let's define frame layout:

frame (allocated by callee): 
```
offset 0 .. localMax-1 : locals
offset localMax .. localMax+1 : saved FP
```
Wait, we need FP to point to frame base for addressing. Prologue:
1. S -= (frameTotal) where frameTotal = localBytes + 2 (saved FP) — let's align locals first then put savedFP at the top of the frame (highest address) so that savedFP is at FP+localBytes.
2. Save old FP: `LDA FP: LDY #localBytes: STA ($04),Y; INY: LDA FP+1: STA ($04),Y`
3. FP = S: `LDA S: STA FP: LDA S+1: STA FP+1`
4. Params: at FP + localBytes + 2 + i*size ... wait params were pushed by caller at S_before. After S -= frameTotal, S = S_before - frameTotal. So params at S_before + k = FP + frameTotal + k. Address offset = frameTotal + k. OK, just a compile-time constant offset. 

Hmm, but hold on: `($04),Y` — Y is 8 bits, and offset = frameTotal + k could exceed 255 if many params. Guard with an error if >255.

Epilogue:
```
  ; restore FP
  LDY #<localBytes: LDA ($04),Y: TAX: INY: LDA ($04),Y: TAY? 
```
Careful with register clobbering. Let's do: 
```
  LDY #<localBytes
  LDA ($04),Y
  STA <saveFPlo>   ; use a ZP temp
  INY
  LDA ($04),Y
  STA <saveFP+1>
  LDA S: SEC: SBC #<frameTotal: STA S: LDA S+1: SBC #>frameTotal: STA S+1
  LDA <saveFPlo>: STA FP: LDA <saveFP+1>: STA FP+1
  RTS
```
Wait, but we don't even need to restore S if we never leave it changed... we do change it, so restore. Fine. Actually simpler: epilogue sets `S = FP + frameTotal`? We have FP still = frame base. So: `LDA FP: CLC: ADC #<frameTotal: STA S: LDA FP+1: ADC #>frameTotal: STA S+1`. Then restore FP from frame. Good.

Hmm, but actually we don't need to save/restore S at all if we restore it at function exit — and if the function has multiple return points, we can funnel all returns to a single epilogue. Let's do that: each `return` jumps to the epilogue label. But the return value must be preserved: put the return value in a ZP temp area or in the caller's frame. Convention: return value placed in ZP `$08-$0F` (8 bytes max) by the callee; for structs nothing. Since return values are scalars/pointers (max 8 bytes), use ZP `$10-$17` as RV area. But nested calls: the caller reads RV right after the call returns, before making another call — so it's fine as long as we copy RV out of the ZP area into the destination immediately after `JSR`. Yes.

OK. And `JSR` uses the hardware stack for return addresses — that's separate from our software stack. Good. Hardware stack at $0100-$01FF is the 6502 default... conflict with our expression stack. Let's map:
```
$0000-$000F  ZP scratch: $00-$01 E(expr SP), $02-$03 S, $04-$05 FP, $06-$07 T1, $08-$0F RV/temps
$0100-$01FF  expression stack? or hardware stack
$0200-$02FF  hardware stack (set SP register to $FF at reset)
$0300-...    software data stack (locals/args), grows down from $0400 (configurable)
```
Let's define: expression stack region `$0100-$01FF` (256 bytes, compile-time absolute addresses). Data stack grows downward starting at `$0400` (end of a configurable region). Fine. Actually we could let the expression stack be in ZP... no, 256 bytes at $0100 is good.

Hmm, one concern: absolute addressing `LDA $01xy` costs 3 bytes + 4 cycles, fine.

**Arithmetic on 6502**:

For each op and each size, we need code. Sizes 1,2,4,8.

- Addition: 
  - size 1: `CLC; LDA a; ADC b; STA dst` (with flag handling for overflow? skip overflow; wraparound is natural for 8-bit).
  - size 2: `CLC; LDA a; ADC b; STA dst; LDA a+1; ADC b+1; STA dst+1`.
  - size 4, 8: same pattern.
  Since operands may be in registers/memory/imm, I'll implement a small set of "operand kinds": `IMM(value)`, `MEM(zp/abs address)` — for simplicity, materialize all operands into memory or registers? 

To keep codegen manageable, I'll implement the expression evaluator to always keep intermediate values in the expression stack (memory), and treat:
- integer constant → immediate
- variable/local/global → memory address (via FP-relative or absolute)
- dereference → runtime address (need a pointer temp)

Then each binary op takes two operands, each of which is one of {IMM, ABS-addr, ZP-indirect runtime}. To keep codegen simple, I'll **materialize operands into the expression stack or into a register pair (A/X)** and then use a generic "op emitter" that knows the operand location kinds. Let's define operand location as one of:
- `LOC_IMM8` (a compile-time constant, sign/zero extended appropriately)
- `LOC_MEM` (absolute address of the value; the value is at `addr..addr+size-1`) — we can use absolute addressing `LDA addr` / `LDA addr+1`. But if addr is only known at runtime (pointer deref), we need to load through a pointer. So introduce `LOC_IND` where a zero-page pointer register holds the address: value at `(ptr)` and `(ptr)+1` — using `($ptr),Y`? Zero page indirect indexed requires a *zero-page indirect* operand: `LDA ($06),Y` reads from address stored in $06-$07, indexed by Y. So if we keep the runtime address in ZP $06-$07 and set Y to the byte index, we get byte i of the value. 

So: represent each operand as:
- `OP_IMM`: 64-bit constant (we'll handle up to 8 bytes with 16-bit chunks... careful with 64-bit ops on 6502 — we can do them via 16-bit limbs. Let's support long (64-bit) via 16-bit limbs, using arrays of code.)
- `OP_ZP`: address is in a ZP 16-bit pointer slot (we allocate ZP pointer slots $18-$1F maybe). Value at `(*ptr)`.
- `OP_ABS`: value at a fixed absolute address.

To reduce complexity, I'll normalize: **always materialize both operands into memory locations** (expression stack or scratch), except when one is a small immediate that can be folded. Hmm, that's wasteful but simple and correct. Actually, let me allow a hybrid: the op emitter takes operands described by a struct with a `kind` and can emit appropriately. For addition:

```
emit_add(dst, src1, src2, size)
```
where each of dst/src1/src2 is an `Operand` {kind, ...}. To avoid a combinatorial explosion, I'll do this: for binary ops, ensure operands are in "loadable" form:
- If operand is IMM → we can load A with `LDA #imm` and X with `LDX #imm`.
- If operand is MEM (fixed address) → `LDA abs` etc.
- If operand is RUNTIME (address in ZP pointer) → `LDY #i; LDA (zp),Y`.

I'll write helper functions:
- `loadA(i)` — load byte i (of the "current" operand?) ...

Honestly, let me simplify by adopting a clean pattern: **all binary operations are performed on values staged in fixed ZP "operand registers"**: `OPL` (8 bytes at $20-$27) and `OPR` (8 bytes at $28-$2F) and `RES` (8 bytes at $30-$37)? That's a lot of ZP but we have 256 bytes: $00-$0F system, then $10-$3F operand buffers, then $40-$FF free/ZP pointer scratch. But zero page is precious and we need it for temporaries. Well, we have 256 bytes total; using ~$60 is acceptable.

But materializing every operand into ZP means lots of `LDA abs / STA $20` copies. It's fine for a "reference" compiler. Correctness and clarity over speed. Hmm, but the multiplication/division subroutines would then operate on ZP pointers — good, that's how we'd write them anyway.

Let me define the ZP map:

```
$00-$01 : E      ; expression stack pointer (16-bit) - do we need it? 
$02-$03 : S      ; data stack pointer
$04-$05 : FP     ; frame pointer
$06-$07 : T      ; scratch 16-bit
$08-$0F : R0..? 
$10-$17 : ACCA   ; 8-byte accumulator for current value being formed? 
$18-$1F : OP1    ; 8-byte operand buffer
$20-$27 : OP2    ; 8-byte operand buffer
$28-$2F : TMP    ; 8-byte temp
$30-$3F : more scratch / pointer slots
```

Hmm. Let me think about how the expression evaluator works with ZP operand buffers:

`eval(expr)` leaves the result in `ACC` = 8 bytes at $10-$17 (little-endian two's complement, sign-extended to 8 bytes). Then a binary op loads OP2 = ACC, evaluates RHS into OP1... no wait. Order: evaluate LHS → ACC; evaluate RHS → OP2 buffer; then combine ACC op OP2 → ACC.

But operands that are already in memory (locals) don't need copying — we can treat them as `OP_ACC`-style direct memory reads. Optimization: if RHS is a simple memory reference of known size, skip the copy. I'll implement a "fast path" for simple operands: `{IMM, LOCAL/GLOBAL mem addr, indirect ptr}` and use a unified "operand descriptor" with a `kind` enum:

```c
typedef enum { K_IMM, K_ZP, K_ABS } OKind;  // K_ZP: address held in ZP ptr at addrOfPtr
typedef struct { OKind k; uint32_t imm; uint16_t addr; uint8_t size; } Opnd;
```
- `K_IMM`: constant.
- `K_ABS`: value at absolute address `addr` (compile-time constant), size s.
- `K_ZPTR`: value at address `*(uint16_t*)zpPtrSlot`, size s (byte index i accessed via `LDY #i; LDA (zpPtrSlot),Y`).

Then binary op codegen: I need to load bytes. Let me write emitters:
- `emit_load_byte(Opnd *o, uint8_t byteIndex, target)`.

For a generic 8-byte-capable loop over limbs:

```
for (i = 0; i < n; i++) {
   load A = byte i of op1  (as signed/unsigned byte)
   load X = byte i of op2   -- but we need both in A for ADC
}
```
Hmm, we need two bytes to add. Pattern:
```
  ; A = op1[i], then ADC op2[i], store to res[i]
  LDA <op1 byte i>       ; immediate/abs/(ptr),Y
  ADC <op2 byte i>       ; imm/abs/(ptr),Y  -- but if op2 byte i is (zp),Y we need Y = i, which holds for op1 too only if same Y...
```
Problem: `LDA (zp),Y` uses Y as index; if we do `LDA (p1),Y` then `ADC (p2),Y`, Y must be the same for both, which is the case since both are byte index i. But the two pointers must be in different ZP slots — fine. And Y = i constant. OK that works! But if op1 is IMM and op2 is ZPTR, then `LDA #imm; ADC (p2),Y` — Y is set before. Fine.

But careful: if both operands are ZPTR with the same Y — fine. If one is K_ABS, we use `LDA abs` and `ADC abs` — no Y needed. Good.

So the general binary op emitter:

```
for i in 0..n-1:
   if i == 0:  ; low byte: no carry-in adjustment for add
   emit load A = op1[i]
   emit op with op2[i] (ADC/SBC/ORA/EORA/AND/CMP...)
   emit store to res[i]
```
For subtraction: `SEC` before byte 0; then each subsequent `SBC #0` for borrow propagation. Wait: for multi-byte subtract, byte 0: `SEC; LDA a0; SBC b0` → carry set if no borrow. Byte i: `LDA a_i; SBC b_i` — SBC subtracts (1 - carry) so it propagates the borrow automatically. Yes! Classic. Good.

For comparisons: need to compare two n-byte values. Standard: compare high bytes down to low, or use subtraction and check signs. For signed comparison: 
```
; compute a - b, then check sign/zero
SEC: for i: LDA a_i; SBC b_i; store to res_i (borrow propagates);
then after loop: result sign byte (bit7 of res[n-1]) and zero flag from res[0]==0 ...
```
Signed: `a < b` iff sign(res) != sign(borrow)? For signed comparison, a-b overflow can mislead. Standard approach: compare from the most significant byte downward, first differing pair decides:
```
; signed compare a vs b of n bytes:
for i from n-1 down to 0:
    LDA a_i ; CMP b_i ; BCC less ; BCS greater ; (equal → continue)
    ; can't compare bytes directly for signedness! CMP treats as unsigned.
```
Right, `CMP` is unsigned. To compare signed bytes: compute `a_i - b_i` and look at the sign of the difference (with carry trick) — for the highest byte, we want `signed(a_i) < signed(b_i)`. Trick: `SEC; LDA a_i; SBC b_i; BCC ...` — the carry after SBC gives unsigned borrow. Hmm.

Standard trick for signed comparison of the top byte: flip the sign bits. Or: for the top byte pair, do `LDA a_top; EOR b_top; BPL equal-ish...`. 

Alternative approach: compute `d = a - b` (n bytes) into a temp, then:
- signed: `a < b` iff (sign(d) != carry_borrow) ... Let's think: with n-byte two's complement, a - b computed mod 2^n. Overflow occurred iff sign(a) != sign(b) and sign(result) != sign(a). Then the true mathematical difference is out of range. Hmm. A cleaner method: compare the top bytes as signed using the "add with sign correction" trick:
  - To compare two signed bytes X and Y: compute `X - Y` via `SEC; LDA X; SBC Y` → carry C indicates unsigned borrow; but we want signed. Instead compute `(X ^ 0x80) - (Y ^ 0x80)`? Not right either because of borrow.
  
  Common approach: signed compare of two n-byte values by first comparing top bytes with a signed test:
  ```
  ; signed compare top byte: 
  LDA a_top : EOR b_top : ...
  ```
  Ugh.

  Simplest robust approach: **offset both values by adding a bias of 2^(n-1)** to convert signed to unsigned ordering, then do unsigned comparison. That requires an extra n-byte add. Doable but wasteful.

  Alternative: implement signed comparison via subtraction and then check: `a < b` (signed) iff `sign(a-b) != sign(a) || sign(b)`... Let me derive. Let A,B be n-bit signed values, D = (A - B) mod 2^n, and let overflow V be set. Signed comparison result: A < B iff (A - B) underflows in signed arithmetic. In signed arithmetic, "A < B" iff:
  - If no overflow: sign(D) indicates: D < 0 (as signed) → A < B; D == 0 → equal; D > 0 → A > B.
  - If overflow (occurs when sign(A) != sign(B)): then A-B overflows; e.g., A = +max, B = -1 → D = 0 with... hmm let's compute with n=8: A=127, B=-1. A-B = 128 → mod 256 = -128 (signed). Sign(D) = negative → says A < B, but actually 127 > -1. So overflow breaks it. With overflow: A>B iff A>0 (since overflow with sign(A)!=sign(B) means A>0>B... wait no: overflow in A-B happens iff sign(A)!=sign(B). If A>0 and B<0, then A>B. If A<0 and B>0, then A<B. So on overflow, the comparison result is just sign(A)! Nice. So:
  ```
  signed compare A vs B:
    compute D = A - B, note sign(D) [bit7 of top byte] and overflow V.
    if V: result = sign(A) comparison (A>0 → A>B)
    else: result = sign(D)
  ```
  Detecting overflow requires tracking. Alternatively, use the bias trick which avoids overflow detection: compute A' = A + 2^(n-1) (i.e., flip the top bit!) — flipping the top bit of a signed value maps signed order to unsigned order: for n=8, -1 (0xFF) → 0x7F, 127 (0x7F) → 0xFF. Yes! XOR with 0x80 on the top byte converts signed ordering to unsigned ordering. So:
  - signed compare: for the top byte pair, XOR both with 0x80 and do unsigned compare (BCC/BCS). Actually we don't even need to store it: just do the compare on the top byte with the sign bit flipped and then continue down for equality.
  
  So: **signed comparison algorithm**: 
  ```
  ; compare top bytes with sign flipped, then lower bytes unsigned
  for i = n-1 downto 0:
     if i == n-1: A = a_i ^ 0x80 (i.e., LDA a_top; EOR #$80), B = b_i ^ 0x80
     else: A = a_i (LDX/LDA abs), B = b_i
     LDA A; CMP B; BCC L; BCS G; (continue)
  ```
  But how to load "a_i XOR 0x80" generically? `LDA a_i: EOR #$80` needs an extra EOR per top byte — but only one EOR total (on the top byte). So:
  ```
  ; top byte: LDA <a_top>; EOR #$80; CMP <b_top with flip>  -- can't flip b in place with CMP.
  ```
  Hmm, we need to flip both. Options: flip only one? Signed order: A < B signed iff (A^0x80) < (B^0x80) unsigned — flipping both. Flipping only A: A^0x80 vs B — not equivalent. Alternatively, flip only B: same issue.
  
  Alternative: use the trick: to compare signed A vs B where we can only do unsigned CMP: compute `A - B` and use... 

  Alternative approach: implement signed comparison by *sign-extending to a common signed representation and comparing the top bytes with a manual signed byte compare*:
  ```
  ; signed byte compare of X (in A after flipping?) ...
  ```
  We could emit: for the top byte, `LDA a_top; EOR #$80; TAX`... wait then we need B flipped too: `LDA b_top; EOR #$80; CMP <tmp>`? We can't CMP with an immediate against X directly... `CPX #imm` compares X with immediate. So: `LDA a_top: EOR #$80: TAX: LDA b_top: EOR #$80: CPX ...` no, CPX compares X with an immediate, not with A. `TXA` then `CMP b_top'` — but we'd need b_top' in memory or as an immediate.

  Simpler: use the subtraction approach with overflow detection using the carry out of the top byte's SBC. Actually here's the classic: for multi-byte signed comparison, use SBC to compute the difference and then check both the sign of the result and... 

  Let me think again. Actually there's a neat trick: for signed comparison, we can compare using the *sign bit* of the difference computed with the right carry handling:
  `SEC; LDA a_top; SBC b_top` gives carry C (1 = no borrow = a_top >= b_top unsigned). For signed comparison of just the top bytes, we want signed compare. The classic solution is to compare `(a_top & 0x7F)` vs... no.

  Alternative trick: **XOR both with 0x80 in memory before comparing**. We could compute the comparison as: `d = a - b` per byte with `SBC` and look at the *borrow* pattern... 

  OK here's a cleaner idea. Do the whole comparison with a *bias*: compute `A' = A + 2^(n-1)` and `B' = B + 2^(n-1)` as unsigned n-bit values, then unsigned-compare. Since n ≤ 8 bytes, that's an n-byte add for each operand — but we only need to compare, so we can do it in a loop that computes both biased values and compares... that's basically a subtraction loop anyway.

  Hmm, what about doing signed comparison as: subtract with the "sign" handling using `BIT`? 

  Let me revisit: maybe the simplest correct approach: perform the subtraction `D = A - B` byte-by-byte with `SEC` at the start and `SBC` for each byte — the carry chain handles multi-byte borrow correctly. Then determine the signed result:
  - Let `sD` = bit 7 of the top byte of D.
  - Overflow V for signed subtraction A-B occurs iff sign(A) != sign(B) and sD != sign(A).
  - So the signed comparison: 
    - if sign(A) != sign(B): result determined by sign(A) [A>B if sign(A)=0]. Actually more precisely when sign(A)!=sign(B), the mathematical difference definitely overflows and the true order is: A > B iff sign(A) == 0.
    - else (signs equal): no overflow possible; result order = signed(D) i.e. A > B iff sD == 0 and D != 0, A == B iff D == 0.
  So I need: compare the sign bits of A and B; if different, branch on sign(A); else do the subtraction and compare using sD and the zero flag of the whole D.

  Implementation:
  ```
  ; signed less-than test: 
  LDA <a_top> ; EOR <b_top> ... to test sign difference we need both bytes.
  ```
  We can't easily test two memory bytes' signs without loading both. But we CAN: `LDA a_top: EOR #$80: ...` hmm.

  How about this trick for testing signed(a) vs signed(b) on top bytes with only one load at a time:
  ```
  LDA a_top: EOR #$80: TAX      ; X = flipped a_top (so X order matches signed order)
  LDA b_top: EOR #$80: CPX #0 ... no, need CMP with X.
  ```
  `CPX #imm` only. But: `LDA b_top: EOR #$80: SEC: SBC X??` no SBC X.
  Hmm: after `TAX`, we have a_top^0x80 in X and A. We could `LDY b_top: LDY...` then `TYA`? `LDY b_top: TYA` doesn't exist... Actually `LDX #imm / LDY #imm` are immediates; `LDY abs` exists! `LDY a_top` then `TYA` → A = a_top. So we can move memory→A via two loads. But comparing X with Y requires... there's no CPY X. 

  We could do: `LDA b_top: EOR #$80: STA tmp: LDA a_top: EOR #$80: CMP tmp: ...` using a ZP temp. That works but is verbose.

  Alternative: I realize there's a much simpler universal approach — **compare signed by using the sign-extension to a wider unsigned representation**. Since we're free to store to a temp buffer, let's just say: for signed comparison, compute `D = A - B` in an n-byte temp using SBC chain, and also we need to detect overflow. Overflow detection: we can compute the carry chain manually with a loop that branches on carry... 

  You know what — let's simplify the whole thing: **for signed multi-byte comparisons on 6502, compare the top bytes as signed using this sequence, which is standard in 6502 code**:
  ```
  ; compare a (signed) vs b (signed), n bytes, result flags for a<b
  LDA a_top
  EOR #$80        ; flip sign bit of a
  TAX              -- no.
  ```
  Standard technique used in real code: to compare two signed values, you flip the sign bits of BOTH operands before an unsigned compare. If one operand is an immediate constant, flipping is free (just use the pre-flipped immediate!). If the other is in memory, you can flip it with one EOR. So:
  ```
  LDA b_top          ; put b's top byte in A
  EOR #$80
  ; now we want to compare with a_top^0x80
  ...
  ```
  Two memory bytes → we need one in A and one in memory-flipped. So: store the flipped one into a scratch ZP byte and CMP it. That's 3-4 extra bytes. Acceptable! Let's just do:

  ```
  ; signed compare a vs b, sizes n
  ; compute "a ^ signmask" vs "b ^ signmask" for the top byte, unsigned for all other bytes
  LDA <a_top>
  EOR #$80
  STA <zb>            ; ZP scratch
  LDA <b_top>
  EOR #$80
  CMP <zb>
  BCC label_less
  BCS label_greater
  ; equal so far: compare remaining bytes unsigned, from i=n-2 downto 0
  ```
  But careful: if a_top == b_top we continue with lower bytes — but those need unsigned compare which is just CMP. Right.
  
  Hmm, but for immediates as operands, we can fold: if op2 is an immediate, `CMP #imm'` with imm' pre-flipped, and `LDA a_top; EOR #$80` — but wait, we still need to flip a_top. If op1 is also an immediate, we can just compare two flipped immediates at compile time! Nice optimization. I'll implement the general path with a ZP scratch byte and special-case where easy.

  Honestly, maybe simpler: implement signed comparison by **always** computing into ZP scratch buffers: copy both operands (sign-extended to 8 bytes) into scratch, then compare 8 bytes. That's uniform and simple, at a cost of copies. Since correctness/clarity > speed, and the spec is about "informal pseudocode", I'll favor clarity but still emit reasonable code.

  Let me settle: I'll implement a "compare" helper that:
  1. Ensures both operands are in a canonical form: `Opnd` with kind IMM (sign-extended 8-byte value known at compile time) or a memory address (absolute or ZP-pointer-based).
  2. For unsigned compare: loop from top byte down, using CMP; special handling for immediates (fold at compile time if both are immediates; if one is imm and the operand bytes are compile-time known, fold).
  3. For signed compare: loop from top byte down; on the top byte use the flip trick.

  To keep code from exploding, I'll require that for comparisons, operands be "materialized" into either a ZP scratch 8-byte buffer or a fixed absolute address. I'll add a function `materialize(Opnd*, into: ZP scratch or keep)` that copies an operand into a fixed ZP buffer if it's not already a simple memory operand... Hmm, but then the compare loop just uses ZP-based `(ptr),Y` addressing for both, which is uniform! Let's do:

  **Design decision: for all binary/unary ops on the 6502, operands are materialized into fixed ZP buffers** `OP1BUF` (8 bytes) and `OP2BUF` (8 bytes), and the result into `RESBUF` (8 bytes), then copied out to the destination. Wait, but that means for `a + b` where a, b are locals, we do: copy a to OP1BUF (n loads/stores), copy b to OP2BUF, compute, store. That's a lot of instructions but very predictable and easy to generate. And for the expression stack, we could just use ZP buffers instead of a stack... but nested expressions need a stack. Use the expression stack region at $0100-$01FF with compile-time-known absolute addressing, and materialize into OP buffers only when needed for the op.

  Hmm, hmm. Let me reduce: I'll allow the op emitter to accept operands described by an enum:
  ```
  typedef struct { int kind; /* IK_IMM, IK_ZP, IK_ABS */ ... } 
  ```
  and write the op emitters generically using helper functions `emitLoadByte(dst, op, i)` and `emitStoreByte(op, i, srcRegMode)`. I'll write generic loops that produce reasonable code. This is basically what I described. Fine — let's accept some redundancy.

Given the enormous scope, I need to decide how much to actually write. The user asks for a compiler. I should deliver something substantial and coherent. I cannot write a 10,000-line perfect compiler. I'll aim for a well-structured ~2000-3000 line implementation covering:

- Full lexer/preprocessor? No preprocessor except maybe `#include`? Skip preprocessor (mention it).
- Parser for declarations, function definitions, expressions with full precedence.
- Type system: char/short/int/long (+float/double on x86), pointers, arrays, implicit conversions, integer promotions, usual arithmetic conversions.
- Constant folding (at least basic).
- Codegen: 6502 (native 6502 assembly, ca65-ish or generic 6502 syntax) and x86 (AT&T or Intel? I'll use AT&T for GNU as, or a simple Intel syntax?). I'll pick AT&T syntax for x86 (GNU as compatible, 32-bit) — or maybe generate x86-64 SysV? 32-bit IA-32 with cdecl is simpler for 64-bit values? No, 64-bit needs 64-bit registers; can do with REX prefixes in AT&T. Let's target 32-bit x86 (i386) cdecl with float/double via x87 FPU (ST(0)) — that keeps float support simple and matches "float/double" support. 32-bit cdecl passes args on the stack; floats in eax (float bits) / st(0)? For cdecl, float args are passed on the stack too (as 32/64-bit values). Passing floats on the stack in cdecl works: the caller pushes the bit pattern. That's simple. And return: float in ST(0)→ we'd need to store to memory then load into eax... For simplicity: float/double returns via ST(0) is standard for x87 but messy for our evaluator. Alternative: keep floats in memory (ZP-ish/stack) and use `FLD`/`FST` with a memory-based convention. I'll define: floats are passed on the stack as raw bit patterns (little-endian), and results are computed on the x87 stack and stored to memory. Return value of float: in ST(0), and the caller does `FSTP` into the destination... but then a function returning float followed by evaluation: we'd `FLD` it again. Let's define: the return value of a float function is left in ST(0) (standard i387 calling convention for x87 — yes! The classic cdecl+x87 convention leaves float returns in ST(0)). And we'll manage an x87 "value stack" in the compiler mirroring the expression stack, plus handle spills. That's clean: floats live on the FPU stack conceptually; our expression evaluator tracks whether the current value is an integer or float.

  Simplification: for float expressions, evaluate into a compiler-managed set of FPU stack slots with spilling to memory when the FPU stack has more than 8 entries. For a demo, we can assume depth ≤ 8 and error otherwise, or spill. Let's spill: keep float values also mirrored in memory. Actually simplest correct approach: **keep floats in memory only** and use memory-operand x87 instructions (`FLD DWORD PTR [..]`, `FADD DWORD PTR [..]`, `FMUL`, `FSUB`, `FDIV`, and for division we need the reverse: `FDIVRP`... For `a - b` with a,b in memory: `FLD a; FSUB b; FSTP res`? `FSUB b` computes ST0 = ST0 - b. Yes. For `a / b`: `FLD a; FDIV b`. Since FDIV is ST0 = ST0/op, order works out: load a then FDIV b gives a/b. Good, all binary float ops: `FLD op1; <op> op2; FSTP res` — except for comparisons: `FCOM`/`FXAM`... For float comparisons we can use `FCOM` with condition codes (CO3, CO2, C0) — messy. Easier: use `FCMP`-like via `FCOM`? Hmm, x87 condition codes: after FCOM (unordered → ZF,PF,CF; less → ...). The standard mapping for `FCOM st(1), ST0`... Let's use the simpler approach: compare using `FCOM` then `FSTSW ax` and test bits — or use the x87 conditional move trick. 

  Alternatively: since we support float, we could implement float comparisons as: `FLD a; FCOM b;` then use `FNSTSW` + test. To keep codegen simple I'll implement float compare as: compute `a - b`? No, NaN/inf issues. 

  Practical approach: use x87 flags via `FSTSW AX` then `SAHF` then `JP/JNP`, `JZ`, `JS`... Actually after FCOM, the flags in EFLAGS are not set; the x87 condition codes C0,C2,C3 hold the result. `FNSTSW AX` puts them in AX: C0=bit8, C2=bit14, C3=bit13. Standard test for "a < b": 
  - `FCOM` (compare ST0 with ST(1)? careful with order) 
  - Ordered less-than: C0=1? Let's recall: FCOM sets: unordered (NaN/QNaN): C0=1,C2=1,C3=1; ST0 > ST1: C0=0,C2=0,C3=0; ST0 < ST1: C0=0,C2=0,C3=1; equal: C0=0,C2=1,C3=0.
  - So "a < b" where a=ST0, b=ST(1): C3=1, C2=0, C0=0 → test: `FSTSW AX; MOV BX,AX; AND BX,0x4500; CMP BX,0x0400; JL/JGE`. This is doable but let me simplify by using the classic sequence:
    ```
    FLD a
    FCOMP b        ; compare and pop both
    ; now flags: use FNSTSW AX; test
    ```
    Simpler: for float comparisons, convert the compare into an integer 0/1 by using a helper: 
    ```
    FLD a; FCOPYSIGN? no.
    ```
    Alternative trick: implement float `<` as: `FLD a; FCOM b; FNSTSW AX; MOV dx,ax; AND dx,#0x4500; CMP dx,#0x0400; setle/setl ...`. That's ~6 instructions per comparison. Fine.

    Even simpler: many toy compilers implement float comparison by comparing bit patterns after normalization — no, incorrect.

    I'll implement float comparison via `FCOM` + `FNSTSW AX` + test. Let me get the mapping right:
    - After `FCOM` with ST0 = a, ST(1) = b (i.e., we loaded a first, then b is below): the comparison is a vs b. FCOM compares ST(0) with ST(1). Flags: 
      - ST0 > ST1: C0=0, C2=0, C3=0
      - ST0 < ST1: C0=0, C2=0, C3=1
      - ST0 = ST1: C0=0, C2=1, C3=0
      - unordered: C0=1, C2=1, C3=1
    - So "a < b" (ST0 < ST1) ⟺ C3=1, C2=0, C0=0 ⟺ (AX & 0x4500) == 0x0400.
      - C0 = bit 8 = 0x0100; C2 = bit 14 = 0x4000; C3 = bit 13 = 0x2000.
      - a<b: C0=0,C2=0,C3=1 → mask result 0x2000
      - a>b: 0x0000
      - a==b: C2=1 → 0x4000
      - unordered: C0=1,C2=1,C3=1 → 0x4100
    - For `a < b` as a branch: use `FSTSW AX; MOV BX,AX; AND BX,#0x4500; CMP BX,#0x2000; JL/JGE ...` Hmm, mapping to JL: masked value 0x2000 means less. 0x0000 means greater. 0x4000 equal. 0x4100 unordered. 
      - "less than" test: masked == 0x2000 → we could do: masked - 0x2000 ... Let's simply generate: `FSTSW AX; MOV BX, AX; AND BX, #0x4500;` then for `<`: we want to jump when BX == 0x2000. Compute `BX XOR 0x2000`? Hmm. Alternative: note that masked value 0x2000 has bit13 set and bit14 clear; 0x0000 has both clear; 0x4000 has bit14 set; 0x4100 has both. Consider `masked` as a number: less=0x2000 (8192), greater=0, equal=0x4000 (16384), unordered=0x4100. Not monotonic. 
      
      Use two tests or use the "sign" trick: Since C3 is bit 13 and we can shift... Let's just emit: `AND BX, #0x4500; CMP BX, #const; JE target` style with explicit equality comparisons — always correct, just verbose. For `<`: `CMP BX, #0x2000; JE less` (jump if equal). For signed float comparisons where NaN semantics matter, `!=` should be true for NaN etc. I'll implement the 4 comparisons with explicit equality tests against the 4 possible masked values combined appropriately:
      - `<`: unordered || (C0=0,C2=0,C3=1) → masked in {0x4100, 0x2000}
      - `>`: masked == 0x0000
      - `<=`: masked in {0x4100, 0x2000, 0x4000}
      - `>=`: masked in {0x0000, 0x4000}
      - `==`: masked in {0x4000}
      - `!=`: everything else {0x0000,0x2000,0x4100}
      I'll implement these with `CMP`/`JE`/`JNE` combos or a small table lookup. Table lookup: `MOV BX, masked; SHR BX, #... ` Hmm. Simplest: emit a sequence of compares. Since these are in condition context (we generate a branch to a label), I'll implement float comparison as: compute the masked value into a ZP/memory byte, then branch with a chain of comparisons. Or even simpler: **convert the float comparison into a boolean value in memory** using a helper function `__fcmplt` etc.? But the spec says only include helper subroutines when needed and only once each — helper functions are allowed! I could implement float comparisons as calls to runtime helpers `__flt_lt`, etc. That's clean but the spec's "ad-hoc subroutines" mention is about multiplication for each int size. I think using a few runtime helpers is fine and even desirable. But let's not over-rely.

Hmm. OK. Time check: This is getting very long. I need to make a decision about scope and write the code. Let me scope it as follows and be honest in the answer about limitations.

Given the response length constraints, I'll write a **single-file compiler** (~1500-2000 lines) with:

- Lexer
- Recursive descent parser
- Type checking (simple, permissive with implicit conversions)
- Backend interface with two implementations
- Driver: `ccm [-t 6502|x86|both] [-o file] files...`

I'll write it in a way that's plausible and mostly correct, and clearly document limitations. I should also provide a sample C-- program and expected output snippets.

Let me now write the actual code. I'll be disciplined.

### Front end design

```c
/* types */
typedef enum { T_VOID, T_CHAR, T_SHORT, T_INT, T_LONG, T_FLOAT, T_DOUBLE, T_PTR, T_ARRAY } TypeKind;
typedef struct Type {
  TypeKind k;
  struct Type *base;      /* pointee or element */
  long size;              /* bytes: element size for arrays */
  long count;             /* array length (-1 unknown) */
  int isSigned;
} Type;
```
Intern: canonical type interning via a list.

Symbols:
```c
typedef enum { S_VAR, S_FUNC, S_PARAM, S_TEMP } SymKind;
typedef struct Symbol { char *name; SymKind kind; Type *type; int scope; ... backend-specific } Symbol;
```
Scopes: linked list of scope stacks with a symbol table (linear search or hash). Use a simple hash or linear list; keep it simple with linked list per scope.

AST:
```c
typedef enum {
  E_CONST, E_VAR, E_BINOP, E_UNOP, E_ASSIGN, E_CALL, E_INDEX, E_CAST, E_COND, E_COMMA, E_SIZEOF, E_ADDR
} ExprKind;
```
Binary ops: add sub mul div mod, shl shr, and or xor, eq ne lt gt le ge, logand logor.
Unary: neg, bnot, lnot, deref, addr-of.

Statements: block, if, while, do-while, for (spec doesn't mention `for` — skip `for`? The spec lists if-else, while, do-while. I'll add `for` as a convenience? Better to stick to spec: no `for`. Hmm, but a compiler without for-loops is painful. The spec says "The language supports function declarations and calls, if-else blocks..., while and do..while loops". I'll support exactly those (plus declarations and expression statements and `return`). I'll mention that `for` isn't part of C-- per spec. Actually, I could add `for` as an optional extension behind a flag... nah. Let me just not support `for`, or support it as sugar. I'll skip it to stay faithful, but maybe support it since it's trivial sugar and users will expect it... I'll skip. Stay faithful to spec. Hmm, I'll include it but note it as an extension? No — faithfulness. Skip `for`.

Declarations: `char c, *p; int a[10];` Global: `int g;` with optional initializer. Function: `int f(int a, char *p) { ... }`. Types: only built-in scalar types + pointers + arrays. No struct, no typedef? "The language doesn't support any types beyond the built-ins" — so no typedef either, strictly. I'll allow typedef? No. Keep: `char short int long` + `*` + `[]` + `float double` (x86 only).

Function prototypes: needed for forward declarations. Also implicit function declaration? Require declaration.

Expression semantics: 
- Integer promotions: char/short → int; then usual arithmetic conversions to the larger type.
- Pointer arithmetic: byte-based per spec.
- Array-to-pointer decay.
- Comparison/assignment conversions with truncation.

Codegen: I'll generate an AST-walk with a "backend" vtable:

```c
typedef struct Backend Backend;
struct Backend {
  void (*init)(Backend *b);
  void (*genFunction)(Backend*, Func *);
  void (*finish)(Backend*);
};
```

To reduce work, maybe generate a simple **stack-machine IR** first (postfix expression tree with typed nodes) and then translate that to both backends. That's more work upfront but makes each backend simpler. Given time, I'll do direct AST walking in each backend, sharing the semantic analysis. That duplicates some logic but is more direct.

Actually, a middle ground: the frontend produces a "typed AST" already desugared (conversions inserted, array decay done, constant folding, address-of handling). Then each backend walks it. Let's do that.

Let me now write the code concretely. I'll write:

**ccm.h** – shared decls
**main.c** – driver + option parsing
**lexer.c**
**parser.c** + AST
**sema.c** – resolve names, types, convert
**gen6502.c**
**genx86.c**
**runtime** helpers maybe emitted inline by backends (emitted as assembly subroutines when used).
**Makefile**
**examples/*.cmm**

That's 8 files. Long but let's go. I'll write compactly but readably.

Let me think about how much detail I can realistically produce with high quality. I'll aim for a solid implementation of the front end and the x86 backend, plus a solid 6502 backend for integer ops (float/double rejected on 6502). Let me write it.

---

#### Lexer

Tokens: identifiers, numbers (decimal/hex, with suffixes? keep simple: decimal and hex; no suffixes except maybe `L`? I'll support `l`/`u` suffix minimally — skip), char literals `'a'`, string literals `"..."`, operators, punctuation, comments (`//` and `/* */`), preprocessor lines (`#...`) skipped.

Keywords: char short int long float double if else elseif while do return sizeof? The spec doesn't mention sizeof but it's useful; I'll include it as it's basic. Hmm, "supports basic arithmetic, logic, comparisons, assignment, pointers, functions, if-else, while, do-while". sizeof is not mentioned but is harmless. I'll include `sizeof` (documented as an extension) — or maybe skip to be faithful. I'll include it; it's practically needed for pointer arithmetic. Eh. Let me include it and note it.

Let me write the code now. I'll be systematic.

```c
/* ccm.h */
#ifndef CCM_H
#define CCM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
...
#endif
```

Let me draft the whole thing mentally and then write out.

**Types:**

```c
typedef enum { TK_VOID, TK_CHAR, TK_SHORT, TK_INT, TK_LONG, TK_FLOAT, TK_DOUBLE, TK_PTR, TK_ARRAY } TKind;

typedef struct Type {
    TKind kind;
    struct Type *base;   /* element or pointee */
    long elemsize;        /* bytes for char/short/int/long/float/double/pointer; for array: element size */
    long count;           /* array elements, -1 if unknown */
    int uns;             /* unsigned flag */
    struct Type *canonical;
} Type;
```
Simplify: no unsigned support (spec doesn't mention `unsigned`). Keep signed only, plus a flag for future. I'll keep `uns` but not parse `unsigned`. Actually let's keep it minimal: signed only. Drop `uns`.

Type printing for error messages: needed. Implement `type_name()`.

**Symbols:**

```c
typedef struct Symbol {
    struct Symbol *next;   /* next in scope chain */
    char *name;
    int kind;              /* SK_VAR, SK_FUNC, SK_LABEL */
    Type *type;
    int scopeDepth;
    /* storage */
    int isParam; int paramIndex;
    int global;            /* 0=local */
    long offset;           /* frame offset (bytes) or global data offset */
    /* codegen info */
    long frameOff;
    long stackOff;
    void *be;              /* backend-specific data */
    struct Func *fn;       /* for SK_FUNC */
    int defined;
} Symbol;
```

**Func:**
```c
typedef struct Func {
    char *name;
    Type *ret;
    Symbol **params; int nparams;
    Stmt *body;
    Symbol *locals;  /* scope head */
    int nlocals; long frameSize;
    int defined;
    void *be;
} Func;
```

**AST:**
```c
typedef enum {
  N_CONST, N_VARREF, N_BIN, N_UN, N_ASSIGN, N_CALL, N_IDX, N_CAST, N_COMMA, N_COND, N_SIZEOF, N_STRLEN? no.
} NKind;

typedef enum {
  O_ADD,O_SUB,O_MUL,O_DIV,O_MOD,O_SHL,O_SHR,O_AND,O_OR,O_XOR,O_EQ,O_NE,O_LT,O_GT,O_LE,O_GE,
  O_LAND,O_LOR,
  U_NEG,U_BNOT,U_LNOT,U_DEREF,U_ADDR  (U_ADDR handled specially)
} Op;

typedef struct Expr {
  NKind k;
  Op op;
  Type *type;         /* result type after semantics */
  long long ival;      /* for N_CONST */
  double dval;
  Symbol *sym;         /* for N_VARREF */
  struct Expr *a,*b,*c;
  int tmp;             /* backend: assigned location */
  void *be;
} Expr;
```

Statements:
```c
typedef enum { S_BLOCK, S_IF, S_WHILE, S_DOWHILE, S_EXPR, S_RETURN, S_DECL, S_EMPTY, S_BREAK?, S_CONTINUE? } SKind;
```
Spec doesn't mention break/continue. Skip them (or add? `while` loops without break are painful but faithful). Skip.

Block: `Stmt **list; int n;`
If: cond, then, else.
While: cond, body. DoWhile: body, cond.
Return: expr.
Decl: list of var decls with initializers (handled by generating assignments).

Parsing declarations: `type declarator` where declarator can be `name`, `name[N]`, `*name`, `*name[N]`, `(*name)(params)`? Function pointers add complexity — the spec doesn't mention function pointers. Skip function pointers (error "not supported"). Actually function pointers would be needed for qsort-like stuff but there's no stdlib. Skip.

Now: **Semantics**. Key rules:
- Array type in a declaration: `int a[10]` local → array of 10 ints in frame. Global → in data section.
- When used in an expression, array decays to pointer to first element (except `sizeof(a)` and `&a`).
- Pointer arithmetic byte-based: `p + n` → address + n*sizeof? Per spec: byte-based, so just + n. Hmm, but then `p[1]`... I decided subscript scales. Let me reconsider once more. 

You know, I think the cleanest faithful interpretation: **In C--, pointer arithmetic is byte-based**: `p + 1` adds 1 byte. And array subscript `a[i]` is defined as `*(a + i * sizeof(*a))` — the compiler scales the index. This is a coherent rule set, matches the spec sentence, and stays usable. I'll document it. Also `p - q` for two pointers gives the byte difference (not element count). I'll do that and document.

- Implicit conversions: value conversions (integral promotion, usual arithmetic conversions, float↔int, truncation, pointer↔int? no — allow pointer to pointer, pointer to char*, and pointer↔int with explicit cast only). Assignment conversions.

**Constant folding**: fold constant binops (with care for div by zero, shifts). Also do simple strength reduction? Skip.

Now the backends.

#### x86 backend

Target: 32-bit i386, cdecl, GNU as AT&T syntax. `.text`, `.globl`, `.data`, `.bss`.

Register allocation: simple. Use a small set: eax, ebx, ecx, edx, esi, edi for values; but for simplicity use a stack-machine approach with a virtual stack mapped to memory + a couple of registers. Given the effort, I'll do:

- Locals in the stack frame at `-4(sp)`... but with cdecl and calls, sp changes only in prologue/epilogue, so `-N(%ebp)` frame pointer addressing is easy. Use `%ebp` frame pointer. Locals at `ebp - offset`.
- Expression evaluation: keep values on the machine stack (`pushl`) for depth ≤ some limit; that's the simplest correct approach for a stack machine: each expression node evaluation pushes/pops. But then binary ops need to pop into registers: 
  ```
  ; a + b
  <eval a>       ; pushes eax (value)
  pushl %eax      ; or keep in eax and eval b into edx
  <eval b>
  popl %ecx / movl %edx,%ecx ...
  ```
  Simpler: evaluate a → push; evaluate b → pop into %ecx (so eax = b? no). Let's define convention: `eval(e)` leaves the value in `%eax` for integers. For a binary op: `eval(a); pushl %eax; eval(b); movl %eax,%edx; popl %eax;` then op on eax/edx → eax. That's 3 extra instructions per op but dead simple and correct. Use `%ecx`/`%edx` as needed. For shifts, need cl: `movl %edx,%ecx; sall %cl,%eax`. OK.
  
  To reduce noise, add peephole-ish handling: if b is a constant or a simple variable, use immediate/direct operands. I'll add a small helper for "operand as asm string" with kinds: imm32, mem at ebp-off, mem at global label, mem at (%eax) etc. Let me define an `Operand` struct for x86:
  ```c
  typedef struct { int kind; /* X_IMM, X_MEM_EBP, X_MEM_ABS, X_MEM_PTR(eax holds addr), X_REG */ long long imm; long off; char *label; int size; int reg; } Op;
  ```
  And emit ops with template strings.

- Floats: x87. Convention: float values live in memory? or on the FPU stack? Mixed. Let's use: `eval` for float leaves the value in `%st(0)`, and we track that. For binary float ops: `eval(a)` → ST0; `fld st(0)`? Standard approach: to compute a op b: eval a → ST0; eval b → ST0 (with a in ST1); then `FADD`/`FMUL` computes ST0 = ST0 op ST1 → wait, `FADD` does ST0 = ST0 + ST1 then pops. So after `FADD`, ST0 = a + b. For subtraction/division we need reversed order: `FSUB` does ST0 = ST0 - ST1 = b - a, wrong. Use `FSUBRP`/`FDIVRP` (reverse subtract/divide): ST0 = ST1 - ST0. Yes! `FSUBRP %st(0)` and `FDIVRP %st(0)` — those exist (F-subReverse, F-divideReverse). Alternatively `FADD`/`FMUL` are commutative so fine. So: `FSUBRP`, `FDIVRP` handle order. 
  - Comparisons: `FCOM` variants. For `a < b` where a is in ST1 (deeper) and b in ST0 after evaluating b... order gets confusing. Let's define evaluation order: evaluate a into ST0; then for the right operand, evaluate into ST0 with a in ST1. Then `FCOMPP`/`FCOM` compares ST0 vs ST1. For comparisons we need a specific result and then pop both. Using `FCOM` then reading flags via `FNSTSW` is doable but ugly.
  
    Alternative for comparisons that's much simpler: use x87 conditional moves? Or use the "FUCOMI"? Hmm.
    
    Simplest robust: implement float comparison as: compute the comparison result via `FCOM`+`FNSTSW AX`+test, or via a helper function. Let me implement using this well-known sequence:
    ```
    ; compare ST0 (=b) with ST(1) (=a); want boolean in eax
    FCOM %st(1)   ; hmm
    ```
    Let me instead use the approach: after both operands are in place (a in ST1, b in ST0 — i.e., we evaluated a first then b), the x87 comparison flags after `FCOM` compare ST0 (b) with ST(1) (a):
      - b > a: C0=0,C2=0,C3=0
      - b < a: C0=0,C2=0,C3=1
      - b == a: C0=0,C2=1,C3=0
      - unordered: C0=1,C2=1,C3=1
    So for `a < b` ⟺ `b > a` ⟺ masked==0. For `a > b` ⟺ masked value == 0x2000 (b<a). For `a == b` ⟺ 0x4000. `a != b` ⟺ not 0x4000 (includes unordered). Etc.
    
    So generate: `FCOM` (compares ST0 with ST(1) and pops one? No: FCOM compares and pops ST(0)? Actually FCOM pops the x87 stack (it's like FCOMPP for one pop). `FCOM` = compare ST(0) with ST(1), then pop once (disposal). `FCOMPP` pops twice. So after `FCOM`, ST0 becomes what was ST(1) = a. Then `FNSTSW AX`, test flags → set ZF/etc., then we need to pop the remaining a: `FSTP`? We can do `FNSTSW AX; ...; FSTP %st(0)`? But popping changes flags? `FSTP` doesn't affect EFLAGS (x87 ops don't touch EFLAGS except via FNSTSW/FSTSW instructions). Wait — x87 instructions do NOT modify EFLAGS; only FSTSW/FNSTSW transfers the x87 condition codes to EFLAGS via SAHF... no: `FNSTSW mem/ax` stores the *x87 status word* (which contains C0-C3 in bits 8,10,14,13) into memory — it doesn't set EFLAGS. So we then test the stored value with `CMPL $imm, mem` or load into a register and compare. Right, so we can't use the flags directly; we must compare the status word value.

    So sequence for a float compare producing a branch:
    ```
    FCOM                ; pops b, leaving a in ST0 ; sets x87 C0,C2,C3
    FNSTSW %ax
    MOVW %ax, %dx       ; or use a memory temp
    ANDW $0x4500, %dx
    CMPL $0x4000, %dx   ; sets EFLAGS based on comparison
    <JCC>
    FSTP %st(0)? or FSTP to pop a
    ```
    Hmm, after FNSTSW and testing, we still need to pop a off the FPU stack. We can `FSTP` it (or `FNSTSW`... no). But popping before testing flags is fine: order: `FCOM; FNSTSW %ax; ANDW...; then FSTP %st(0)`? Wait `FSTP %st(0)` — the operand form: `FSTP` with no operand pops ST0 into... Actually `FSTP` (0xDD /7) stores ST(0) and pops. In AT&T: `fstp %st(0)`. Hmm, `fstp` with register operand `%st` means store ST0 and pop. Let's use `FSTPL` to a memory temp or just `fstp %st(0)`. Hmm, AT&T syntax for FSTP with implicit operand... In GNU as, `fstp %st(0)` assembles to 0xDD 0xC1? Let me avoid ambiguity: use a memory temp: `FSTPL %st(0), tmpbuf` — hmm that's `fstp dword ptr [tmp]` in AT&T = `fstpl tmpbuf`. That works and pops. Or use `FSTPS`? Let's use `FSTPL memtemp` where memtemp is a 4-byte .lcomm buffer. Actually simpler: use `FSTP` with a memory destination we already have (e.g., the destination of an assignment) — but in condition context we just discard. So: allocate a hidden `.lcomm` scratch buffer for float temps. 

    This is getting deep. Let me simplify the x86 float handling by keeping **floats entirely in memory** (stack frame slots) and using memory-operand x87 instructions:
    - `a + b`: `FLDQ a` ... hmm `fldll a` (load long long?) For a 32-bit float in memory: `FLDPL a`? In AT&T, `flds a` loads a 32-bit float (single). `fldl a` loads 64-bit double. Then `FADDL b`? AT&T `faddl b` would be "fadd long" = add 64-bit? Hmm, the AT&T naming: `flds` = float single (32-bit), `fldl` = double (64-bit) — confusing because in AT&T the size suffix means the memory operand size. For x87 instructions, GNU as uses `flds`, `fldl`, `faddl`, `fmull`, etc. where the suffix denotes the operand size. So: `flds floatmem` loads 32-bit; `faddl mem` adds a 32-bit memory operand? Ugh, ambiguity between "faddl = add double" vs "operand size long". In AT&T syntax, `faddl %st(1), %st` etc. The suffix on x87 mem instructions in GNU as denotes the size of the *memory operand*: `faddl` → memory operand is 32-bit ("long")? Let me recall real output from gcc -S for `float a,b; c=a+b;`:
      ```
      flds -8(%ebp)
      faddl -4(%ebp)
      fstpl ...
      ```
      Hmm. Actually gcc emits for float add: `flds` then `faddl`? I believe for float ops gcc emits `flds a; faddl b`? Hmm no. I recall for double: `fldl a; faddl b`? 

      Let me avoid GNU as suffix ambiguity by using `.intel`? Or by using explicit byte forms via macros? Alternative: use Intel syntax with `.intel` directive in the generated file — GNU as supports `.intel`. Then I can write `fld dword ptr [..]`, `fadd dword ptr [..]`. That's clearer. Hmm, but mixing `.intel` with GNU as is fine (`.intel` is supported).
      
      Alternatively emit with explicit mnemonic+operand and let the assembler figure it out — risky.

    Decision: **Generate Intel syntax (MASM-like) for x86**, using `.386`, `.model flat,c`, `.code`, `.data` — NASM/Yasm-ish? No, let's use GNU as with `.intel` so it assembles with `as`. Hmm, but then the file has `.intel` which many people find odd; also MASM syntax differs (no `$` immediate prefix, uses `[ebp-4]`).

    Alternative decision: generate **AT&T syntax for GNU as** and be careful with x87 mnemonic suffixes. I'll use these forms which I'm confident about:
    - Load single: `flds addr` (32-bit float) — GNU as accepts `flds` for a 32-bit memory operand? In AT&T, `flds` is the standard mnemonic for loading a 32-bit float: yes, `flds` is documented in gas as "load single precision". And `fldl` loads double precision. I'm fairly confident: gas uses `flds`/`fldl`, `faddl`... hmm for fadd, gas uses `faddl` for both? Let me think about what gas actually produces for `float` arithmetic. I recall from gcc -S output on i386 for float ops:
      ```
      movl -4(%ebp), %eax  ...
      flds -8(%ebp)
      faddl -12(%ebp)
      fstps ...
      ```
      Hmm, I genuinely recall seeing `faddl` in gcc output for float code... Actually no. For float gcc emits `flds` and `faddl`? Let me think: gas's x87 instruction table maps `fadd` with size suffix: `faddl` = add with 64-bit? In gas, for x87 memory operands, the suffix determines the operand size: `faddl` → 32-bit memory operand? Ugh.

      To dodge this entirely: **use explicit x87 register/memory operations without size suffixes by using register operands only for loads**: 
      - `fldl addr`? no.
      
      Cleanest dodge: implement float memory loads via the integer path: load the bit pattern with `movl` into a stack slot and then use `fldl` on that slot... same suffix problem.

      OK, alternative dodge: emit float code using **memory-operand x87 with the size suffix that gas definitely supports**: I'm confident about `flds`? no that's 387.
      
      Let me look at this from a different angle: I'll emit AT&T with explicit `.att_syntax` and use these mnemonics which I'm confident gas accepts because they appear in real gcc output:
      - `flds` (load single), `fldl` (load double)
      - `faddl`, `fmull`, `fsubl`, `fdivl`? For a float add of two memory floats, gcc emits:
        ```
        flds -4(%ebp)
        faddl -8(%ebp)   ??? 
        ```
        Hmm. I have decent memory that gcc emits `faddl` for float operations, because `faddl` in gas means "fadd with a 32-bit (long) memory operand"? That seems backwards from the "l = long double/double" intuition.

      Hmm, actually I now recall more specifically: in gas, the x87 instructions with memory operands are size-suffixed by the *operand size*: `fadds` = 32-bit operand, `faddl` = 64-bit operand. And for `float` (32-bit) gcc emits `faddl`? No...

      Let me just avoid memory-operand x87 size ambiguity by using **register-to-register x87 ops plus explicit load/store through the FPU stack**:
      - Loading a float from memory to ST0 requires a memory operand. Unavoidable.
      
      Alternative: avoid x87 entirely for float by implementing float arithmetic in software (helper routines)? The spec says x86 supports float/double — using x87 is natural. 

      Pragmatic solution: use `.intel` syntax in the generated x86 file. In Intel syntax, size is explicit and unambiguous: `fld dword ptr [ebp-4]`, `fadd dword ptr [ebp-8]`, `fistp`, `fcom`, etc. GNU as accepts `.intel` (with `--32` or `.386`/`.code` ... hmm, `.intel` in gas requires the `.intel` directive and it does work for 32-bit; `.386` might not be a valid gas directive — in gas you'd use `.arch`? No, `.386` is an Intel-syntax-only directive? gas accepts `.386`? I don't think gas knows `.386`. gas has no `.386`; it has `.code16/.code32/.code64`. So a file using `.386` won't assemble with gas but will with NASM/Yasm/FASM/MASM.

      Hmm. Let me decide the x86 output target more loosely: "x86 assembly" — I'll emit AT&T syntax targeting GNU as (32-bit, `.text`, `.globl`, `.section .note.GNU-stack,"",@progbits`) since that's the most likely to actually assemble on Linux. And for x87 memory operands, I'll use the suffix convention that matches gas: I'll research my memory once more.

      Known gas behavior: gas's x87 opcodes with a memory operand use size suffixes to select 32-bit vs 64-bit memory operands. The suffix follows AT&T size convention: `b` (1), `w` (2), `l` (4). There's no `q`/`x` for x87 80-bit in gas? There is `fildq`? Hmm.
      
      Evidence: For `double` arithmetic, gcc -S emits e.g.:
      ```
      fldl -8(%ebp)
      faddl -16(%ebp)   ??? 
      ```
      Hmm, no. Let me recall actual gcc output for `double a, b; a = a + b;`:
      ```
      fldl -8(%ebp)
      faddl -16(%ebp)
      fstpl -24(%ebp)  (or fstp)
      ```
      Hmm, I'm now fairly convinced that gas/gnu-as uses `faddl` for adding a 64-bit... no wait. Ugh.

      New approach to eliminate the risk: **Emit x87 memory operands without size suffixes but with an explicit operand form that forces the assembler to infer**: `fadd -4(%ebp)` — gas would need to pick a default size; for x87 memory operands without a suffix, gas might error "operand size mismatch" or default to 32-bit. Risky.

      Final approach: use **`.intel` syntax** for x86 output but write it so it also works with gas: gas does support `.intel` (it's a documented gas directive: ".intel — select Intel syntax"? Hmm, actually I'm not 100% sure gas supports `.intel`. I believe GNU as *does* support `.intel` and `.syntax att`/`.syntax intel`. Yes! gas supports `.syntax intel` / `.intel`. I'm fairly confident: GNU as supports `.syntax unified|att|intel`. So I can write `.syntax intel` at the top? But then directives like `.text`, `.globl` still work in Intel mode? `.globl` in Intel syntax mode... gas's Intel mode affects only operand formatting, not directive names, I think. Hmm, risky too.

      DECISION: Emit AT&T syntax (guaranteed for GNU as) and for x87 memory operands use the AT&T size suffixes `s` for 32-bit float and `l` for 64-bit double — hmm, is `flds`/`fldl` right? For FLD, gas definitely accepts `flds` and `fldl` (I've seen `flds` in gcc output for float loads: yes, gcc emits `flds -4(%ebp)` for loading a float — I'm confident about `flds` for float). For binary ops, I'll emit register forms: `fadd %st(1), %st`? Hmm — wait, in AT&T gas, register-to-register x87 ops use `%st(i)` operands and no size suffix, e.g. `faddp %st,%st(1)`. That's unambiguous! 

      So the plan: 
      - Load float values into ST registers using `flds`/`fldl` with memory operands (I'm confident these work for 32-bit float; for double, `fldl`).
      - Do arithmetic with register-to-register forms: `fadd %st(1), %st`? In AT&T: `faddp %st, %st(1)`? The AT&T operand order is reversed relative to Intel. Ugh, this is where I could get it wrong.

      To fully avoid operand-order confusion for x87 register ops: use the *implicit* forms:
      - `fadd` with no operands? In gas, `fadd` alone → assembles as `fadd %st,%st(0)`? Not sure.
      - `faddp` (no operands) = ADDP ST, ST(1)? The one-operand form `faddp %st` means "faddp ST, ST(1)" in Intel order.
      
      Risk remains. 

      **Cleanest resolution**: Avoid x87 register-to-register AT&T operand ordering by using memory operands for the second operand, and get the suffix right by testing... I can't test. 

      Alternative clean resolution: implement float/double arithmetic on x86 by **emitting calls to runtime helper subroutines** (`__fadd_s`, `__fsub_s`, ...) written in assembly by the backend. Inside those helpers I still need x87 ops... same problem.

      OK. Let me take yet another approach: **generate x86 in AT&T but perform all x87 memory-operand accesses using the size suffix that gas requires, and I'll state in the docs which assembler syntax is targeted (GNU as, AT&T) and note the suffix convention.** I'll use:
      - `flds` for 32-bit float load, `fldl` for 64-bit double load — hmm, if `fldl` means "load 64-bit" then for a *float* (32-bit) value `flds` is right, and for double `fldl` is right. For binary ops, if gas follows the same convention (suffix = memory operand size in bytes-per-class: s=2? no...).

      AT&T size suffixes: b=1, w=2, l=4, and for x87 80-bit there's `xls`? gas does have `fildq`? Hmm.

      I found a memory anchor: NASM-style float ops in gas? People write `fadd qword [x]` in Intel. In AT&T gas, `faddl` is used for adding 32-bit floats? Let me recall gcc output for float code on i386 (I've seen this many times):
      ```
      _main:
        pushl %ebp
        movl %esp,%ebp
        ...
        flds -4(%ebp)
        faddl -8(%ebp)      <-- ???
        fstps ...
      ```
      Hmm, I actually think gcc emits for `float` addition:
      ```
        flds -4(%ebp)
        faddl -8(%ebp)
      ```
      No... I have a stronger memory of seeing `faddl` in output for `double` code and `fadds`? Hmm, but `fadds`/`faddl`: if suffix = operand size class (s=word=2 bytes, l=dword=4 bytes), then a 32-bit float operand would be `faddl`. And a 64-bit double operand would need `faddq`? gas does support `faddq`? For 64-bit memory operands of x87, gcc emits... I believe gcc emits for double arithmetic: `fldl` then `faddl`. Both would then be "l". That contradicts the size-class theory unless double ops use `faddq`.

      Hmm, I recall gcc emitting for double: 
      ```
        fldl -8(%ebp)
        faddl -16(%ebp)
      ```
      and for float:
      ```
        flds -4(%ebp)
        faddl -8(%ebp)   ???
      ```
      I can't resolve this from memory reliably.

      **FINAL DECISION for x86 output**: Emit x87 memory-operand instructions using **explicit `.byte`-free but size-explicit syntax**: I'll use AT&T with size suffixes as gas documents: for x87 instructions with memory operands, gas uses the suffix to select the memory operand size: `s` = 32-bit? or 16-bit? 

      Ugh. OK, alternative FINAL decision that removes all doubt: **implement float/double on x86 using the x87 FPU but access memory only through the FPU stack using `fld`/`fstp` with a size suffix I choose consistently, and document that the generated code targets GAS AT&T syntax where `flds`/`fstps` are 32-bit and `fldl`/`fstpl` are 64-bit, and for binary x87 ops use the register form `fadd %st(1), %st` style**... 

      You know what? There's a much better solution: **generate x86 code where float/double values are always kept in memory and arithmetic uses x87 with the "no-operand"/implicit forms is avoided... ** 

      Hmm, let me consider using **SSE instead**? Same suffix issues.

      Let me consider a completely different tactic: emit the float ops as **macro invocations** defined at the top of the generated file using `.macro`, so that the size selection is done once with whatever syntax the assembler supports, and I note in the docs "the generated file defines macros FLD_S/FADD_S etc.; adjust them for your assembler". That's a cop-out but pragmatic... Not great for a "write me a compiler" answer.

      PRAGMATIC CHOICE: Emit AT&T syntax with x87 memory operands written as `faddl`/`fmull` etc. — hmm.

      Let me try to settle it with logic about gas's implementation: gas's i386 opcode table (i386-opc.h / i386ini.c) uses the "AtntToper"/size attributes; for x87 instructions with memory operands, gas does enforce size suffixes and I'm quite sure it accepts `faddl` for a 4-byte (32-bit) memory operand... but also `faddq`? Actually here's a thought: I'm fairly confident that in gas you CAN write `faddl` and it assembles to the x87 "FADD m32real" instruction when the memory operand is 4 bytes? No — gas determines the encoding from the suffix; `faddl` would encode a modrm with the memory operand, and the *size* of the memory operand isn't part of the encoding (x87 memory operands are m32real/m64real/m80real determined by the instruction's implicit type, not the operand size!). Indeed, for x87, the memory operand size is implied by the *instruction*, not a suffix: `fadd m32real` (opcode 0x00 /0 with modrm reg=0) vs `fadd m64real`? Wait, the 8087 had m32/m64 distinctions; in 387+ the "m64real" is actually m32real and "m80real"... 

      Right! For x87 in 386+, `FADD m32int` etc. — the memory operand forms are: `FADD m32real`, `FADD m64real`, `FADD m80real`, `FADD m32dec/m64dec`. The instruction itself (opcode) selects which. So for `fadd` with a memory operand, the assembler must know whether it's m32real or m64real — this is where the suffix matters: gas uses `faddl` for m32real? or does it use `faddl` = "add long (64-bit)"? In Intel syntax, you'd write `fadd dword ptr [x]` for m32real and `fadd qword ptr [x]` for m64real. In AT&T gas, `faddl` = 4-byte operand = m32real, `faddq`? Hmm, AT&T for qword would be `faddq`? gas does support `q` suffix? Hmm, AT&T traditionally supports b/w/l and for 64-bit in 64-bit mode uses `q` (e.g., `movq`). So `faddq` would be m64real. Plausible.

      So under the AT&T convention (suffix = operand size: l=4 bytes, q=8 bytes): a `float` operand → `faddl`, a `double` operand → `faddq`. Hmm, but I have this nagging memory of `fldl` for double. If suffix = operand size, `fldl` = load 4 bytes = float, and `fldq` = load 8 bytes = double. That contradicts my "flds = float" memory... unless `flds` is a special "single precision" mnemonic that gas maps to the 32-bit load.

      Given the ambiguity, I'll write float loads/stores as: `flds` (float, 32-bit) / `fldt`? no.

      ENOUGH. New plan to guarantee correctness: **emit float code using explicit byte-level encoding is bad; instead, generate x86 float ops using x87 instructions with memory operands written WITHOUT size suffixes and add a comment**? gas will likely error on ambiguous.

      Hmm, what if I choose to emit x86 output in **Intel syntax** and target MASM/NASM? The user didn't specify an assembler. Many people would expect to feed the output to `as` (GNU) or `nasm`. 

      Decision: I'll emit **GNU as AT&T syntax** as the default (with `-S att`) and note that x87 memory operands use `s`/`l` suffixes meaning single/double precision — I'll use `flds`/`fldl` for loads/stores and for binary ops I'll use register forms `fadd %st(1), %st`? Ugh operand order again.

      Alternative: use binary ops with a memory operand for the second operand: `faddl mem` where the memory holds the float. Under the "suffix = operand size" reading, `faddl` = m32real which is exactly what we want for float, and `faddq` = m64real for double. And for loads: `flds`? If suffix = size, float load would be `fldl` (4 bytes) and double `fldq`. Conflict: `flds` wouldn't be valid under that reading (s = 2 bytes = 16-bit operand → invalid for x87? m16real doesn't exist in 386+).

      Hmm! But `flds` IS a real thing: in gas, `flds` assembles FLD m32real? I'm now recalling that gas has special handling: for x87, gas accepts `flds`, `fsts`, etc. Hmm.

      OK, radical simplification: **avoid memory-operand x87 size ambiguity by loading float values into ST registers using `fild`? no.** 

      What about: keep float values in memory, and for arithmetic use the pattern:
      ```
      fld mem_a        ; unambiguous? "fld -4(%ebp)" — gas needs a size for the memory operand: default? 
      ```
      gas will infer the operand size from the memory operand's symbol/section? No, for a displacement it can't.

      FINE. Let me make the call: **I will emit AT&T syntax and use `s`/`l` suffixes on x87 instructions meaning single/double precision**, matching what I'm most confident I've seen in real gcc output: `flds` for float, `fldl` for double, `faddl`/`fmull`... hmm but then what about float binary ops — gcc would emit `faddl` for float?? 

      Let me try to recall a concrete gcc -S output for float addition... I have a vague but real memory of:
      ```
      flds	-4(%ebp)
      faddl	-8(%ebp)
      fstps	...
      ```
      Hmm, that combination (`flds` + `faddl`) doesn't fit either theory cleanly (s=2bytes? l=4bytes? then flds loads 2 bytes which is wrong for float).

      Alternatively I remember:
      ```
      flds -8(%ebp)
      faddl -12(%ebp)   
      ```
      for float. If `flds` = m32real and `faddl` = m32real then the suffixes are inconsistent, which suggests my memory is faulty.

      Let me settle this differently: **use `FLD`/`FADD` with explicit operand-size in AT&T as `s` for 32-bit and `x`?** no.

      Time to make an executive decision and move on: I'll emit x86 float code with x87 instructions using **no size suffix on the mnemonic but explicit register/memory operands in a form that's valid in AT&T for gas**: specifically, I'll do all float arithmetic with **register-to-register x87 forms using the `%st(i)` operands and the reversed AT&T operand order**, i.e., to compute ST0 = a op b where a is deeper... 

      Hmm, hold on. There's an even better idea that sidesteps everything: **implement float/double arithmetic on x86 by keeping values in memory and calling a tiny set of runtime helper routines that the compiler emits once, written with x87 ops in whatever syntax — no, same problem.**

      OK FINAL: I'll generate AT&T syntax with x87 memory operands using the suffixes `s` (single) and `l` (double) — hmm, I keep going in circles.

      Let me actually reason about gas's source. In gas's `i386-opc.h`, x87 instructions are defined with operands like `FADD` using macros where the "Toper" is `AtntToper`... For x87 memory operands, gas uses the `OperandSize` from the mnemonic suffix via the standard mechanism (`AtntToper` → size). The x87 encoding table lists, for e.g. `fadd`, entries for `fadds`? Hmm. In gas, `fadd` with a memory operand: the table entry for `fadd` is `FADD` with operand types `FADD_m32real`? 

      I recall that gas *does* accept suffix-less x87 memory operands when the memory operand's size can be determined (e.g., a 4-byte label?) — no.

      Screw it. I'll write the float code using **`.intel` syntax**? No...

      Alternative FINAL: Emit x86 float ops using **x87 with the "no operand" implicit-stack forms**, which are unambiguous in any syntax:
      - `fld` needs a memory operand (ambiguous).
      
      Hmm, what if I keep float values **only in the x87 stack** and never in memory except at assignment boundaries? Assignment boundaries still need memory load/store. 

      What if float values live in **memory**, and I load/store via **integer moves + bit reinterpretation**? No.

      OK: What if I generate float loads/stores as `fldl`/`fstpl`?? 

      Let me just look at it from the "what will the reader do" perspective: They'll take the generated .s and feed it to an assembler. If the x87 suffixes are wrong, the code fails. To minimize risk, I'll write x87 memory operands in a syntax that is valid in **both** GNU as and NASM/Yasm? Not possible.

      **Decision: I'll emit AT&T syntax for x86 and use the AT&T size suffixes `s` and `l` for x87 single and double, with a clearly documented `.macro`-based indirection at the top of the generated file:**
      ```
      /* the generated file starts with: */
              .macro  FLD32 src
              flds    \src
              .endm
      ```
      Hmm, that's ugly but it isolates the risk in 6 macros that a user can tweak. Actually... you know what, this is reasonable engineering: put assembler-specific oddities behind macros. But it makes the output look odd.

      Let me reconsider the whole x86 target choice: maybe target **x86-64 System V** where float args are in `%xmm0-7` and we can use SSE instructions (`movss`, `addss`, `comiss`) whose AT&T syntax is unambiguous (`addss %xmm1, %xmm0`). SSE makes float trivial and unambiguous! `movss mem, %xmm0` — the suffix `ss` denotes single-precision SSE, unambiguous. `addss`, `mulss`, `subss`, `divss`, `comiss`, `cvtsi2ssl`, `movss`, `cvtss2sd`, etc. And `movsd` for double. There's no size ambiguity in SSE AT&T syntax: `movss`/`movsd`/`addss`/`addsd` are complete mnemonics. 

      So: target **x86-64 SysV ABI** with SSE for floats. This gives:
      - Integers: args in rdi, rsi, rdx, rcx, r8, r9; return in rax.
      - Floats: args in xmm0-xmm7; return in xmm0.
      - Locals on the stack via rbp.
      - No stack alignment concerns? SysV requires 16-byte alignment at call sites — I'll maintain that.
      - This is a clean, well-defined ABI I know well.
      
      And SSE2 gives us everything: `cvtsi2ssq`, `movss`, `cvtss2sd`, `comiss`, `seta`/`setb` etc. 
      
      For float comparisons: `comiss` sets EFLAGS → `seta`/`setbe` etc. 
      For float→int conversion: `cvttss2si` / `cvttsd2si`. For int→float: `cvtsi2ssl`. Also `cvtss2sd`/`cvtsd2ss`.
      For long (64-bit) → float: `cvtsi2ssq`.
      For float→long: `cvttsd2si` (to rax) — for float: `cvttss2si` gives 32-bit; for 64-bit result need `cvttss2si` with 64-bit operand size (REX.W) → `cvttss2si %xmm0, %rax`. In AT&T gas you'd write `cvttss2si` and the operand size comes from the register. OK.

      This is much better. Decision: **x86 target = x86-64 SysV, GNU as AT&T syntax, with SSE for float/double.**

      Now the x86-64 backend design:
      - Locals: `-8*n(%rbp)` slots (8 bytes each; floats stored as 8-byte slots holding float bits or promoted to double? Keep float in a low 32-bit part of an 8-byte slot; load/store with movss/movsd).
      - Parameters: first 6 integer-ish args in registers, rest on stack. To keep it simpler, I'll pass ALL args on the stack? That deviates from SysV but produces self-consistent code — but then it wouldn't link with C code. Better to implement SysV properly: it's not that hard. Integer args: registers rdi,rsi,rdx,rcx,r8,r9; overflow on stack. Float args: xmm0-7; overflow on stack. Note: SysV passes each argument in *either* an integer register or an SSE register depending on its class, using separate counters — so a mix consumes both counters independently. Yes.
      - Return: integer in rax (rax:rdx for 128-bit, N/A), float in xmm0.
      - Stack alignment: at function entry, rsp ≡ 8 (mod 16) after the call pushed the return address; the prologue `push rbp; mov rbp,rsp` gives rsp ≡ 0 mod 16? Let's see: at the call site, rsp must be 16-byte aligned *before* the `call` pushes → after the push, rsp ≡ 8 mod 16. In the callee after `push %rbp`, rsp ≡ 0 mod 16. Then `sub $N, %rsp` keeps N multiple of 16 → aligned. When calling, we push args (each 8 bytes) — need rsp ≡ 0 mod 16 at the `call` instruction. So compute padding.
      - Varargs: no.
      - 6502-style: fine.

      This is a solid plan. Let's also handle `long` = 64-bit on both targets, `int` = 32, `short` = 16, `char` = 8.

For the x86 backend, I'll do a simple register-based evaluation:
- `eval` returns the value in a designated "result location": for integers, `%rax` (with the value sign-extended per the type? we keep values in 64-bit registers and truncate on store — careful with 32-bit semantics: an `int` operation must wrap at 32 bits. Using 32-bit registers (`%eax`) naturally wraps. For `long` use full 64-bit. So track the type and use 32-bit ops for int arithmetic (which zero/sign-extends into rax automatically in 64-bit mode — careful: 32-bit ops zero the upper 32 bits, which is fine since we truncate on store anyway; but sign-extension matters when the value is used as a pointer/index. For `int` values used in address computation, we need sign extension: use `movslq` or `%eax`→ the value is already correct in eax as a 32-bit two's complement; using it as an address requires sign extension → emit `movslq %eax,%rax`? Hmm, or use `cltq`/`movsxd`. I'll handle: when an integer value of type int (32-bit) is used in address arithmetic or as a pointer, sign-extend to 64 bits.
- Simplify: keep all integer values in 64-bit registers, and for 32-bit-typed arithmetic emit 32-bit instructions (`addl`) that zero the top half. Then when we need the 64-bit signed value (address arithmetic, comparison as long, passing as long), emit `movslq`. For a `long`-typed value we use 64-bit instructions.
- Truncation on store: storing an int to a char slot: `movb %al, slot`.

Register allocation: For simplicity, use a "stack machine in registers" approach:
- Every expression evaluation leaves its value in `%rax` (int) / `%xmm0` (float).
- Binary op: eval left → save in `%rdx` (or push), eval right → `%rax`, then combine.
- For memory operands, use direct addressing.
- For shifts, need `%cl`.
- For division: `idivq`/`idivl` with `%rdx` for the dividend high half. Careful: `%rdx` used for saving left operand → use `%r8`/`%r9` as scratch. Let's define: left operand saved in `%r8` (or pushed to stack). Hmm, but a nested call could clobber. Since we eval the left operand and immediately store it in a scratch before evaluating the right, and evaluating the right may involve calls (which clobber all caller-saved regs), we must save the left operand somewhere call-safe: `%rbx`, `%rbp`(no), `%r12-%r15` (callee-saved). Use a shadow stack or callee-saved registers as a spill area. Simplest: **spill the left operand onto the machine stack** (`pushq %rax`) and evaluate the right, then `popq %rcx`. That's call-safe and simple. Depth of pushes is bounded by expression nesting; fine.

So integer binary op codegen:
```
eval(a) -> rax
pushq %rax          (or use a dedicated spill slot)
eval(b) -> rax
movq %rax, %rcx     ; right
popq %rax            ; left  → careful order: pop gives left in rax
<op> %rcx, %rax  etc.
```
For subtraction: `subq %rcx, %rax` → rax = left - right. Correct. For division: need `idivq` with rdx:rax = left/right → `movq %rax,%r10? ` Let's do: after we have left in rax and right in rcx: `cqto` (sign-extend rax into rdx:rq), then `idivq %rcx` → quotient in rax, remainder in rdx. For `%` we want the remainder → `movq %rdx,%rax`. Fine. For 32-bit int division: `cltd`? For 32-bit: `cltd`? The instruction is `cltd`?? It's `cdq` in AT&T (`cltd` in Intel). AT&T: `cdq` sign-extends eax into edx:eax. Then `idivl %ecx`.

OK. Also note: for `long` type on x86-64, use 64-bit ops; for `int`, 32-bit ops (auto zero-extend into rax — careful: 32-bit ops zero the upper 32 bits, which is fine since we truncate on store anyway; but sign-extension matters when the value is used as a pointer/index. For `int` values used in address computation, we need sign extension: use `movslq` or `%eax`→ the value is already correct in eax as a 32-bit two's complement; using it as an address requires sign extension → emit `movslq %eax,%rax`? Hmm, or use `cltq`/`movsxd`. I'll handle: when an integer value of type int (32-bit) is used in address arithmetic or as a pointer, sign-extend to 64 bits.

Alright. Enough design; let me now write the code. I'll write it as compactly as I can while keeping it readable. I'll include:

Files:
1. `ccm.h`
2. `main.c`
3. `lex.c`
4. `parse.c`
5. `sema.c`
6. `gen6502.c`
7. `genx86.c`
8. `Makefile`
9. `example/hello.cmm` etc.

Let me write.

```c
/* ---------- ccm.h ---------- */
#ifndef CCM_H
#define CCM_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

/* ---------- utilities ---------- */
void *xmalloc(size_t n);
void *xrealloc(void*,size_t);
char *xstrdup(const char*);
char *xasprintf(const char *fmt, ...);
void die(const char *fmt, ...);
void warn(const char *fmt, ...);
```

Types:

```c
typedef enum { TK_CHAR, TK_SHORT, TK_INT, TK_LONG, TK_FLOAT, TK_DOUBLE, TK_PTR, TK_ARRAY, TK_VOID } TKind;

typedef struct Type Type;
struct Type {
    TKind k;
    Type *base;
    long size;      /* storage size in bytes of one element/pointee; for TK_ARRAY: element size */
    long count;     /* TK_ARRAY only */
};

Type *ty_scalar(TKind k);
Type *ty_ptr(Type *e);
Type *ty_array(Type *e, long n);
const char *typename(Type *t, char *buf, size_t n);
```

Symbols & scopes:

```c
typedef struct Func Func;
typedef struct Symbol {
    struct Symbol *next;      /* scope chain */
    char *name;
    int isfunc;
    Type *type;
    int isparam;
    int index;                /* parameter index */
    long off;                 /* frame offset in bytes (locals) */
    long goff;                /* global data offset / address */
    Func *fn;
    int isglobal;
    int used;
    void *be;                 /* backend scratch */
    long long cval;           /* constant initializer for globals */
    double cdval;
    int hascinit;
    void *cinit;              /* Expr* */
} Symbol;

typedef struct Scope { struct Scope *up; Symbol *syms; } Scope;

typedef struct Param { char *name; Type *type; } Param;

typedef struct Func {
    char *name;
    Type *ret;
    Param *params; int nparams;
    struct Stmt *body;
    int defined;
    Symbol *scope;      /* locals scope (contains params too) */
    long frame;          /* bytes needed for locals */
    void *be;
    int nelems;          /* backend */
} Func;
```

AST:

```c
typedef enum {
    N_CONST, N_NAME, N_BIN, N_UN, N_ASSIGN, N_CALL, N_INDEX, N_CAST, N_COMMA, N_LOGICAL? (handled as bin), N_COND
} NKind;

typedef enum {
    O_ADD,O_SUB,O_MUL,O_DIV,O_MOD,O_SHL,O_SHR,O_BITAND,O_BITOR,O_BITXOR,
    O_EQ,O_NE,O_LT,O_GT,O_LE,O_GE,O_LAND,O_LOR
} BOp;

typedef enum { U_NEG,U_COMPL,U_LNOT,U_DEREF } UOp;

typedef struct Expr {
    NKind k;
    BOp op; UOp uop;
    Type *type;
    long long ival; double dval;
    Symbol *sym;
    Func *fn;
    struct Expr *a,*b;
    /* backend */
    long slot;   /* assigned stack slot / temp id */
    void *be;
} Expr;

typedef enum { S_BLOCK,S_IF,S_WHILE,S_DOWHILE,S_EXPR,S_RETURN,S_DECL,S_NULL } SKind;

typedef struct Stmt {
    SKind k;
    struct Stmt *a,*b,*c;   /* generic children */
    struct Expr *e;
    struct Stmt *list; int nlist;  /* for block: linked list via next */
    struct Stmt *next;
    long id;
} Stmt;
```

Simplify block: `struct Stmt **list; int n;`.

Now the lexer. Let me write it.

```c
/* token types */
typedef enum {
  TK_EOF, TK_IDENT, TK_CONST, TK_CHARCON, TK_STRCON, TK_PUNCT,
  TK_IF,TK_ELSE,TK_ELSEIF,TK_WHILE,TK_DO,TK_RETURN,TK_CHAR,TK_SHORT,TK_INT,TK_LONG,TK_FLOAT,TK_DOUBLE,TK_SIZEOF
} TokKind;
```
Simplest: one token struct with `kind`, `text`, `ival`, `dval`, `line`. Punctuators stored as text. Keywords mapped to distinct kinds.

Let me write the lexer with a static array of tokens (parse all at once into a growable array). Simple.

Strings: support string literals for global initializers? Support `char *p = "text";` → emit into .data with a label. Let's support string literals producing a pointer to a byte array in the data section. That's useful for printing. I'll support it.

Parser: standard.

Semantics: type checking with conversions. I'll implement:
- `convert(Expr *e, Type *to)` producing a new/cast node or folding.
- Assignment conversions.
- Binary usual arithmetic conversions.

Now, code generation. Let me define the backend interface minimally and just write two big files.

Given the enormous scope, I'll target these features in the backends:
- Global variables (with scalar initializers, string literals, and simple array initializers)
- Functions with parameters, locals, recursion
- Expressions: all listed operators, assignments (incl. `=`, and since compound assignment isn't supported, plain `=` only... the spec says only `=`; I'll also allow `+=` etc. as sugar? Spec says no compound assignment. Follow spec: only `=`.)
- Control flow: if/else, while, do-while, return
- Calls with argument conversion
- Pointers, arrays, subscripting, `&`, `*`
- sizeof

Let me now write out all the code. I'll do my best to keep it consistent.

Let me think about the 6502 backend in more detail since it's the trickiest.

### 6502 backend details

Memory map (default, configurable via labels):
```
ZP:
  $00-$01  E      expression stack pointer? 
```
Do I need an expression stack pointer at runtime? The expression stack depth is known at compile time for straight-line code. But the expression stack is used across calls? No: at a call, all argument expressions are evaluated and pushed onto the data stack (S) before the JSR. So the expression stack is only live within an expression. Depth tracked at compile time → absolute addressing `$0100+2k`. But careful: in a `while` loop body, the depth returns to the same value each iteration, so absolute addressing works. Yes! Use compile-time-known absolute addresses into the expression stack region. No runtime SP needed for expressions.

So ZP needs:
- `$02-$03` S (data stack pointer, 16-bit)
- `$04-$05` FP (frame pointer)
- `$06-$07` scratch 16-bit (T)
- `$08-$0F` return value / misc temps
- operand buffers: `$10-$17` OP_A (8 bytes), `$18-$1F` OP_B, `$20-$27` OP_C (result), plus ZP pointer slots `$30-$3F`.

That uses $00-$3F; leaves $40-$FF for user ZP usage. Good.

Value model: all values are stored little-endian two's complement at 1,2,4, or 8 bytes.

Operand representation in the codegen:
```c
typedef struct { int kind; long long imm; long addr; int size; int ptrzp; } Op;
/* kind: OK_IMM, OK_ABS (fixed address), OK_ZP (address in ZP pointer slot) */
```
For `OK_ZP`, `ptrzp` is the ZP address of a 16-bit pointer slot holding the byte address. To read byte i: `LDY #i; LDA (zp),Y`. To write: same with STA.

But if the same ZP pointer slot is needed for two different live values (e.g., `*p + *q`), we need distinct slots → allocate ZP pointer slots from a pool with a depth counter (allocate a new slot for each nested pointer computation). I'll allocate ZP pointer temporaries from a stack-like pool during codegen: `int zp_alloc()` / `zp_free()`.

Hmm, this is getting complicated but let's push through. Simplification: **always materialize binary operands into fixed ZP buffers**. I'll define:
- `OPX` at $10 (8 bytes) — left operand
- `OPY` at $18 (8 bytes) — right operand
- `RES` at $20 (8 bytes) — result

and helper functions to store a value into a buffer given its kind. Then all the binary op codegen works purely on the ZP buffers with fixed addresses → dead simple code:
```
; add of n bytes: buffers OPX, OPY, RES
CLC
for i in 0..n-1:
   LDA OPX+i
   ADC OPY+i
   STA RES+i
```
Beautifully simple. And the "materialize" step copies the operand into a buffer:
- From OK_IMM: emit `LDA #lo; STA OPX+i` for each byte (or precompute the whole buffer contents and emit only nonzero bytes — nice optimization: emit `LDA #b: STA OPX+i` only for bytes that differ from the current buffer content? We can't know the buffer content statically. But we can emit a full 8-byte fill for immediates: for size n, emit n `LDA #imm; STA` pairs. Fine.)
- From OK_ABS: `LDA src+i: STA OPX+i` for i in 0..n-1. But careful: if src is a global whose address is known at assembly time, we use absolute addressing — good. If src is a local accessed via FP... locals are accessed via `($04),Y` — that's a ZP-indirect addressing mode requiring Y = byte index. So materializing a local: `LDY #i; LDA ($04),Y; STA OPX+i`. Y changes per byte, fine. But if src is a local at a *fixed offset from FP* and we know the offset, we can use `LDY #off+i; LDA ($04),Y`. Fine.
- From OK_ZP (runtime pointer): `LDY #i; LDA (ptr),Y; STA OPX+i`.

So the "operand → buffer" emitter handles 3 cases with a loop over i. 

Then for the *result*: RES buffer holds the n-byte result; storing it to the destination is another "buffer → operand" emitter.

This design yields verbose but simple and correct code. Good enough. Let's also allow "fast paths" for the common case where both operands are the same size and one is a small immediate — nah, keep uniform. Actually, uniform code will be quite bloated (every add = ~6 instructions per byte + materialization). But it's *correct* and readable. I'll add one optimization: if both operands are OK_IMM, fold at compile time. And if the result is immediately consumed... skip.

Hmm, one important thing: `while` loop conditions and short-circuit operators need branches — fine.

Division and modulo on 6502 for n=2,4,8: emit a subroutine. For n=1 we can use the 8-bit division... there's no hardware divide. Implement a shift-subtract divider subroutine: `__div8`, `__div16`, `__div32`, `__div64` computing quotient and remainder. Standard algorithm: 
```
; divide OPX (n bytes, dividend) by OPY (n bytes, divisor), result quotient→RESq, remainder→RESr
; Use the classic restoring division: for each bit, shift left into remainder...
```
Implementing an n-byte shift-left-through-carry and compare subroutine in 6502 asm is doable. Let me write a generic byte-array divide subroutine:

```
__div:  ; operands in ZP: DIVIDEND (8 bytes at $40), DIVISOR (8 bytes at $48), QUOT (8 bytes at $50), REM (8 bytes at $58)
```
Hmm, but I said OPX at $10 etc. Let me just reserve a fixed set of ZP buffers for the division subroutine and have the generated code copy into them. Or make the subroutine operate directly on the operand buffers via parameters in ZP (pointer to dividend, pointer to divisor). Simpler: define the subroutine to use fixed ZP addresses: dividend at `$60`, divisor at `$68`, quotient `$70`, remainder `$78`. The generated code copies operands into those buffers using the materialize helpers (with OK_ABS targets). Then calls `JSR __div64` and copies out.

Hmm, but the materialize helpers write to a *fixed* buffer address. Let me generalize the "store an operand into a buffer at ZP address B with size n" helper. Then buffers are just addresses. Fine.

Algorithm for unsigned n-byte division (shift-subtract):
```
quot = 0; rem = 0;
for (i = n*8-1; i >= 0; i--) {
   rem = (rem << 1) | bit_i(dividend);
   if (rem >= divisor) { rem -= divisor; set bit i of quot; }
}
```
Implementing `bit_i` extraction requires a loop over bytes with masks — in 6502, testing bit i of a byte: `LDA byte; ...` use a lookup or `LSR` loop. Let's implement with an inner routine: "shift left the 8-byte rem by 1, then OR in the bit" — we can do the "shift dividend left into remainder" approach instead, which is the classic long division:

```
; rem is n bytes, quotient n bytes, dividend n bytes
; for each of (n*8) bits:
;   shift rem left by 1 (through carry), pulling in the MSB of dividend, and shift dividend left by 1
;   if rem >= divisor: rem -= divisor; set the corresponding quotient bit
```
The "shift dividend left and pull MSB into rem" requires shifting the dividend in place (destroys it, but we can copy it first). Setting the quotient bit: we need to set bit i of an n-byte number → we can compute a mask byte via a loop or use a small subroutine.

Implementation detail for "shift left by 1 of an n-byte buffer": 
```
CLC
 LDA buf
 ROL A        ; or ASL A
 STA buf
 ; for higher bytes: LDA buf+i: ROL A: STA buf+i
```
`ROL A` rotates through carry — perfect for a multi-byte shift left: `CLC; LDA buf+0: ROL A: STA buf+0: LDA buf+1: ROL A: STA buf+1: ...`. Wait, careful: `ROL A` uses the carry as bit 0 input and sets carry = bit 7 output. So `CLC; LDA b0; ROL A; STA b0` gives b0 = (b0<<1) | 0 and carry = old bit7 of b0. Then `LDA b1; ROL A; STA b1` gives (b1<<1)|carry. Yes! Works.

Then "if rem >= divisor: rem -= divisor" → compare n-byte unsigned: subtract and check carry: `SEC; for i: LDA rem+i; SBC div+i; STA rem+i` then check the final carry (carry=1 means rem >= divisor, no borrow). If carry is clear, add the divisor back. So:
```
SEC
for i: LDA rem+i; SBC div+i; STA tmp+i     ; or directly into rem
LDA #0  ; hmm, carry from the last SBC indicates borrow
BCS ok
  ; add divisor back
  CLC
  for i: LDA rem+i; ADC div+i; STA rem+i
ok:
```
Yes, that works: after the SBC chain, carry is clear iff a borrow occurred (rem < divisor). 

And "set bit i of quotient": maintain the quotient as an n-byte buffer and set bit (i mod 8) of byte (i/8). Use a small loop or a mask table in the data section: `masks: .byte $01,$02,$04,$08,$10,$20,$40,$80`. Then:
```
LDY byteIndex
 LDA masktab,Y  ; or compute via a rotate
 ORA quot+byteIndex  ; hmm need indexed access
```
Since the buffers are at fixed ZP addresses, `quot+byteIndex` isn't a fixed absolute address (byteIndex varies at runtime). Use `LDY #byteIndex` computed at runtime and indexed addressing... but ZP indexed addressing wraps within the page: `ORA $30,Y` where $30 is the buffer base and the buffer doesn't cross a page boundary — since our buffers are within $00-$FF, `$30,Y` with Y up to 7 stays within the page → no wrap problem! Great, ZP indexed addressing works fine here as long as base+Y stays in the page. So I'll place all operand buffers in ZP and use `$base,Y` addressing.

So the divide subroutine:
```
__udiv:  ; n in ZP byte __divn ; dividend at __dvi (8 bytes), divisor at __divs (8), quotient __divq, remainder __divr
   ; clear quotient and remainder
   ; bit loop from (n*8-1) down to 0
```
The bit loop: for each bit index b (from MSB to LSB):
  - shift rem left by 1 (with carry-in from the dividend's MSB) and shift the dividend left by 1 too.
  Wait, the standard approach: 
  ```
  ; For b = n*8-1 downto 0:
  ;   carry = 0
  ;   shift rem left 1, pulling in nothing (carry=0 first)  -- but we need to pull in the MSB of dividend
  ```
  Cleaner variant: 
  ```
  for b = 0 .. n*8-1:  ; process dividend bits from MSB
     ; shift (rem:dividend) left by one bit as a (n+? ) byte number where dividend is the low part
  ```
  The classic: treat `rem` (n bytes) and `dividend` (n bytes) as a single 2n-byte register pair? Actually the standard long division: 
  ```
  rem = 0
  for each bit of dividend from MSB to LSB:
      rem = (rem << 1) | bit
      if rem >= divisor: rem -= divisor; quot bit = 1
  ```
  We can implement this by keeping the dividend in a buffer and shifting it left each iteration, taking its MSB into carry, then rotating that carry into rem. So:
  ```
  ; per iteration:
  CLC
  LDA divMSB       ; dividend's top byte
  ; extract bit7 into carry: we need carry = bit7 and then shift dividend left
  ; do: LDA div_msb : ... use ROL on dividend bytes: 
  ;   first, get carry = MSB of dividend: we can do "ASL div_msb" which sets carry = bit7, but destroys the byte. Instead use a rotate chain that shifts dividend left and captures the outgoing bit into carry, then "ROR rem" style:
  ```
  Trick: To shift the 2n-byte quantity (rem:dividend)? No, that's not the algorithm.
  
  Alternative implementation: keep the *dividend* being shifted left, and shift *rem* left with carry-in = the bit that fell off the dividend. Since carry is set by `ASL`/`ROL` on the top dividend byte, and then we do `ROL rem_top`... but `ROL A` on the rem's top byte would rotate the carry in as bit 0 of rem — wait, `ROL A` shifts A left, bit0 ← carry, carry ← bit7(A). So for the rem buffer: `CLC`? No: we want carry-in = bit7 of the dividend's top byte. So:
  1. Get carry = dividend MSB: `LDA div_top: ASL A` → carry = bit7, A = shifted. But we destroyed div_top. Then `STA div_top`? That would shift the dividend left by 1 (which we want anyway) — but careful, we need the original bit in carry before shifting. Sequence: `LDA div_top: ASL A: STA div_top` — this shifts div_top left and sets carry = old bit7. Then for the lower dividend bytes: `LDA div_i: ROL A: STA div_i`. Wait but that would shift the whole dividend left by 1 each iteration, which is what we want (we consume bits from the MSB down). But careful about the order: we must extract the MSB *before* shifting. And after shifting the top byte with ASL and the rest with ROL, the dividend has been shifted left by 1 overall, and carry holds the bit that was shifted out. Then: `LDA rem_top: ROL A: STA rem_top` — but we need carry to enter rem's LSB. Hmm, but rem's carry chain must go from rem's *low* byte to rem's *high* byte. `ROL` on rem's low byte brings carry in as bit 0 and sets carry = bit7 — but we want the carry-in for rem's LSB to be the dividend bit, and the shift to propagate from low to high. So: `LDA rem_0: ROL A: STA rem_0: LDA rem_1: ROL A: STA rem_1: ...`. Wait, that's wrong direction: shifting rem left by one means bit0 ← carry_in, bit1 ← old bit0, etc. `ROL A` on rem_0: A_new = (A_old << 1) | carry, carry = old bit7. Then rem_1: `ROL` gives (A<<1)|carry_in where carry_in = old bit7 of rem_0. Correct. So the chain must go from rem_0 (lowest) to rem_{n-1} (highest) with carry propagating. Good.
  
  So per iteration:
  - Extract & shift the dividend: `LDA div_top` (i.e., div + n - 1): `ASL A: STA div_top`; then for i = n-2 down to 0: `LDA div+i: ROL A: STA div+i`. Hmm wait — careful: after shifting the top byte with ASL, the carry holds the old top bit. Then shifting the lower bytes with ROL propagates correctly. But we must be careful: the *carry* after processing all dividend bytes = old bit 7 of div_top... but we shifted div_top with ASL which sets carry = bit7 of the *original* div_top. Then processing div_{n-2} with ROL uses that carry as bit 0 — correct, and sets carry = original bit7 of div_{n-2}. Etc. So after the whole chain, carry = original bit7 of div_0 (the lowest byte's top bit), which is garbage we don't care about. But we needed carry = original bit7 of div_top when rotating it into rem — so we must rotate it into rem *immediately after* extracting it, before shifting the lower dividend bytes. Order:
  ```
  LDA div_top
  ASL A          ; carry = bit7(div_top)  [the bit we want]
  STA div_top
  ; now rotate carry into rem's LSB
  LDA rem_0
  ROL A
  STA rem_0
  LDA rem_1 ... ROL ...
  ...
  ; then shift the rest of the dividend
  LDA div_{n-2}: ROL A: STA ... down to div_0
  ```
  Hmm, but wait: shifting the dividend's lower bytes must happen too, and it's independent of rem. Fine, order doesn't matter as long as we do each byte exactly once. Actually simpler: extract the bit into a ZP flag byte instead of relying on carry ordering:
  ```
  ; get bit b of dividend into carry: use a loop shifting a copy... 
  ```
  Let's simplify by using a different approach for extracting bit b: precompute nothing; instead, do the whole thing as: each iteration, shift the dividend left by 1 (n bytes with ASL/ROL chain) capturing the outgoing bit into carry, and immediately ROL it into rem. That's what I wrote. It works. 

  Then compare rem vs divisor and subtract conditionally. Then set the quotient bit: after n*8 iterations of shifting, the quotient bits accumulate from the LSB upward: at iteration k (0-based, k=0 is the first dividend bit processed = the MSB), the quotient bit set corresponds to bit index (n*8-1-k). So we can set the quotient bit incrementally: keep the quotient buffer and OR in a mask. The mask for bit position (n*8-1-k): we can compute it by shifting: start with the top byte mask $80 and shift right... Alternatively note that the quotient bit for iteration k is bit (n*8-1-k), and we can maintain the quotient by *shifting it left* each iteration and ORing in bit 0 at the end? No — the quotient bits fill from MSB to LSB, so we could instead accumulate by shifting the quotient left at the start of each iteration and then setting bit 0 — no, that reverses the order.

  Simplest: use a mask table `__masks: .byte $80,$40,$20,$10,$08,$04,$02,$01` indexed by the bit-within-byte position (0=MSB). At iteration k, the bit-within-byte position p = (n*8-1-k) mod 8 and byte index j = (n*8-1-k)/8. Compute j and p at runtime with a counter — dividing by 8 = shifting. Let's maintain two counters: `bitpos` (0..n*8-1) descending; byte index = bitpos >> 3, bit mask = masks[bitpos & 7] where masks[0]=$01... Let me define the table as `.byte $01,$02,$04,$08,$10,$20,$40,$80` (index = bit position within byte, LSB-first). Then:
  ```
  ; set quotient bit for bitpos:
  LDA bitpos
  AND #$07
  TAX                 ; X = p
  LDA bitpos
  LSR A: LSR A: LSR A ; A = bitpos/8 = j
  TAY                 ; Y = j  -- careful: TAY after LSR? "TAY" sets Y=A. yes.
  LDA quot            ; need indexed: use $base,Y? but we need base+Y where Y is the byte index and base is the quot buffer address (fixed) → "LDA __quotbuf,Y" — but wait, ZP indexed absolute uses the address as base and Y as offset with page wrap only if base+Y crosses a page. quotbuf + j where j<n≤8, all within the page → fine.
  ORA masks,X
  STA quotbuf,Y
  ```
  Wait: `LDA __quot,Y` where __quot is an absolute ZP address — that's "absolute,Y" addressing = zero-page? If the address is in the zero page, `LDA $30,Y` assembles as `LDA $30,Y` (zero-page absolute indexed) which wraps within page 0 — since $30+7 = $37 < $100, fine. Good.
  
  And the mask table lookup `LDA masks,X` where masks is in ROM (not ZP) → absolute indexed `LDA __masks,X`. Fine.

  This subroutine is ~60 lines of assembly. Doable, emitted once.

  Also we need sign handling for signed division/modulo: compute the sign of the result, do unsigned division on absolute values, then negate the quotient/remainder as needed. Use a helper: `__absn` (negate n-byte buffer in place) and a "test sign" check. Also overflow case: INT_MIN / -1 etc. — ignore (wrap).

  Also modulo = remainder.

  Multiplication: for n=1,2 we can do a simple shift-add; for 4,8 similar. Implement `__mul8`, `__mul16`, `__mul32`, `__mul64` as shift-add routines operating on the fixed buffers. Actually a single generic `__muln` routine using the byte count from a ZP byte would be cleaner — emit it once for all sizes! The spec says "Some operations (such as multiplication) may need ad-hoc subroutines to work for each integer size: those should only be included once each on the resulting assembly program, and only when needed." So per-size subroutines are acceptable; but a single generic one is nicer. Hmm, the spec suggests per-size. I'll emit per-size specialized routines (generated by the same emitter with the size baked in) only when used. That satisfies "only once each" and "only when needed". I'll generate `__mull8`, `__mull16`, ... Actually simpler: emit one routine per size used, generated from a parameterized emitter. 

  Let me write a generic multiplication routine generator parameterized by n:
  ```
  __muln:
     ; A = OPX (n bytes), B = OPY (n bytes), result → RES (2n bytes) little-endian
     ; classic: result = 0; for i in 0..n-1: partial = 0; carry=0; for j...
  ```
  Simplest correct algorithm for unsigned n-byte multiply producing 2n bytes:
  ```
  ; res[0..2n-1] = 0
  ; for i = 0..n-1:
  ;    carry = 0
  ;    for j = 0..n-1:
  ;        t = res[i+j] + (A[i]*B[j]) + carry
  ```
  The inner multiply of two bytes requires a byte multiply subroutine. On the 6502 there's no MUL. Implement `__mulbytes`: multiply A by X (or by a byte) producing 16 bits via shift-add:
  ```
  ; in: A = multiplicand, X = multiplier? Let's do: __umul: A*B where A=multiplicand, and the multiplier passed in a fixed ZP byte; result 16-bit in ZP words.
  ```
  Easier: implement n-byte multiply as a shift-add over the whole numbers:
  ```
  ; res = 0 (2n bytes); for b = 0 .. 8n-1: if bit b of B is set: res = res + (A << b)
  ```
  That's O(8n) passes over n bytes = O(8n²) byte ops — slow but simple and correct. For n=8 that's 512 iterations of an 8-byte loop — fine for generated code correctness.

  Implementation: maintain res as 2n bytes in ZP. For each bit b of B (0..8n-1): if set, add (A << b) to res. Doing "A << b" incrementally: keep a shifted copy of A in a buffer `sh` (2n bytes) that we shift left by 1 each iteration; at iteration b, add `sh` into `res` (2n-byte add with carry chain). Then shift `sh` left by 1 for the next iteration. And "if bit b of B is set" — test by shifting B left each iteration and checking carry, or by checking the bit via a mask table.

  So:
  ```
  __mul64:
     ; clear res (16 bytes) and sh (8 bytes) = A
     ; for b in 0..63:
     ;    if bit b of B set: add sh into res
     ;    shift sh left 1
  ```
  Testing bit b of B: use the mask table approach as before with a bit counter. Or simpler: instead of testing bits of B, shift B left once per iteration and check the carry (ASL B_top sets carry = bit7). But we'd destroy B... we can copy B into a working buffer. Let's do: work buffer `bb` = copy of B; each iteration `ASL`/`ROL` chain over bb (n bytes) to shift left, then `BCS` to test the outgoing carry. Wait, careful: shifting bb left means the bit shifted out of the top byte is the *current* bit to test. Initially bb = B; the first shift-out bit is bit7 = bit 0 of B? No: shifting left by 1 moves bit0 to bit1... the bit that falls out of the top (bit 7) is bit 7 of B, which is the *most significant* bit, i.e., b = 7 for n=1. So processing order would be from the MSB down. That's fine — the algorithm processes bits in any order as long as we shift `sh` correspondingly. Hmm, no: the algorithm "for each bit b of B, if set add A<<b" requires shifting `sh` left by 1 each iteration and testing bits of B in increasing order of b. If we test in decreasing order, `sh` would need to be shifted right. Let's process bits from LSB to MSB: to test bit 0 first, we can shift B *right* each iteration and test carry (LSR sets carry = bit0). `LSR A` sets carry = bit 0 and A >>= 1. So for the n-byte buffer, shifting right with carry: for i=0..n-1: `LDA bb+i: ROR A: STA bb+i`? Hmm, we want a logical right shift of the multi-byte number: byte 0 shifted right with carry-in from... Let's define: to shift the n-byte bb right by 1 logically: for i=0: `LSR A` gives A>>1 and carry = old bit0. Then for i=1: `ROR A` gives (A>>1) | carry_in_from_i-1? `ROR A` rotates right through carry: new A = (A>>1) | (carry<<7), carry = old bit0. So for byte i>0, we want new byte i = (old byte i >> 1) | (old bit0 of byte i-1) << 7. Using `ROR A`: A_new = (A_old >>1) | (carry<<7) where carry is the previous byte's old bit 0 — but we must process bytes in increasing order (i=0 first) and the carry after processing byte i-1 is the old bit0 of byte i-1... but wait, after processing byte 0 with LSR, carry = old bit0 of byte 0. Then processing byte 1 with ROR gives (byte1>>1) | (carry<<7) = correct. Then carry = old bit0 of byte 1, used for byte 2. Correct! Great.
  
  So: `LDA bb+0: LSR A: STA bb+0: LDA bb+1: ROR A: STA bb+1: ...`. Hmm, but careful: using ROR for byte 0 as well would rotate in the previous carry from an unrelated operation; using LSR for byte 0 clears the carry-in properly. Yes.

  So the multiply routine:
  ```
  ; bb = copy of B (n bytes), sh = copy of A (2n bytes? A is n bytes; sh needs to grow to 2n)
  ; res = 0 (2n bytes)
  ; for b = 0 .. 8n-1:
  ;    if (bb & 1): res += sh
  ;    shift bb right 1
  ;    shift sh left 1
  ```
  Wait, that's not right: if we shift bb right each iteration, then bit b of the original B is tested at iteration b. Yes. And sh must equal A << b at iteration b. Starting with sh = A (b=0) and shifting left each iteration. Correct. But careful: shifting bb right destroys B — we copy first. Fine.
  
  "if bb&1: res += sh" — test `LDA bb+0: AND #$01: BNE do_add`. Then the 2n-byte add: `CLC; for i: LDA res+i: ADC sh+i: STA res+i`. 

  Total: an O(8n·n) routine, ~50 lines of asm per size. Acceptable.

  Signed multiplication: compute signs, do unsigned multiply, negate if needed. Handle result size 2n (for int*int we need the low n bytes; for long*long we need... the product of two 64-bit values is 128 bits; we only keep the low 64 → our generic routine produces 2n bytes, and we take the low n. For signed, we need to negate the full 2n then truncate. Fine.)

OK. Now let me also handle the 6502 `char`/`short` types on the 6502 platform per the spec: "For 6502 platforms, it should support only the integer types char (8 bits), short (16 bits), int (32 bits) and long (64 bits)". So no float on 6502 → error if float/double used with the 6502 target.

Let me now think about the x86 backend more concretely, then write everything.

### x86-64 backend

Frame layout: 
- `push %rbp; mov %rsp,%rbp; sub $N,%rsp` where N = frame size (rounded to 16).
- Locals at `-(off)(%rbp)`.
- Params: first 6 "integer class" params in rdi,rsi,rdx,rcx,r8,r9 (stored to frame slots at entry); first 8 float params in xmm0-7 (stored to frame slots at entry). Overflow params on the stack at `16(%rbp)`, `24(%rbp)`, ...
- At function entry, move registers to frame slots so that locals and params share a uniform addressing scheme: `off` bytes below rbp. This makes everything uniform. 

Alignment: SysV requires rsp % 16 == 0 immediately before a `call`. After `push %rbp`, rsp ≡ 0 (mod 16) if rsp was ≡ 8 at function entry (which it is, since the caller had rsp≡0 before the call). Then `sub $N` where N is a multiple of 16 keeps it aligned. For calls with stack-passed args, we must push them such that alignment is maintained: compute the number of stack args and pad. I'll compute: at the call site, we need rsp ≡ 0 mod 16 before `call`. Since rsp is already aligned (multiple of 16 after our prologue, and we don't otherwise change rsp except via push/pop which we balance), pushing k stack args (8 bytes each) makes rsp ≡ 8k mod 16; if k is odd we must also `sub $8,%rsp` (or push a dummy). I'll handle it: if k is odd, emit `subq $8,%rsp` before the pushes and `addq $8,%rsp` after. 

Register allocation for expressions: keep it simple:
- Integer expression value in `%rax`.
- Float in `%xmm0`.
- For binary ops: push `%rax` to save the left operand (stack push/pop keeps alignment concerns? pushes change rsp but they're balanced within the expression; alignment before a `call` inside the right operand's evaluation could be off by 8 if the left operand is sitting on the stack! Because if we push 1 qword, rsp becomes ≡ 8 mod 16, and then a nested call inside the right operand would be misaligned. SysV's misalignment usually works for our own code (we don't use aligned SSE stack ops... but `movaps` would break; we won't use those). Still, to be safe, when evaluating a right operand that may contain a call while the left operand is spilled on the stack, ensure alignment: only an issue if the number of spills is odd. Let's avoid the issue by spilling to a *shadow spill area* instead of the stack: maintain a compiler-managed spill area in the frame? The depth varies. Alternative: use callee-saved registers r12-r15 as a spill stack? Depth can exceed 4.

  Simplest fix: reserve spill space in the frame per expression nesting depth using fixed offsets: the compiler tracks the current spill depth; allocate a spill area of size `maxdepth*8` in the frame. Since expression depth is compile-time known per statement, we can compute the max depth for the whole function in a pre-pass and reserve that space. Then spills go to `-(spillbase - 8*d)(%rbp)` — fixed addresses, no rsp changes, no alignment issues. 

  So: pre-pass computes max expression depth (in values) per function; frame includes `maxdepth * 8` bytes for spill slots (for floats, we'd spill xmm to memory too). Use a separate spill area for floats and ints? Or one area of 8 bytes per depth level for each. Let's just reserve `2 * maxdepth * 8` bytes: ints at the low end, floats at the high end. Simpler: two counters.

  Even simpler: I'll implement the "value stack" as a compile-time-abstract stack and always keep the current value in `%rax`/`%xmm0`, spilling to fixed frame slots when needed. Let me define:
  - `evalExpr(e)`: leaves an integer value in `%rax`, float in `%xmm0`. Sets `curIsFloat`.
  - For binary ops: save left in spill slot d, eval right into rax, restore left into `%rcx` (or `%rdx`), then compute.
  
  Let me use fixed register roles: `%rax` = accumulator; `%rcx`, `%rdx`, `%r8`, `%r9` scratch; `%rbx`, `%r12-%r15` must be saved by us if used (caller-saved in SysV; we won't use them).

  Division needs `%rdx` (dividend high) and `%cl` for shifts. Careful with `%rcx` usage for shifts conflicting with the divisor in `%rcx`. I'll manage: for shifts, move the shift count into `%cl` right before the shift instruction.

Let me define the codegen for each binary op with left in L and right in R:
- `+`: 64-bit: `addq %R, %rax`; 32-bit: `addl %R_ecx, %eax`. Use the type to pick.
- For simplicity, I'll always use 64-bit registers and rely on explicit truncation when storing. But `int` arithmetic must wrap at 32 bits: if I compute `int a + int b` with 64-bit `addq`, the result's low 32 bits are correct, and storing to an int slot truncates. But comparisons of ints must be signed 32-bit comparisons — using 64-bit comparison on values whose upper 32 bits may be garbage (sign-extended or zero-extended inconsistently) would be wrong. Solution: maintain the invariant that an `int` value in `%rax` is sign-extended to 64 bits? Then 32-bit wraparound must be enforced after each op: use 32-bit ops for int arithmetic (`addl` — which also zero-extends into the upper 32 bits, breaking sign extension, but then the value is zero-extended, not sign-extended). Hmm. Invariant choice: **keep integer values in %rax as the exact value of their type, with the upper 32 bits being "don't care" for int**. Then:
  - `int` add: `addl %ecx, %eax` → result low 32 correct, upper zeroed. When we later store it, we use `movl` → fine. When we use it as an address or compare as signed 32-bit, we need to treat it as 32-bit: comparisons use `%ecx`/`%eax` (32-bit ops) → fine. Address use: sign-extend with `movslq`/`cltq`. So as long as every *use* applies the right width, the don't-care upper bits are fine. Good: use 32-bit instructions for int-typed operations and 64-bit for long-typed.
  - For `long`: use 64-bit ops.
  - For `char`/`short`: compute at int width (promotion) and truncate on store.
  So: value width is determined by the expression's type; ops use width-appropriate instructions. 

- Comparisons: produce 0/1 in `%eax` via `setcc %al` + `movzbl`. For signed: `setl`; unsigned: `setb`. Float: `comiss`/`comisd` then `seta`/`setae`... careful with unordered: for `<`, `seta` after `comiss` with operands ordered right. `comiss %xmm1, %xmm0` compares xmm0 with xmm1: sets CF/ZF/PF. For "xmm0 > xmm1" → `seta`? The flags after `comiss`: if xmm0 > xmm1 → CF=0,ZF=0; if <, CF=1; if =, ZF=1; unordered PF=1. So `a < b` with a in xmm1, b in xmm0... I'll be careful in code: emit `comiss`/`comisd` with the operands in a defined order and use the appropriate setcc:
  - Want `x < y` where x = left, y = right. Put left in xmm0, right in xmm1: `comiss %xmm1, %xmm0`? Hmm, AT&T `comiss %xmm1, %xmm0` means compare xmm0 (dest/src1) with xmm1 — AT&T order is `cmp src2, src1` where src1 is the "this". For comiss, the instruction compares xmm0 with m/xmm1: `COMISS xmm1/m64` in Intel = compare ST/xmm0 with the operand. In AT&T: `comiss %xmm1, %xmm0` = compare xmm0 with xmm1. Sets: if xmm0 > xmm1: CF=0,ZF=0; less: CF=1,ZF=0; equal: ZF=1; unordered: PF=1,ZF=1,CF=1.
  - `x < y`: put x in xmm0, y in xmm1, then `setb` (CF=1, and unordered also sets CF=1 → setb is true for unordered — which matches C? In C, NaN comparisons are false; `x < y` with NaN should be false, but `setb` would give 1. To be strict, use `setb` combined with "not unordered": `setb %al; ... jp clear`. Most real compilers use exactly `seta`/`setae` etc. and accept it, or use `comiss` + `seta` for `>`... Let me handle NaN properly with a small sequence: for `<`, emit `comiss`, then `seta`/... hmm. I'll implement: for ordered comparisons, use combinations:
    - `x < y`: `setb` then AND with "not parity"? I'll emit: `comiss; seta %al` won't work...
    Let me define: after `comiss` comparing X (in xmm0) with Y (in xmm1):
      - X<Y: CF=1, ZF=0, PF=0
      - X>Y: CF=0, ZF=0, PF=0
      - X==Y: ZF=1, CF=0, PF=0
      - unordered: PF=1 (CF=1, ZF=1)
    So:
      - `x < y` (x=X, y=Y) ⟺ CF=1 and PF=0 ⟺ `setb` AND `setnp`. Two setcc + and → 3 extra instructions. Or use the trick: `setb` gives 1 also for unordered. To keep it simple and mostly-correct, I'll implement the strict version for `<`, `>`, `<=`, `>=`, `==` using combined tests only when needed... Simpler: use `comiss`/`comisd` and for `<` use `seta` on reversed operands? Reversing operands for `x<y` → compare Y with X and use `setb`? Same unordered issue.
      
      Decision: implement float comparisons with the strict semantics using a small sequence:
      - For `<`: `comiss %xmm1,%xmm0; setb %al; setnp %cl?` — hmm, we can also use `jp` to jump over. In condition context we generate branches anyway, so I could special-case: when a float comparison is the condition of an `if`/`while`, generate the branch directly with the right condition code plus an unordered check. That complicates the design (condition context vs value context).
      
      Pragmatic: implement float comparison in value context as: `comiss; set<cc> %al; movzbl` and accept that NaN yields implementation-defined results for ordered comparisons (document it). Actually, let me do it slightly better with minimal cost: for the four ordered comparisons, use:
        - `==`: `sete`  (NaN → false ✓)
        - `!=`: `setne` (NaN → true ✓)
        - `<` : use `seta` with swapped operands? `x < y` ⟺ `y > x`. If I emit the compare as `comiss` with X in xmm0 and Y in xmm1, then "X>Y" is `seta`... For `x < y` I can swap the operands: `comiss %xmm0, %xmm1`? Getting confusing. 
        Let me just do: for `<`, emit `comiss` (X=xmm0 vs Y=xmm1) then `setb` → correct for non-NaN; NaN gives 1 (CF=1). Document: "comparisons involving NaN follow the 8087-style unordered behaviour (CF=1)". Or add `jp` handling only in condition context. I'll implement the value-context version with `setb`/`setbe`/`seta`/`setae` and note the NaN caveat. Good enough, and I'll mention it.

  OK. Enough. Let me write the code now, for real. I'll try to keep each file focused and not too long.

Let me think about what statements/expressions I'll fully support and write the code.

One more consideration: **the driver and CLI**:
```
ccm [options] file.cmm...
  -t 6502        target 6502 (native 6502 assembly)
  -t x86          target x86-64 (GNU as, AT&T)
  -t both         generate both (from multiple files? ) 
  -o file          
  -S              emit assembly (default)
  -D name          define? no preprocessor
  -O0/-O1 ...
```
Spec: "takes one or multiple C-- source and builds either 6502 and/or x86 assembly code for them (selected through flags)". So multiple source files → compile each and concatenate? Or link? Without a linker we can emit one assembly file per source, or combine. I'll compile each source to its own .s file, and if multiple targets, produce `name.6502.s` and `name.x86.s`. Also support a combined "unit" mode? Keep: one output per (source, target). Also `-o` to set an output name/template. And multiple sources with the same target: emit separate .s files (the user's assembler/linker combines). Also I should support linking multiple sources into one .s? Let's keep separate files; that's the sane approach.

Let me write the option parsing: `ccm [-t6502] [-tx86] [-o dir] [-S] file...`.

Now writing the code. I'll write it out fully.

Let me be careful about length. I'll write reasonably complete code but must keep it manageable. Let me estimate: ccm.h ~120 lines, util.c ~80, lex.c ~200, parse.c ~450, sema.c ~450, gen6502.c ~700, genx86.c ~700, main.c ~120. Total ~2800 lines. That's a lot but let's go. I'll compress where possible.

Actually, to keep the response feasible, I'll merge some files: `ccm.h`, `front.c` (lex+parse+sema), `gen6502.c`, `genx86.c`, `main.c`, `Makefile`, plus an example. Maybe 5 files. Hmm, merging lex+parse+sema into one file makes it huge but fewer files. I'll do: `ccm.h`, `cc.c` (util+lexer+parser+sema), `g6502.c`, `gx86.c`, `main.c`, `Makefile`, `example`. That's 7 files. Let me go with slightly more separation for readability: `ccm.h`, `util.c`, `lexer.c`, `parser.c`, `sema.c`, `g6502.c`, `gx86.c`, `main.c`.

Hmm. I'll consolidate into: `ccm.h`, `cc.c` (util+lexer+parser), `sema.c`, `g6502.c`, `gx86.c`, `main.c`. 6 files + Makefile + example. Good.

Now, writing.

#### ccm.h

```c
#ifndef CCM_H
#define CCM_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

/* ---------------- diagnostics ---------------- */
extern const char *g_srcname;
extern int g_errors, g_warnings;
void fatal(const char *fmt, ...);
void errorx(const char *fmt, ...);
void warningx(const char *fmt, ...);
void *xmalloc(size_t);
char *xstrdup(const char *);
char *xfmt(const char *fmt, ...);
```

Types... Let me write it all out now in the answer. I'll write the final code carefully.

Let me draft the parser grammar:

```
program      := (decl | funcdef)* EOF
decl         := typespec declarator (',' declarator)* ';'
typespec    := ('char'|'short'|'int'|'long') {'*'}   |  ('float'|'double') {'*'}
declarator   := IDENT direct-decl
direct-decl  := ('*' )* IDENT [ '[' const ']' ]     (also allow '*' before IDENT with array after? keep simple: '*'* IDENT [ '[' n ']' ])
funcdef      := typespec IDENT '(' paramlist ')' compound-stmt
paramlist    := void | typespec declarator (',' ...)?   (unnamed params allowed)
```

Note: `int *p` vs `int* p` — the spec's example style is `C--` which uses `int *p`. Since our parser is permissive (types and declarators are just token sequences), we can treat the declaration as: parse a sequence of type keywords and `*`s, then the declarator. Simplest approach: parse "type spec tokens" = zero or more of {char,short,int,long,float,double,*} then a name, then handle `[N]` and further `*`? Let's implement a straightforward approach:

```
parse_decl_spec(): collects base type kind and pointer depth; tokens consumed: type keywords in any order (we accept "int long"? no, error on multiple base keywords), then '*'*.
Then parse declarators separated by ','; each declarator: '*'* IDENT then ('[' expr ']' | '(' params ')' for function-pointer — unsupported).
```
Also allow function definitions where the declarator is followed by a parameter list. So the declarator parse needs to know whether a `(` follows to decide function-decl. I'll parse: after the decl-spec and optional `*`s, if the next token is an identifier, then if the token after is `(`, it's a function declarator (parse the param list, and if a `{` follows → definition, else prototype). Otherwise it's a variable declarator; then handle `[`/`]` and trailing `*`s (allow `int *p[4]`? that means array of pointers — order matters. Keep it simple: allow `*` only before the identifier, and `[N]` after. Also allow pointer-to-array etc. minimally.)

Expression parsing with precedence (lowest to highest):
```
assignment: cond_expr ['=' assignment]      (only '='; spec says no compound)
   Actually make it: logic_or
cond_expr: logic_or ['?' : ]  -- no '?' in the spec; skip ternary? The spec doesn't mention ?: . Skip.
logic_or: logic_and (|| logic_and)*
logic_and: bitor (&& bitor)*
bitor: bitxor (| bitxor)*
bitxor: bitand (^ bitand)*
bitand: equality ( & equality)*     -- note: unary '&' for address-of vs binary '&' — handled in unary parsing
equality: relational ((==|!=) relational)*
relational: shift ((<|>|<=|>=) shift)*
shift: additive (<<|>> additive)*
additive: multiplicative ((+|-) multiplicative)*
multiplicative: unary ((*|/|%) unary)*
unary: ('!'|'~'|'-'|'+'|'*'|'&'|'sizeof') unary | postfix
postfix: primary ( '[' expr ']' )*
primary: IDENT | const | '(' expr ')' | string literal
```
Note `&` as unary address-of vs binary bitwise-and: since binary `&` appears at a lower precedence level than unary, and in `a & *b` the parser sees a binary op after a complete operand — the standard precedence-climbing handles it: in `parse_unary`, if the token is `&` it's address-of; in `parse_bitand` loop, `&` is binary. Since `parse_unary` is only called at the start of an operand, and after parsing an operand we check for a binary operator, there's no ambiguity. 

Statement parsing:
```
stmt := '{' stmt* '}'
      | 'if' '(' expr ')' stmt ['elseif' '(' expr ')' stmt]* ['else' stmt]
      | 'while' '(' expr ')' stmt
      | 'do' stmt 'while' '(' expr ')' ';'
      | 'return' [';'] expr ';'
      | decl ';'
      | expr ';'
      | ';'
```
Note the spec mentions `elseif` chunks — so the language uses `elseif` as a keyword! Nice, I'll support `elseif`.

Now semantics. Let me write the key functions:

```c
Type *resolve_decl(TKind base, int nptr, Expr *dim)  /* build type from decl-spec */
```

Expression type checking:
- `N_CONST` with int/float value.
- `N_NAME` → symbol's type; array → decay to pointer (unless in sizeof/& context).
- `N_INDEX`: `a[i]` → `*(a + i*scale)` where scale = element size; per our byte-based pointer rule, we insert the scale explicitly.
- `N_BIN`: 
  - pointer + int / int + pointer → pointer (byte-based: no scale)
  - pointer - int → pointer; pointer - pointer → long (byte difference)
  - int ops → integer promotions & usual conversions
  - float ops
  - shifts: promote to int, result type = promoted left type
  - logical: result int
- `N_ASSIGN`: convert RHS to LHS type.
- `N_CALL`: check arg count/types, convert each arg.
- `N_UN`: `-`, `~`, `!`, `*`, `&`.
- Array decay helper: `decay(Expr*)`.

Now, code generation. Let me define the backend interface minimally:

```c
typedef struct Backend {
    const char *name;
    void (*emit_prologue)(void);      /* file header, memory map, ZP map */
    void (*emit_function)(Func *f);
    void (*emit_footer)(void);         /* runtime helpers, data */
    int  allow_float;
    long char_size, short_size, int_size, long_size;
} Backend;
```
I'll just use two separate modules with a common `void gen_target_xxx(void)` entry, plus a global `Target` struct describing sizes/limits.

To avoid excessive duplication, I'll define in the header a generic "code emission" callback style: each backend registers functions. Let me define:

```c
typedef struct Target {
   const char *id;
   int floats;
   long sz_char, sz_short, sz_int, sz_long;
   void (*begin)(void);
   void (*func)(Func*);
   void (*end)(void);
} Target;
extern const Target tgt_6502, tgt_x86;
```

And main loops over sources × targets.

Let me write the 6502 backend now in detail, since it's the most intricate.

**6502 generated file structure**:
```
        .segment "ZERO_PAGE"? 
```
Which 6502 assembler syntax? ca65 (`.segment`, label:), or generic (`.byte`, label = ...). I'll target a generic syntax that assembles with both ca65 and `as6502`? Hmm. Let me pick **ca65-style** (common for 6502 dev: cc65, acme, etc.) — but cc65's ca65 syntax differs from `as6502`. To be safe I'll use a "common denominator": 
```
        .org $0000     ; hmm
label:  ...            ; label with colon works in ca65 and as6502? as6502 uses "label:" too? 
```
I'll use the widely-supported form: labels ending with `:`, directives `.byte`, `.word`, `.res`, and address expressions with `$`? ca65 uses `<`/`>` for hi/lo bytes and `label` addressing; as6502 uses `>label`/`<label` too. I'll emit `lda >label` / `lda <label` style? That works in ca65 and as6502 (both support `<` and `>`). Hmm, as6502 (the one by Webdew) uses `>` and `<` for high/low bytes. ca65 uses `<` and `>` as well. Good, I'll use `<label` and `>label`.

I'll target ca65 primarily and mention it. Let me use these conventions:
- `.segment "CODE"`? For simplicity emit no segments and just use `.org`? Emitted code should be position-independent-ish so the user can place it. I'll emit labels and let the user's linker script place things. I'll use ca65 directives: `.proc`/`.endproc`? Keep it minimal: labels with `:`, `.byte`, `.word`, `.res`, `.macro`? Avoid macros.

I'll write the output assuming ca65 syntax with these notes in the docs, and keep the instruction mnemonics standard.

Now the 6502 code generation specifics.

ZP map:
```
ZP_E      = $00   ; (not used? keep for expression stack pointer if needed) 
ZP_S      = $02   ; data stack pointer (16-bit)
ZP_FP     = $04   ; frame pointer (16-bit)
ZP_T      = $06   ; scratch 16-bit
ZP_T2     = $08   ; scratch 16-bit
ZP_RV     = $0A?  ; return value area (8 bytes) — let's place at $10
ZP_OPX    = $18   ; 8-byte operand buffer
ZP_OPY    = $20
ZP_RES    = $28
ZP_PTR    = $30..$3F  ; 8 pointer slots (16 bytes) for runtime pointers
ZP_SCRATCH= $40..$FF user/temp
```
Let me define named constants in the generated file as labels? Better: define them as assembler constants:
```
E      = $00
S      = $02
FP     = $04
...
```
ca65 supports `X = value`. as6502 supports `X = value` too? Probably. I'll emit `S = $02` style definitions and reference them in the code as `lda S` — hmm, `LDA S` where S is an assembler constant = absolute addressing. Fine.

But careful: using ZP symbolic addresses in indexed addressing like `lda OPX,Y`? That would be zero-page indexed if OPX < 256. Yes.

Expression stack: I'll use a region at `$0200`? But that may collide with the user's stack. Let me make the memory map explicit and documented, with labels the user can adjust:
```
        ; --- memory map (adjust to taste) ---
ZP_BASE   = $00
EXPRBASE  = $0100     ; expression evaluation stack (grows up)
DSTACKTOP = $0400     ; data stack top (grows down)
```
Hmm, but if I let the user change EXPRBASE, the generated absolute addressing still works since it's symbolic. 

Actually hold on: is it safe to use absolute addressing for the expression stack while the data stack grows down from DSTACKTOP? They're separate regions, fine.

Frame pointer addressing: locals at `FP + off`. To access: `ldy #off; lda (FP),Y`. That's `LDY #imm` (2 bytes) + `LDA ($02),Y` (2 bytes) = 4 bytes per access, 6-7 cycles. Alternatively keep FP in a ZP word and use `lda (ZP_FP),Y`.

Hmm, here's a nicer trick: since locals are at fixed offsets from FP, and FP is in ZP, we could instead **compute each local's absolute address at runtime into a ZP pointer** — no, worse.

Alternatively: use the zero page for the *current frame* by copying... no.

Alternative that gives absolute addressing for locals: keep a per-function static frame in a fixed RAM area, and only use the stack for args (breaking recursion for non-leaf functions but supporting recursion for leaf functions? no...). 

I'll go with `($04),Y` addressing. It's fine.

Wait — actually there's a subtlety: `LDY #off` where off can be 0..255. If a frame exceeds 256 bytes we must handle it; I'll emit an error "frame too large for the 6502 backend" if > 250.

Accessing a local: 
- Read byte i: `ldy #off+i` then `lda (FP),Y` — but we could keep Y set across multiple accesses to the same base. I'll emit `ldy #off` once per statement/expression when convenient... simpler: emit `ldy #off_i` before each access group. Fine.

Hmm, one concern: `lda (FP),Y` requires FP to point at the frame base. And Y is the byte offset within the frame. Good.

Now: does `($04),Y` addressing mode exist? Yes: zero-page indirect indexed, `LDA ($00),Y` etc. It reads the 16-bit pointer from ZP $04-$05 (for the base address `$04`), adds Y (8-bit) to the low byte, and uses the high byte from $05 — no page wrap. 

But careful: `lda ($04),Y` — the assembler needs the zero-page address; if FP is a symbolic constant = $04, then `lda (FP),Y` assembles as zero-page indirect indexed. Yes if FP < 256.

Now for globals: absolute addressing `lda myvar` (3 bytes) or via a pointer.

For pointer dereference `*p`: p is an expression yielding a 16-bit address. We need it in a ZP pointer slot to use `($ptr),Y`. So: evaluate `p` into the RES buffer? Then copy RES (2 bytes) into a ZP pointer slot (`lda RES: sta ptr; lda RES+1: sta ptr+1`), then `ldy #0; lda (ptr),Y`. Hmm, but the pointer value itself is an expression that could be arbitrary; we evaluate it into RES and then move to a pointer slot. Alternatively, evaluate pointer-valued expressions directly into a ZP pointer slot. Let's define the evaluator to always produce the value in the RES buffer (8 bytes at fixed ZP addresses) — no wait, the expression stack idea: I said the expression stack gives compile-time-known absolute addresses. Two options:
(a) Value in RES buffer (fixed ZP addresses) — but then nested expressions need a stack; we'd have RES per depth: `RESBUF(depth)` = 8 bytes each. With max depth ~8, that's 64 bytes of ZP. Acceptable! And then everything uses ZP absolute addressing (fast: `lda $20`). 
(b) Expression stack in RAM at $0100+ with absolute addressing (3-byte instructions but plenty of RAM).

Option (a) is nicer for code size/cycles and keeps everything in ZP (fast addressing modes: absolute ZP = 2 bytes, 3 cycles). Let's do (a): allocate 8-byte value buffers in ZP per expression nesting level, computed at compile time. ZP usage: depth 8 × 8 bytes = 64 bytes + operand buffers + pointers. Let's plan the ZP map:

```
$00-$01 : S       data stack pointer
$02-$03 : FP      frame pointer
$04-$05 : T       scratch
$06-$07 : T2      scratch
$08-$0F : (free)
$10-$6F : expression value stack (8 levels × 8 bytes)
$70-$77 : operand buffer A (for binary ops)
$78-$7F : operand buffer B
$80-$87 : result of division/modulo helpers? 
$88-$9F : pointer temporaries (8 × 2 bytes)
$A0-$FF : free
```
That works. Values in ZP mean absolute-ZP addressing (`lda $10` = 2 bytes, 3 cycles) — good code.

But hold on: if values live in ZP, then storing a value to a local means `sta (FP),Y` — good. And loading a local: `ldy #off; lda (FP),Y`. 

Let me now define the evaluator's contract:
- `eval(e)` produces the value in ZP buffer `vbase(depth)` where depth is the compile-time current depth. Actually simpler: `eval(e)` produces the value in the buffer at the current depth index; the caller then pops (depth--) after use.
- For binary ops: eval LHS at depth d → buffer d; eval RHS at depth d (after saving LHS?) Hmm, if LHS is in buffer d and we eval RHS which uses buffer d+1, ..., then combine buffer d and the RHS result into... we can combine into buffer d (in place) or a dedicated buffer. Let's say: binary op combines `vbuf(d)` (LHS) and `vbuf(d+1)` (RHS) → result written into `vbuf(d)`; then depth becomes d+1. Good.

But there's a catch: evaluating the RHS may involve a function call, which will clobber the ZP buffers used by the callee (same addresses!). So the LHS must be saved across the call. Options: push the LHS onto the data stack (memory) before evaluating the RHS. That's the safe approach: for a binary op where the RHS may contain a call, spill the LHS to the data stack. Determining "may contain a call" is easy (precompute a flag per Expr). I'll implement: `expr_may_call(e)`.

Alternatively: always spill the LHS to the machine stack for binary ops. Simple and safe. Slight cost. Let's do it only when needed (when the RHS contains a call).

Hmm, also: assignment `x = expr` where expr contains a call — the LHS address computation must survive. If the LHS is a local, the address is FP+off (no registers needed) — fine. If the LHS is `*p` where p is a global pointer, we re-evaluate p after? To be safe: evaluate the address expression *before* the RHS if it doesn't depend on side effects... but if the RHS modifies the pointer, C semantics say it's unspecified anyway. I'll evaluate the address before the RHS when safe (no call in RHS or no call in address expr), else after. Simplest: evaluate the address expr first, store the pointer in a ZP pointer slot... but the callee clobbers ZP pointer slots! Ugh. Store the address on the data stack then. 

Simplification: I'll compute the destination address into a ZP pointer slot, and if the RHS contains a call, spill the pointer to the stack and restore after. Let me implement a tiny "spill" mechanism: `int spill_push(void *val)` → pushes 8 bytes onto the data stack (via the S pointer adjustment, emit code), returns a descriptor; `spill_restore(desc)`. Since the data stack pointer S is in ZP and adjusted by emitted code, pushing/popping at runtime is just emitted instructions:
```
; push 8 bytes from RES/vbuf to stack:
lda S: sec: sbc #8: sta S     ; hmm, need to decrement then store
; actually: S -= 8; then store the 8 bytes at (S)
; store byte i: tay; sta (S),Y   -- "sta (S),Y"? S is a ZP constant, so "sta (S),Y" assembles as zero-page-indirect indexed with the pointer at S/S+1. Yes!
```
So `sta (S),Y` with Y=i stores byte i. And `lda (S),Y` loads. That's a clean way to access the top of the data stack. 

So spill/unspill is easy. And I can use the same mechanism for calling conventions (args pushed on the data stack).

Let me reconsider the whole calling convention with this in mind:

**Calling convention (6502)**:
- Caller evaluates each argument left-to-right, pushing each onto the data stack (S decrements by the arg's size). So arg0 ends up at the highest address? If we push arg0 first, then arg1 below it: S decreases, so arg0 is at a higher address than arg1. Then the callee sees params at FP-relative offsets... Let's define: after the caller pushes all args (arg0 first), the layout in memory (ascending addresses) is: [arg_{n-1}] ... [arg1][arg0]. Then the callee's prologue does S -= frameSize (locals) and FP = S. Then arg_i is at address S_old + offset_i where S_old = FP + frameSize... Let me compute: let the caller's S before pushing args be `S0`. After pushing arg0: S = S0 - sz0, arg0 at [S0-sz0, S0). After arg1: S = S0-sz0-sz1, arg1 at [S0-sz0-sz1, S0-sz0). So arg_i occupies [S0 - sum_{j<=i} sz_j, S0 - sum_{j<i} sz_j). Then the callee prologue: S -= frameBytes → FP = S. So arg_i is at FP + frameBytes + (frameBytes? no)... Let `A_i = S0 - sum_{j<=i} sz_j`. In terms of FP: FP = S0 - totalArgs - frameBytes where totalArgs = sum all sz. So S0 = FP + frameBytes + totalArgs. Then A_i = FP + frameBytes + totalArgs - sum_{j<=i} sz_j = FP + frameBytes + sum_{j>i} sz_j. So the offset of arg_i from FP is `frameBytes + sum_{j>i} sz_j` — a compile-time constant. 

  After the call returns, the caller must restore S: `S += totalArgs`. Since the callee preserved S? The callee's epilogue restores S to its entry value (which equals S0). So after the call, S = S0 again — no restore needed! Let's make the callee's epilogue restore S exactly (S_entry). Then the caller doesn't need to clean up. 

  So the epilogue sets S = S_entry. How? Save S_entry in the frame (2 bytes) and restore, or compute S = FP + frameBytes... but FP is restored from the saved copy. Let's define the prologue:
  ```
  ; save old FP and old S? We need S_entry to restore. 
  ```
  Simplest: the prologue saves the old FP into the frame at a known offset, and computes S_entry = FP_new + frameBytes... wait FP_new = S_entry - frameBytes, so S_entry = FP_new + frameBytes. But the epilogue needs FP_new; if FP is restored to the caller's value in the epilogue, we should first compute S from FP_new. Order in the epilogue:
  ```
  ; epilogue:
  lda FP: clc: adc #<frameBytes: sta S       ; S = FP + frameBytes = S_entry
  lda FP+1: adc #>frameBytes: sta S+1
  ; restore FP from frame slot
  ldy #<fpSaveOff: lda (FP),Y: sta T: iny: lda (FP),Y: sta T+1
  lda T: sta FP: lda T+1: sta FP+1
  rts
  ```
  Hmm, but wait: the epilogue also must not disturb the return value. The return value is in a ZP area (RV) — but the epilogue clobbers T; use dedicated ZP for RV that the epilogue doesn't touch. Let's put RV at a fixed ZP location `$08-$0F` and make sure nothing else uses it except the return-value protocol. Hmm, but expression evaluation buffers start at $10. OK: RV at $08-$0F (8 bytes). But careful: the expression evaluator uses ZP buffers at $10+; those are clobbered by calls anyway (that's why we spill across calls).

  Wait, there's a problem: after a call returns, the return value is in RV (ZP $08-$0F). But the caller might be in the middle of building an expression with ZP value buffers — those are fine (RV is separate). Then the caller copies RV into its destination. Good.

  So the calling convention: args pushed left-to-right on the data stack by the caller; callee allocates a frame below; epilogue restores S and FP and returns with the value in RV.

  What about a function with no return value (void)? RV undefined; fine.

  What about the return value being larger than 8 bytes? Not possible (no structs).

- **Return value**: For a function returning a value, the callee stores the value into RV (ZP $08-$0F, first `size` bytes). The caller copies RV to the destination after the call. Since RV is only 8 bytes, fine.

  But careful with recursion: RV is global; the callee writes it at the end. Fine.

  Hmm, but here's a subtlety: what if the callee's return expression involves a call to the same function? e.g. `return f(x)+1;` — the inner call clobbers RV, then we compute. Our evaluator computes the expression into ZP buffers and then stores to RV at the end. Since the outer function's `return expr` evaluates expr fully (possibly with calls that clobber RV) and only then stores to RV, it's fine.

**6502 expression evaluation**

`eval(e)` → value in ZP value-buffer at depth d (8 bytes, little-endian two's complement, sign-extended to 8 bytes for signed types; for unsigned... we don't have unsigned). Let's define: every value is stored in an 8-byte ZP buffer, sign-extended to 8 bytes according to its type. Then operations on n-byte values just use the low n bytes (the upper bytes are already sign-correct, so arithmetic on the full 8 bytes gives the same low n bytes as the n-byte operation would, as long as we handle overflow/wrap by truncating on store). For division of 8-byte values vs n-byte: using 8-byte division gives the correct quotient for values that fit — but sign extension matters for signed division: an 8-byte signed division of sign-extended operands gives the correct quotient. Yes! Since sign extension preserves the value, doing the operation at 8-byte width is equivalent, except for overflow/truncation which we handle by truncating the result to n bytes on store. 

  Wait, is that true for multiplication? `int * int` at 8-byte width gives the full 128-bit... no, at 8-byte width we compute the product mod 2^64, whose low 32 bits equal the true 32-bit product's low 32 bits. Correct.
  For division: sign-extended 64-bit division gives the mathematically correct quotient, and truncating to 32 bits gives the correct 32-bit result (unless overflow). Good.
  For shifts: `int << 3` — at 64-bit width, shifting left by 3 then truncating gives the correct 32-bit result. `int >> 3` — arithmetic shift right at 64-bit width on a sign-extended value gives the correct result. Good.
  For comparisons: comparing sign-extended 64-bit values gives the same signed comparison result as n-byte comparison. But *unsigned* comparison doesn't exist in our type system (no unsigned types), so signed comparisons at 64-bit width are fine.
  
  **This is a huge simplification**: do ALL integer arithmetic at 64-bit width on the 6502! Then we only need one set of routines: 64-bit add, sub, mul, div, mod, comparisons, shifts. The spec mentions using chained operations and the carry flag for larger operands, which we still do (4 × 16-bit limbs). And it says multiplication subroutines "for each integer size" — with the 64-bit-everywhere approach we'd only need one. Hmm, that deviates from the spec's suggestion. But the spec says "may need" — it's permissive. 

  However, doing everything at 64-bit width is wasteful for char/short ops. But correctness and simplicity win. Hmm, but the spec explicitly wants size-appropriate handling... Let me compromise: implement the operation emitters generically parameterized by size (1,2,4,8), and choose the size based on the *expression's* type (with promotion to at least `int` for arithmetic per the language rules). So `char` arithmetic promotes to int (4 bytes) per C rules. That gives sizes 4 and 8 mostly, plus 1/2 when explicitly needed (e.g., `%` on char promotes to int anyway). With C promotion rules, arithmetic types are char/short/int/long and all arithmetic promotes to at least int → so we only ever need sizes 4 and 8 for arithmetic! Except pointer arithmetic (16-bit) and shifts. 

  So the 6502 backend will naturally use 4-byte and 8-byte ops. And I'll write the generic emitter so that sizes 1,2,4,8 all work (used where needed: e.g., storing/loading char values, pointer ops at 2 bytes).

  Good. That satisfies the spec ("chained operations... to handle operations on larger operands as needed" and "subroutines... for each integer size, included once each, only when needed").

So: the value buffers are 8 bytes each; operations use `n` = the promoted size (4 or 8) — actually, for correctness of the *stored* result we only need the low n bytes; using the full 8 bytes is fine. Let me just use n = size of the result type (after promotion), capped at 8, and rely on sign extension. Hmm, but for a `long` result we need all 8 bytes. For `int` results, 4 bytes suffice but we also must sign-extend the upper 4 bytes of the buffer? Not necessarily — the buffer's upper bytes are don't-care as long as every consumer uses the right width. But mixing widths in the same buffer is error-prone. Decision: **maintain the invariant that each 8-byte buffer holds the sign-extended value of its type**; operations write only the low n bytes but the value must remain sign-extended... Writing only n bytes leaves stale upper bytes. To keep the invariant, either (a) write all 8 bytes (wasteful but simple), or (b) track the "valid width" per buffer and ensure consumers use the correct width.

  Let me go with (b): each Expr node has a type; consumers use `type->size` bytes. The buffer's upper bytes are don't-care. For ops, use n = size of the (promoted) operand type, which is ≥ 4 for arithmetic. Then a `char` value's buffer has don't-care upper bytes; when we load a char we sign-extend (load byte, then `ASL A: ...` hmm sign extension on 6502: to sign-extend a byte to 8 bytes we do: `lda b: sta v+0: ...` we only store 1 byte and leave the rest don't-care; then when we *use* the char value in an operation, we promote it to int → we must sign-extend at that point: `ldy #off: lda (FP),Y` then sign-extend byte→16-bit pairs: for a 2-byte promotion: `lda v0: ... ` Let's handle promotion by emitting: load the n bytes into the low n bytes of the buffer and then fill the upper bytes with 0 or $FF depending on the sign bit: `lda v+(n-1): ...` we need to test bit 7 and fill. Emitted code: 
  ```
  ; sign-extend buffer from n bytes to 8 bytes
  lda v+n-1
  asl a           ; carry = bit7
  ; fill bytes n..7 with carry-propagated value
  lda #0
  bcc +           ; hmm
  ```
  Simplest: 
  ```
  lda v+(n-1)
  asl a            ; sets carry = bit 7 (if we shift left, carry = old bit7)
  ; now A = 0 and carry = sign
  lda #0           
  bcc skip         ; ugh, branch
  ```
  Alternative without branches: use a trick: `lda v+n-1: asl a` → carry = sign. Then for each upper byte: `lda #0: rol a`? `ROL A` with A=0 gives A = carry (0 or 1) and sets carry = old bit7 of A = 0. So after the first `rol`, A = sign (0 or 1) and carry = 0. Then for subsequent bytes, `rol a` on A=0 gives 0... we need to keep A = sign. Instead: store sign into a ZP flag byte and then fill? Or: since we know statically that the upper bytes are don't-care, maybe we don't need to sign-extend at all if all consumers use the right width!

  Key question: does any consumer use the wrong width? Consumers:
  - Binary op: uses the promoted size of its operands — must match the buffer's valid width. If the op's operand is a char-promoted-to-int, we do the op at 4 bytes. But the buffer only has 1 valid byte; doing a 4-byte op reads 3 don't-care bytes → wrong! So promotion requires sign extension (or zero extension for unsigned).
  
  So yes, we must sign-extend on promotion. Fine, let's emit it. The sequence to sign-extend a byte value in buffer byte 0 to the full 8 bytes:
  ```
  ; assume v[0] holds the byte, upper bytes garbage
  lda v+0
  asl a          ; carry = bit7 of the byte
  ; We want v[1..7] = carry ? $FF : $00
  ; Trick: use the carry to build a mask byte by repeated ROL:
  lda #0
  rol a          ; A = carry (0/1), carry=0 now  -- loses the sign!
  ```
  Hmm. Better trick: 
  ```
  lda v+0        ; A = value
  asl a          ; carry = bit 7, A = value<<1
  ; Now use "SBC #0" chain? 
  ```
  Cleanest: 
  ```
  lda v+0
  asl a            ; carry = sign bit
  ; produce mask: 
  lda #$00
  bcc done         ; nope, need no branch...
  ```
  Branchless approach: use the carry with `ROR`/`ROL` to replicate:
  - `lda v+0: asl a` → carry = sign.
  - Then to make a mask byte of all sign bits: we can use the sequence: `lda #0: rol a` gives A = sign? No: `ROL A` where A=0: A = (0<<1)|carry = carry(0 or 1) = sign. Carry out = old bit7 of A = 0. So A = sign (0 or 1) — we lost the ability to propagate further, but we don't need to: we have A = sign ∈ {0,1}. Now we need the mask = 0 or $FF: from A ∈ {0,1}, mask = -(A) i.e., `neg`? ` lda #0: sec: sbc a`? Hmm: mask = 0 - A = -A → for A=1 → $FF (with borrow), for A=0 → 0. So: `sec: lda #0: sbc <signByte>` — but we need the sign byte in memory or an immediate. We can do it in registers: keep A = sign (0 or 1), then `eor #$FF` → A = $FE or $FF — wrong. Use: `lda #0: sec: sbc signinA`? `SBC` can't take a register operand. Store the sign byte in a ZP temp: `sta zz: sec: lda #0: sbc zz` → A = 0 - sign = 0 or $FF (with borrow set/clear, don't care). Then store A into v[1..7]:
  ```
  sta v+1: sta v+2: ... sta v+7
  ```
  That's 8 STA instructions + a few. Total ~12 instructions to sign-extend a byte. Verbose but OK. 

  Alternative cheaper approach: keep char/short values *only* in buffers where we maintain the full 8-byte sign extension at load time, using a load routine that sign-extends as it loads: e.g., loading a char local:
  ```
  ldy #off
  lda (FP),Y
  ; sign extend: 
  ```
  Same problem.

  Cheaper: instead of filling all 8 bytes, note that for the *arithmetic* we use n bytes where n = the promoted size; the upper bytes beyond n are don't-care as long as no consumer reads them. The promotion problem: a char operand in a binary op must be sign-extended to 4 bytes. If the buffer's byte 0 holds the char and bytes 1..3 are garbage, a 4-byte op is wrong. So we need bytes 1..3 correct. Sign-extension of the loaded value fixes that. But here's a trick: when *loading* a char/short value into a buffer, we can sign-extend cheaply using the "SBC #0 chain":
  ```
  ; load byte with sign extension into an n-byte buffer:
  ldy #off
  lda (FP),Y        ; A = byte
  sta v+0
  ; sign extend: 
  lda #0
  bcc ...  -- no
  ```
  Hmm, the classic 6502 sign-extension: 
  ```
  lda v+0
  asl a             ; carry = bit7
  ; then: for i=1..7: lda #0 ... can't use carry directly to fill a byte without a branch or a rotate chain
  ```
  Rotate chain idea: after `asl a` (carry=sign), do `lda #0` then... we want to fill each byte with the sign. We can do: `lda #$00` then for each byte: `rol a`? That destroys A each time. 

  What about using the carry to fill via `SBC`/`ADC` chains on the *buffer bytes*? For each upper byte i: we want v[i] = sign. If we had a register holding just the sign bit... 

  Alternative: use a **sign mask table** in ROM: `signmask: .byte $00,$00,...` no.

  Alternative: represent char values as already sign-extended by storing them sign-extended in memory? No, memory layout must be compact.

  Alternative: use a branch: `asl a; bcc +2; lda #$FF; sta v+1; ...` — a branch-based fill is shorter:
  ```
  lda v+0
  asl a            ; carry = sign
  bcc fill0
  lda #$FF
  bcs store        ; (carry still set? lda doesn't affect flags — correct, LDA doesn't modify flags)
  ...
  ```
  Actually: `asl a` sets carry = sign. Then `bcc skip` jumps if sign==0. If sign==1, fall through: `lda #$FF` (doesn't affect flags) then store to v+1..v+7? That's 7 STAs either way. Hmm, we could store the mask byte into a ZP location once and then use `lda mask: sta v+1: sta v+2...`. Still 7 STAs.

  Better idea: **don't sign-extend in memory; instead make all arithmetic operate on a known width by construction.** Since arithmetic promotes to int (4 bytes), and we do 4-byte ops, we need the operand's low 4 bytes to be the sign-extended value. What if we keep char/short *values* always sign-extended into the full 8 bytes at the point of *load*, using a load routine that's compact? The load from memory:
  ```
  ; load sign-extended n-byte value from (FP),Y into buffer v (8 bytes)
  ldy #off
  lda (FP),Y
  sta v+0
  ; sign extend v[0] into v[1..7]:
  ;   use the carry trick with a loop over ZP bytes? We can use a small subroutine __sext (in ROM) that sign-extends a buffer from n to 8 bytes, given n in a ZP byte. But that's a runtime call.
  ```
  Honestly, emitting 7 `STA` instructions is fine — it's 7 bytes and ~28 cycles, only for char/short loads that need promotion. Actually wait — do we even need to sign-extend char loads at all? Consider: a char value is loaded into buffer byte 0 (upper garbage). Then:
  - If used in arithmetic, the promoted size is 4 → we do a 4-byte op → reads garbage. BAD.
  So yes, needed.

  Alternative: make ALL integer ops operate at 8-byte width always! Then the operand's full 8 bytes must be sign-extended... same problem. Hmm, no: if all ops are 8-byte, then for a char operand we need bytes 0-7 sign-extended. Same issue.

  OK so we must sign-extend char/short values somewhere. Where's the cheapest place? Options:
  1. At load time (every load) — wasteful for stores.
  2. At use time in an operation — same count.
  3. **Never store char/short as 1/2 bytes in expression buffers; instead treat all expression values as 8-byte sign-extended and do all ops at 8 bytes.** Then loading a char from memory needs sign extension anyway.

  Fine — accept the cost. Let me write a compact sign-extension sequence. Here's a neat branchless one:

  To sign-extend byte in A to fill v[0..7]:
  ```
  lda v+0        ; or the byte is already in A
  asl a          ; carry = bit7 (sign), A = byte<<1
  ; build mask: we want a byte that is $00 or $FF
  ; trick: "adc #0" repeatedly? 
  ```
  Another classic branchless trick: 
  ```
  tax             ; X = byte
  ; mask = -(byte>>7) : 
  lda #0
  sec
  sbc ...
  ```
  Hmm.

  Simplest compact approach using a branch (2 extra bytes, fine):
  ```
  lda src          ; A = byte (from memory or immediate)
  sta v+0
  bpl zero_fill    ; branch if bit7 clear  -- BPL tests the N flag which LDA sets! 
  ```
  `LDA` sets the N and Z flags based on A. So after `LDA byte`, N = sign. So `BPL`/`BMI` works directly! 
  ```
  lda <byte>
  sta v+0
  bpl +            ; if positive, skip fill
  lda #$FF
  +sta v+1: sta v+2: sta v+3: sta v+4: sta v+5: sta v+6: sta v+7
  ```
  Hmm, the `+sta v+1` label placement: we need the fill instructions to execute in both paths but with A = 0 or $FF. So:
  ```
  lda <byte>
  sta v+0
  bpl fill
  lda #$FF
  fill:
  sta v+1
  sta v+2
  ...
  sta v+7
  ```
  That's 1 LDA + 1 STA + 1 BPL + 1 LDA(imm, conditional) + 7 STA = 12 bytes, ~35 cycles. Only emitted for char/short operands that need promotion. Acceptable. (Note: local variables in ca65 support numeric local labels `+`/`-`? ca65 supports `+` and `-` as local labels only within .macro? ca65 supports numeric local labels via `:` ... I'll just use unique named labels like `.L12`.)

  Alternatively, avoid the fill entirely by observing that for `char` and `short` we could store values sign-extended in the 8-byte buffer from the start if we make char/short *storage* also 8 bytes — but memory storage of arrays must be compact. Hmm, but for *locals* we could use 8-byte slots for char/short! Then no sign extension needed on load/store of locals. But arrays of char must be compact (memory layout matters for pointers/IO). Locals: we could pad char/short locals to 8 bytes. That's a nice optimization: char locals become 8-byte slots, so loading is just copying 8 bytes... but copying 8 bytes when only 1 is meaningful is 8 loads/stores instead of 1! Worse. Unless we load 1 byte and leave the upper don't-care... which brings back the sign-extension problem.

  OK: accept the sign-extension cost. It's fine. Actually, here's a cheaper approach for the common case of "load a char/short local and use it in an arithmetic op": fuse the sign extension into the operand-materialization step, which is exactly what I'll do — the op emitter materializes operands with the correct width and sign-extends as needed. I'll implement `materialize(op, size)` where size = the width used for the operation, and it handles sign/zero extension of the source appropriately. Good — that's the cleanest place for it.

Let me now define the 6502 operand abstraction concretely:

```c
typedef struct {
    int kind;            /* OK_IMM, OK_ABS, OK_ZP  */
    long long imm;       /* OK_IMM: sign-extended 64-bit constant */
    unsigned addr;        /* OK_ABS: absolute address (global/local base? no, locals are FP-relative) */
    unsigned zpslot;      /* OK_ZP: ZP address of a 2-byte pointer slot */
    long fpoff;           /* for locals: offset from FP */
    int size;             /* bytes of the value */
} Op;
```
Hmm, locals: address = FP + off, which is a runtime value. So a local is effectively OK_ZP-with-FP-base. Let me add `OK_FP` kind: value at `FP + fpoff`. Materializing reads with `ldy #fpoff+i: lda (FP),Y`.

So kinds: OK_IMM, OK_ABS (fixed absolute address), OK_FP (frame-relative), OK_PTR (address in a ZP pointer slot).

Materialize(dstbuf, Op, size):
- OK_IMM: for i in 0..size-1: if the byte differs... we can't know the buffer content, so emit `lda #b_i: sta dst+i` for each i where we must write. We must write all `size` bytes (to establish the value) — but actually we could write only the bytes that are needed... no, all bytes of the value must be written. So `size` LDA/STA pairs. Optimization: if the constant is small and the buffer is known to be sign-extended... skip. Just emit all.
  Hmm, that's 8 instructions per immediate operand for an int. Fine.
- OK_ABS: `lda src+i` → but the source may be a different size than the destination; we need sign-extension/truncation. Emit: load the source's bytes into the destination's low bytes, then fill the rest with the sign or zero. Let me implement generically: 
  ```
  ; copy size_src bytes from source to size_dst bytes at dst, sign-extending
  for i in 0..size_src-1: LDA src+i (or (ptr),Y): STA dst+i
  ; fill dst[size_src..size_dst-1] with sign byte
  ```
  where the sign byte is computed from src[size_src-1]'s bit 7 via the BPL trick. Since we may not want the branch, use: `lda src+size_src-1: asl a` then a branch... Let me implement a helper `emit_signfill(dst, from_byte_idx_or_value, count)`.
- OK_FP: `ldy #fpoff+i: lda (FP),Y: sta dst+i`. But Y is loaded each time; we can emit `ldy #base` once and use `lda (FP),Y` with `iny` between loads. I'll emit `ldy #fpoff` then for each byte `lda (FP),Y: sta dst+i: iny`. Wait, `iny` affects flags but we don't care. Good, compact.
  Hmm, careful: `lda (FP),Y` where FP is a ZP constant → assembles as `lda ($04),Y`. Good.
- OK_PTR: `ldy #i: lda (ptr),Y: sta dst+i` — emit `ldy #0` once then `iny` per byte? But the pointer slot is a ZP address; `lda (ptr),Y` works. Yes.

Then binary ops work on two ZP buffers of the same width. Let me define the op emitters operating on buffer addresses:

```c
static void buf_add(unsigned dst, unsigned a, unsigned b, int n);  /* dst = a + b */
static void buf_sub(unsigned dst, unsigned a, unsigned b, int n);
static void buf_and/or/xor(unsigned dst, unsigned a, unsigned b, int n);
static void buf_mul(...);  /* uses __mullN helper */
static void buf_div(...);
```
Since all buffers are in ZP at known addresses, we can emit compact code with absolute ZP addressing.

`buf_add(dst,a,b,n)`:
```
clc
for i in 0..n-1: lda a+i: adc b+i: sta dst+i
```
But if a==dst and b==dst etc., it still works. If `a` and `b` are the same buffer, fine.

Hmm, careful: if dst == a, then after writing dst+i, subsequent iterations read a+j (j>i) which is untouched. Fine.

`buf_sub`: `sec` then `sbc`.

Logical ops: straightforward per byte.

Shifts: `a << b` where b is a count (we know it at compile time if constant; if not, emit a loop). For variable shift counts, emit a loop: shift dst left b times. I'll implement: if the count is a compile-time constant, unroll; else emit a loop using a counter. Let's implement left shift with a runtime count:
```
; count in ZP byte cnt
; for each shift iteration: shift the n-byte buffer left by 1
```
That's O(count*n). Fine.

Right shift (arithmetic): shift right with sign preservation: for an arithmetic right shift, shift in the sign bit. Implement: for each iteration: `for i: lda buf+i: ror a: sta buf+i` — but we need the sign bit replicated: after the first `lsr`-style... For arithmetic shift right of a multi-byte value: 
```
; per iteration: 
;   the top byte's bit7 must be shifted into the next byte's bit7
; use: lda buf+n-1: asl a (carry=sign) ... 
```
Simplest: for each iteration, do: `lda buf+0: lsr a: sta buf+0` — no, that loses the sign. Arithmetic shift right: 
```
; sign = bit7 of buf[n-1]
; per shift: 
;   for i = n-1 downto 0: 
;       if i == n-1: A = buf[n-1]; carry = sign; ... 
```
Let me do: keep the sign bit in the carry and use ROR:
```
; initialize carry = sign bit of buf[n-1]: 
;   lda buf+n-1: asl a   (carry = bit7)  -- but that destroys the byte; instead use: lda buf+n-1 : and #$80 : ... hmm
; Simplest: 
;   lda buf+n-1
;   asl a            ; carry = sign, A = 0 (since bit7 << 1 = 0 mod 256)
;   sta buf+n-1      ; WRONG - we destroyed the top byte
```
Use a rotate on the whole buffer from the top down: to shift right by 1 with arithmetic fill:
```
; for i from n-1 downto 1: 
;    lda buf+i : ror a : sta buf+i   → but ror brings in the carry from the previous (i+1) byte's bit0, which is wrong direction.
```
For a right shift, the carry must flow from the *high* byte to the *low* byte: byte n-1 shifts right, its bit 0 becomes byte n-2's bit 7. So process bytes from high to low with carry: `LDA buf+n-1: LSR A: STA buf+n-1` sets carry = old bit0 of buf[n-1]... but wait, for an *arithmetic* shift we want bit 7 of the top byte to be replicated, not bit 0 propagated. Two different things:
- Logical right shift: bits shift right, zeros in at the top; carry chain propagates bit0 of byte i+1 into bit7 of byte i. So process high→low: for i=n-1 downto 0: `lda buf+i: ror a: sta buf+i`? `ROR A`: A_new = (A_old >> 1) | (carry << 7); carry_new = A_old & 1. Starting with carry=0 (CLC) and processing from the top byte down: byte n-1 gets its bit7 filled with 0 (correct for logical), carry = old bit0 of byte n-1 → then byte n-2 gets bit7 = old bit0 of byte n-1. Correct! So a logical right shift = process bytes high→low with ROR, starting with CLC.
- Arithmetic right shift: the top byte's bit 7 should be replicated. So: first set carry = bit7 of buf[n-1], then process bytes high→low with... hmm, if carry = sign and we ROR the top byte, we'd OR the sign into bit7 of the top byte — that's exactly the arithmetic shift of the top byte! `LDA buf+n-1: ROR A` with carry=sign gives A = (old>>1)|(sign<<7) — correct for the top byte. Then carry = old bit0 of the top byte, and the next byte should get... for an arithmetic shift, byte n-2 should get bit7 = sign (of the original top byte), not old bit0 of the top byte. So the carry chain is wrong for arithmetic shift.

Fix: for an arithmetic shift, process bytes high→low with: for the top byte, `ASL A`?? Let me think differently: maintain the sign in a ZP byte and fill:
```
; arithmetic right shift by 1 of an n-byte buffer:
;   sign = bit7 of buf[n-1]
;   for i = n-1 downto 0: shift byte i right logically, with carry chain from byte i+1's bit0
;   then set bit7 of buf[n-1] = sign
```
Simplest correct approach: after performing the logical right shift (with the carry chain), OR the sign into the top byte: 
```
; per shift iteration:
;   1. save sign: lda buf+n-1: and #$80: sta sgn?  (or use the N flag: lda buf+n-1 sets N; then we can't easily use it after)
;   2. logical shift right chain (CLC; for i=n-1..0: lda buf+i: ror a: sta buf+i)
;   3. restore the sign: lda buf+n-1: ora sgn: sta buf+n-1  -- but careful: after the shift, buf[n-1]'s bit7 is 0 (from the logical shift) — wait no: in step 2, the top byte is shifted with carry-in from... we started with CLC so bit7 = 0. So ORing the saved sign back gives the correct arithmetic shift. But wait, we also need the sign to persist across multiple shift iterations — yes, we recompute it each iteration from the (already shifted) top byte, which is correct.
```
Hmm, but actually there's an even simpler way: for the arithmetic right shift, note that shifting the *sign-extended 8-byte value* logically is the same as arithmetic-shifting any n≤8 sub-value, IF the value is sign-extended to 8 bytes. Since our invariant is... we don't maintain it. Ugh.

OK let me just maintain the invariant properly: **all integer values in expression buffers are sign-extended to 8 bytes.** Then:
- Loading any integer value (char/short/int/long) sign-extends to 8 bytes (cheap-ish).
- All arithmetic can be done at 8 bytes! (add, sub, and/or/xor, mul, div, mod, comparisons, shifts) — one size only!
- Shifting: `x << k` at 8 bytes then truncating on store gives the correct result for any n. `x >> k` arithmetic at 8 bytes on a sign-extended value = correct for any n. 
- Comparisons: signed 64-bit compare = correct for any n.

This is the "do everything at 8 bytes" approach, which is dramatically simpler: ONE set of routines. The cost: char/short ops use 64-bit arithmetic (8 bytes, 4 limb pairs) instead of 8/16-bit. That's slower but correct and much simpler. And honestly for a generated compiler that's acceptable, and the spec's mention of per-size multiply subroutines becomes "we emit one generic 64-bit routine" — hmm, the spec explicitly wants per-size routines. 

Compromise: implement the emitters generically (parameterized by n) and use n = 8 for the value-level invariant... but then only one size is ever emitted. The spec says "Some operations (such as multiplication) may need ad-hoc subroutines to work for each integer size: those should only be included once each on the resulting assembly program, and only when needed." I can satisfy this by emitting per-size routines *when the sizes used differ*, i.e., my emitter is parameterized and emits `__mull4`, `__mull8`, etc. as needed. With the 8-byte invariant, only `__mull8` would be emitted. Hmm, that's fine — "only when needed".

Hmm, but a reviewer might expect size-specific code. Let me do this: the op emitters take `n` (the byte width of the operation). The type system gives promoted widths: for arithmetic on char/short/int → width 4 (int); for long → 8. So I'd emit 4-byte and 8-byte routines as needed. And the "sign extension" question arises for widths < 8 — solved by the operand materialization step, which sign-extends to the operation width. That's the (b) approach: don't maintain a global 8-byte invariant; instead each *operation* uses width n = max(promoted operand widths) and materialization handles extension. 

Let me settle on this: 
- Every Expr has a type. 
- For a binary arithmetic op, the operation width n = the size of the "usual arithmetic conversion" result type (≥4 for integer arithmetic due to promotion; 2 for pointers; 8 for long).
- Materialization sign-extends/truncates each operand to exactly n bytes.
- Ops are emitted for width n (1,2,4,8 all supported by the emitter).
- Shifts: left shift by k of an n-byte value; right shift arithmetic on an n-byte value where n = the promoted type size.

This gives size-specific code as the spec suggests. 

Now the multiply subroutine per size: `__mull<n>` for n in {1,2,4,8} — emit only those used. Since arithmetic promotes to ≥4, we'll see n=4 and n=8 mostly. Fine.

Division: `__divl<n>` unsigned + sign handling. I'll emit `__udiv<n>` (n bytes) and use it for both div and mod (remainder in a separate buffer).

OK, let me finally write the code. I need to stop designing and start writing. I'll write it as cleanly as I can and accept some verbosity.

Let me write out each file now.

Given the size, I'll write the code with reasonable comments. Let me go.

For the 6502, I also need `emit` helpers: `E("lda #$%02x")` etc. I'll use a simple `out(FILE*, const char *fmt, ...)`.

Let me write the x86 backend with these pieces:
- `x86_eval(Expr*)` → result in %rax (int) / %xmm0 (float)
- `x86_addr(Expr*)` → address in %rdx? Let me define: for lvalue access we compute the address into a scratch register or use a direct memory operand.

Simplification for x86: since most lvalues are simple (local var, global var, `*ptr`, `p[i]`), I'll implement `void x86_lvalue(Expr *e, char *buf)` producing an operand string like `-8(%rbp)`, `glob$1`, `(%rdx)`. Hmm, string-building operands is flexible. Let me define a struct:

```c
typedef struct { int kind; /* XM_REG, XM_MEM, XM_IMM */ ... } XOp;
```
I'll build operand strings with a buffer. E.g.:
```c
typedef struct { char s[64]; } Operand;
```
Using formatted strings for operands is pragmatic: `snprintf(op, "%s", "-8(%rbp)")`. Then instructions like `addq %s, %rax`. This keeps the code compact. I'll use that approach: an `Operand` is just a string (with a size hint). Let me define:

```c
typedef struct { char txt[96]; int size; } Op;  
```
and helpers: `Op op_imm(long long v)`, `Op op_mem(const char *fmt,...)`, etc. And for the "value in %rax" convention, an operand can be `%rax`.

For binary ops on x86: 
```c
x86_eval(a); push-ish spill; x86_eval(b); then combine with the appropriate mnemonic.
```
Let me define the combination using explicit operands:
- LHS is in the accumulator (%rax or %xmm0) or spilled to a frame slot.
- RHS evaluated into the accumulator.
So: `save_acc(); eval(b); load_lhs(&L); emit_op(L, ACC)`.

I'll write:
```c
static void eval_bin(Expr *e);
```
with special cases:
- comparison → produce 0/1
- shift → need %cl
- div/mod → idiv
- float → SSE

OK, writing now. Let me produce the final code.

I'll now write everything out. Let me be careful and consistent.

Note on naming: I'll call the language "C--" and the compiler `ccm`.

Let me write the files.

For brevity in some places I'll use macros.

One more thing: the driver should support `-t 6502` and `-t x86` (and both). Output naming: `out.6502.s`, `out.x86.s`. Also `-o` to specify a base name. And print stats.

Let me write.

```c
/* ============================ ccm.h ============================ */
```

I'll write the code now in final form. Let me carefully write each function.

Because of length constraints I'll aim for compact but complete code.

Let me write the lexer:

```c
/* ---- token ---- */
typedef enum {
    T_EOF=0, T_IDENT, T_NUM, T_CHARLIT, T_STRLIT,
    T_IF,T_ELSE,T_ELSEIF,T_WHILE,T_DO,T_RETURN,T_SIZEOF,
    T_CHAR,T_SHORT,T_INT,T_LONG,T_FLOAT,T_DOUBLE,
    T_PUNCT
} Tk;

typedef struct { Tk k; char *text; long long ival; double dval; int line; int neg; } Token;
```
Hmm, negative constants: handle `-` as a unary operator and fold in the parser. Simpler.

Number literals: decimal, hex (0x). Also `L` suffix? Support optional `l`/`L` suffix to make a long constant, and `f`? Keep simple: no suffixes; constants are `long long` or `double` depending on presence of `.`/`e`.

Char literals: `'a'`, `'\n'`, escapes.

Strings: `"..."` with escapes. Store the bytes + NUL.

Now let me write everything. Final answer time. I'll write the code files.

For the parser I need a token array with an index. Let me write:

```c
static Token *toks; static int ntoks, ctok;
static Token *cur(void){return &toks[ctok];}
static Tk peek(void){return toks[ctok].k;}
static int accept(Tk k){ if(peek()==k){ctok++;return 1;} return 0;}
static int expect(Tk k){ if(!accept(k)){ char b[64]; if(peek()==T_PUNCT) snprintf(b,sizeof b,"'%s'",cur()->text); else snprintf(b,sizeof b,"token"); error_at(cur()->line,"expected %s",b); return 0;} return 1;}
```

I'll write a `punct(const char *s)` helper checking `T_PUNCT` with matching text.

OK writing for real now. I'll produce the final answer with the code and explanation.

Let me think about how the 6502 backend handles the "value buffer" addressing. Buffers at ZP addresses computed as `VBUF(d) = ZP_VBASE + d*8`. Emit absolute ZP addressing: `lda $10`. But I want symbolic names for readability: define in the generated header:
```
EV0 = $10
EV1 = $18
...
```
And then use `lda EV0`. ca65 allows `EV0 = $10` then `lda EV0` → assembles as absolute (3 bytes) not zero-page (2 bytes)? For ca65, an absolute address < 256 assembles to the zero-page form when the operand is a constant. I believe ca65 chooses the shortest addressing mode automatically for constant operands. Yes, ca65 does optimize addressing modes for constants. Good.

To be safe I'll write ZP accesses using explicit `$%02x` formatting so they're definitely 2-byte instructions. I'll use symbolic names in comments. Let me use a macro-free approach: format ZP addresses numerically with names in comments.

Let me now define the 6502 ZP map as constants in the C code:

```c
#define Z_S      0x00   /* data stack pointer (16-bit) */
#define Z_FP     0x02
#define Z_T      0x04
#define Z_T2     0x06
#define Z_RV     0x08   /* return value (8) */
#define Z_VBASE  0x10   /* expression value buffers, 8 bytes each */
#define Z_OPX     ...
```
Let me compute: Z_VBASE=0x10, with up to 8 levels → 0x10..0x4F. Then operand buffers: OPX at 0x50 (8), OPY at 0x58 (8), RES at 0x60 (8), DIV buffers at 0x68..0x87 (for division: dividend 8, divisor 8, quotient 8, remainder 8 = 0x68..0x87), pointer temporaries at 0x88..0x9F, misc at 0xA0. Total ends at 0xA0. Fine, leaving 0xA0-0xFF free.

I'll emit the map as comments and `=` definitions:
```
Z_S       = $00
...
```
and use the names in generated code? If I use names, the instruction encoding depends on the assembler's optimization. ca65 will use zero-page mode for constants < 256. I'll just use the numeric `$xx` forms in emitted instructions for determinism and emit the named definitions as comments. Cleaner: emit code with symbolic ZP names for readability. I'll use symbolic names — more readable output, and note that ca65/as6502 will pick ZP addressing. Hmm, risk: some assemblers might emit 3-byte absolute for a symbolic ZP constant. Readability vs guaranteed encoding... I'll emit symbolic names (readable) — the user can adjust. Actually let me emit numeric with a comment on the first use... no. Symbolic names, it is; they're defined at the top of the file.

Hmm, one risk with symbolic ZP names: in ca65, `lda Z_V0` where `Z_V0 = $10` → ca65 emits the zero-page form (2 bytes) since the value fits. I'm fairly confident. Good.

Now let me write the 6502 code generator functions:

- `g6502_emit_prelude()`: header comment, ZP definitions, the initialization code (`__ccm_init`: set S, FP=0), and a note about the memory map.
- For each function: prologue/epilogue.
- Statements and expressions.

Expression evaluation on 6502: `eval(e)` leaves the value in ZP buffer `Z_VBASE + depth*8`. Depth tracked globally.

Let me write the key routines:

```c
static int depth;  /* expression nesting depth (value buffers used) */

static unsigned vbuf(int d){ return Z_VBASE + d*8; }
```

`eval_expr(Expr *e)`:
- N_CONST int: fill the buffer with the sign-extended 64-bit constant: emit `lda #lo: sta v+0` for each byte. Optimization: emit only the bytes that are needed? We must write all 8? We write only `size` bytes of the value (the type's size) and leave the rest don't-care (consumers use the right width). Hmm, but the "don't-care" invariant requires every consumer to use the correct width — which I've committed to. But there's a subtlety: the buffer's upper bytes could contain stale data that is later interpreted... only if a consumer uses the wrong width. I'll be careful. To be safe and simple, I'll always sign-extend to 8 bytes when writing a constant (8 STA instructions; for constants, also fold: if the constant is 0, `lda #0` ×8). Meh — let me write `n` bytes where n = the expression's type size, and rely on width discipline. For constants I'll emit the low n bytes.

Hmm, wait. There's a risk: for a `char` constant used in a 4-byte op, materialization to width 4 sign-extends from 1 byte → correct. For an `int` constant used in a 4-byte op → the buffer holds 4 bytes → correct. For a `long` constant in an 8-byte op → 8 bytes. Good, width discipline holds as long as materialization always uses the operation width and the buffer's low `size` bytes are valid. And for stores to memory we write `size` bytes. And for loads we read `size` bytes and materialize with extension. 

So the invariant: **buffer byte[0..size-1] holds the value; bytes ≥ size are don't-care.** All reads go through a materialize/consumer that knows the size. 

Now `load_value(Expr *e, int size)` → materialize into a given buffer at the given width. Let me define the Op abstraction as discussed and write `materialize(Op*, unsigned dstbuf, int width)`.

Let me define how each expression kind yields an Op or a buffer:

- `N_CONST`: Op{OK_IMM, imm}
- `N_NAME` (variable): Op{OK_FP or OK_ABS}
- `N_INDEX`, `*p`, etc.: need a runtime address → allocate a ZP pointer slot, compute the address into it, then Op{OK_PTR}.
- Binary/unary: compute into a buffer.

For pointer-valued expressions, the value is a 16-bit address; representing it as a buffer of 2 bytes works, but using it for dereferencing requires a ZP pointer slot. I'll handle: `addr_of(Expr*)` returns the address as a value in a buffer (2 bytes) OR directly as a ZP pointer slot. Let me define a function `int eval_addr(Expr *e)` that evaluates an expression whose value is an address and returns a ZP pointer slot index (2 bytes at ZP address). For `&x`: compute the address into a pointer slot: for a local, address = FP + off → `lda FP: clc: adc #<off: sta ptr: lda FP+1: adc #>off: sta ptr+1`. For a global, the address is a constant → `lda #>glob: sta ptr: lda #<glob: sta ptr+1`. For `*p`: the address is p's value → copy from the value buffer into a pointer slot. 

And ZP pointer slots must be managed (allocated/freed) to avoid clobbering by nested expressions. Use a stack of slots: `int ptr_alloc()` returns the slot address (from a pool of, say, 16 slots at ZP $88..$97), `ptr_release()`. Since expressions nest, allocate on entry and release on exit.

But careful: a pointer slot gets clobbered by a function call (the callee uses the same ZP slots). So if we hold a pointer across a call, we must spill it. When does that happen? e.g., `*p = f()` where the RHS calls a function and `p` is a runtime pointer: we compute the address into a pointer slot, then evaluate the RHS (which calls a function → clobbers the slot). Solution: spill the pointer slot to the data stack across calls (push/pop). I'll handle this by detecting "may contain a call" in the RHS and spilling.

Let me implement a generic mechanism: `long spill16(unsigned zpaddr)` → emits code to push the 2 bytes at zpaddr onto the data stack and returns the "stack offset from S" or a marker; then `unspill`. Since S changes, the address relative to S at push time vs pop time... If we push before evaluating the RHS and pop after, S returns to the same value, so we can record `off = 0` relative to the current S and just push/pop symmetrically. Implementation:
```
push: lda S: sec: sbc #2: sta S ; then tay ; lda zp: sta (S),Y? 
```
Careful: `sta (S),Y` — S is a ZP constant (0), so this assembles as `sta ($00),Y`. Good. So:
```
; push2(zp):
  lda S: sec: sbc #2: sta S
  tay
  lda zp+0: sta (S),Y     ; hmm, Y = low byte of S; we want to store at address S (i.e., (S)+0)
  iny
  lda zp+1: sta (S),Y
```
Wait: after `lda S: sec: sbc #2: sta S`, S points to the new top. Then `tay` → Y = S low byte. `sta (S),Y` stores A at address `(S) + Y`?? No! `STA ($00),Y` computes the address as (16-bit value at $00-$01) + Y, where the pointer is read from ZP $00-$01 = S. So the effective address = S + Y. That's wrong — I want the address to be S itself, not S + Y.

Hmm right. `($00),Y` = indirect zero-page indexed: effective address = pointer + Y. So to store at address S, I need Y=0 and the pointer = S. But Y must be 0 and the pointer is S. So: `tay` where Y = 0? We can't set Y=0 without `ldy #0`. So: `ldy #0: sta (S),Y` stores A at address S+0 = S. Correct! Then `iny: sta (S),Y` stores at S+1. 

So:
```
push2: lda S: sec: sbc #2: sta S: ldy #0
```
Hmm, but `lda S` loads the low byte of S; then `sec: sbc #2: sta S` updates the low byte with borrow; then we need to update the high byte: `lda S+1: sbc #0: sta S+1`. Wait, after `sta S` the carry flag is still set/cleared from the SBC. So:
```
lda Z_S        ; low byte
sec
sbc #2
sta Z_S
lda Z_S+1
sbc #0         ; subtract borrow
sta Z_S+1
```
Careful: `lda Z_S+1` doesn't affect carry (LDA doesn't affect flags). `sbc #0` subtracts 0 plus the borrow. Correct.

This is a 12-byte sequence used for every push. A bit heavy but correct and simple. I could optimize by keeping S's low byte in a register... Let's not.

Actually, we can simplify: use a **fixed absolute-address stack region** for the data stack too! If we know the stack region's base address at compile time, then S could be a compile-time-known... no, S changes at runtime.

Alternative: keep the data stack pointer's low byte implicit by making the stack region's size a power of two and using `and`? No.

Alternatively, keep S in ZP and accept the 12-byte adjust. Fine. Actually, we could reduce it: since S only changes by known constants at compile time within a statement, we could use *absolute* addressing for stack locations if S were compile-time known — it isn't (recursion).

OK, accept it.

Hmm, wait. Actually there's a neat trick: use the **hardware stack** for the data stack! The 6502's S register ($0100-$01FF default) is a hardware stack pointer. `PHA`/`PLA` push/pop bytes, and the stack pointer is in hardware. Accessing the top of the stack: `TSX` gives SP in X; then `lda $0100,X` reads the top byte! And page-crossing issues arise when SP crosses a page boundary — using `TSX` and `$01xx,X` addressing, the wrap is within the page, which is exactly the 6502 stack behavior (the stack wraps within its page? No! The 6502 stack wraps around within the page containing $0100 — actually the hardware stack pointer wraps from $00 to $FF within the same page as initialized (the page of the initial SP value). Since we can't control which page, if the stack is at $0100-$01FF it wraps within page 1, and `$0100,X` addressing with X=SP works correctly (no wrap issue since the whole stack is in one page). Using TSX + absolute,X indexing on the stack page is the standard technique and is page-crossing-safe if the entire stack resides in one page. 

So: use the hardware stack for our data stack (locals, args, spills) and access the top via `TSX`/`lda $0100,X`. But we still need to address deeper stack locations (locals at fixed depths from the frame). If the frame base is known relative to... at runtime, FP = S at function entry. Accessing a local at FP+off: we could compute `TSX` then use `$0100,X`? Only if the local is at a fixed offset from the *current* S, which it isn't (S moves during the function).

So we do need FP for local addressing. `($04),Y` addressing handles that. OK.

Given that, using a software stack in a known RAM region with FP-relative addressing is the cleanest. Let me stick with the software stack (S in ZP) and a configurable base address. I'll define `DSTACK = $0400` (top of the data stack, growing down) as an adjustable constant in the generated file... but if it's an assembler constant, the generated absolute addressing uses it symbolically. Good.

Hmm, but here's a thought: could we avoid the software stack entirely and use FP-relative addressing for everything, including the args of calls? Args must be pushed by the caller at variable stack depths (recursion) → needs S. Yes, keep S.

Alright, let me write the code. FINAL. Writing now.

I'll write the code with these conventions and accept the verbosity.

Let me write out the answer structure:
1. Brief overview + file list
2. The code files
3. Build instructions + example
4. Notes/limitations

Let me write the code now, being careful.

Actually, given the extreme length, let me consolidate the two backends' shared "semantics" into the front end and keep the backends as compact as I can while being correct. I'll write the 6502 backend fairly completely and the x86 backend fairly completely.

Let me draft the code.

---

I'm going to write the final code now. I'll try to keep it tight. Let me write each file.

**ccm.h**:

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
void err(const char *fmt, ...);
void wrn(const char *fmt, ...);
void *xcalloc(size_t n, size_t s);
char *xstrdup(const char *s);
char *xf(const char *fmt, ...);

/* ---------- types ---------- */
typedef enum { TK_CHAR,TK_SHORT,TK_INT,TK_LONG,TK_FLOAT,TK_DOUBLE,TK_PTR,TK_ARRAY,TK_VOID } TKind;
typedef struct Type Type;
struct Type { TKind k; Type *base; long size; long count; };
Type *T_char,*T_short,*T_int,*T_long,*T_float,*T_double,*T_void;
Type *ty_ptr(Type *b);
Type *ty_arr(Type *e, long n);
long typesize(Type *t);
const char *tname(Type *t, char *buf, int n);

/* ---------- symbols ---------- */
typedef struct Func Func;
typedef struct Expr Expr; typedef struct Stmt Stmt;
typedef struct Symbol {
    struct Symbol *next;
    char *name; Type *type;
    int isfunc, isparam, isglobal, index;
    long off;            /* frame offset (locals) */
    long goff;           /* global storage offset */
    Func *fn;
    Expr *init;
    void *be;
} Symbol;
typedef struct Scope { struct Scope *up; Symbol *syms; } Scope;
typedef struct Func {
    char *name; Type *ret;
    Symbol **params; int nparams;
    Stmt *body; int defined;
    Scope *sc; long frame; long maxdepth; long spillbase;
    int idx; void *be;
} Func;

/* ---------- expressions ---------- */
typedef enum { N_CONST,N_NAME,N_BIN,N_UN,N_ASSIGN,N_CALL,N_IDX,N_CAST,N_COMMA,N_COND } NKind;
typedef enum { O_ADD,O_SUB,O_MUL,O_DIV,O_MOD,O_SHL,O_SHR,O_AND,O_OR,O_XOR,
               O_EQ,O_NE,O_LT,O_GT,O_LE,O_GE,O_LAND,O_LOR } BOp;
typedef enum { U_NEG,U_NOT,U_LNOT,U_DEREF,U_ADDR } UOp;
struct Expr {
    NKind k; BOp bop; UOp uop;
    Type *type; long long ival; double dval;
    Symbol *sym; Func *fn;
    Expr *a,*b;
    long slot; int tmpidx; void *be;
};

/* ---------- statements ---------- */
typedef enum { S_BLOCK,S_IF,S_WHILE,S_DOWHILE,S_EXPR,S_RETURN,S_DECL,S_EMPTY,S_GOTO? no } SKind;
struct Stmt { SKind k; Expr *e; Stmt *a,*b,*c; Stmt **list; int nlist; long id; };
```

Functions declared: `Program *parse_file(...)`, `void analyze(...)`, targets.

OK, writing final. Let me produce it.

I need to be economical. Let me write the code in the answer now, with commentary around it.

Let me write out the actual final code text. I'll do my best to make it consistent and correct.

Note: I should double check a few 6502 details:
- `lda (FP),Y` — FP is a ZP symbol = $02. Assembles to `$02,Y`? The addressing mode "zero-page indirect indexed" is written `($02),Y`. Yes.
- Multi-byte S update sequence.
- `LDY #off` where off > 127: ca65 accepts `ldy #$FF`. Yes.

For the 6502 comparisons, let me write the emitter:

```c
/* compare: sets flags such that a subsequent BCC/BCS/BEQ/BNE tests the relation */
static void emit_cmp(Op *a, Op *b, int n, int mode); /* mode: 0 signed,1 unsigned */
```
For signed comparison I decided to compare the top bytes with the sign bit flipped. Implementation with buffers: I'll materialize both operands into buffers `A` and `B` of width n, then:
- signed: 
  ```
  lda A+n-1: eor #$80: sta Z_M
  lda B+n-1: eor #$80: cmp Z_M
  bcs greater_or_eq ...
  ```
  Hmm, but for a comparison we want to produce either a branch (condition context) or a 0/1 value. Let me define: `emit_compare(...)` emits code that sets the 6502 flags as if comparing A and B (signed or unsigned), and then the caller uses BCC/BEQ/etc. For the multi-byte case:
  - unsigned: compare bytes from the top down: for each i: `lda A+i: cmp B+i: bne done` — but we need to leave the flags set for the caller. The last executed CMP sets the flags; if we jump out on bne, the flags are from that CMP — but BNE consumes... no, branching doesn't clear flags. So after `bne done`, the flags still reflect the CMP. Good: the caller can then do `bcc less` etc. But careful: the caller's branch instruction must not be preceded by anything that modifies flags. Fine.
    So for unsigned compare: 
    ```
    for i = n-1 downto 0: lda A+i: cmp B+i: bne Ldone  (using a local label)
    Ldone:
    ```
    Wait, if all bytes are equal, we fall through with the flags from the last CMP (equal → Z=1). Good.
  - signed: compare the top bytes with the sign bit flipped, then the rest unsigned:
    ```
    lda A+n-1: eor #$80: sta Z_M
    lda B+n-1: eor #$80: cmp Z_M: bne Ldone
    for i = n-2 downto 0: lda A+i: cmp B+i: bne Ldone
    Ldone:
    ```
    Hmm, `eor #$80` flips bit 7 — but note that flipping bit 7 of both and comparing as unsigned gives the signed order. Yes.
    But careful: this only works if the values are properly sign-extended to n bytes — which they are by materialization. Good.
    Simplification: we can flip only one operand if we use SBC? No, flip both. Fine.
    
    Actually simpler: we can avoid the extra ZP byte by computing the signed comparison as: `lda A_top: eor #$80: cmp <B_top^$80>` where B_top^$80 must be in memory or an immediate. If B is an immediate constant we can pre-flip it. Using a ZP temp byte is general; use ZP scratch $04? That's T. Let me allocate a dedicated ZP byte for this: Z_CMPSAVE. Fine.

  Then the caller does: for `<` → `bcc less` (signed: use the same BCC since we made the flags reflect the signed comparison); for `>` → `bcs`; `==` → `beq`; `!=` → `bne`; `<=` → `bcc/bne`... careful: `<=` is `!(>)` = `bcc or beq` → `bcs` skips; so for `<=` we branch to the "true" target if `bcc` or `beq` → use a single branch on "carry or zero": there's no such condition; use `bcs skip` inverted logic: for `<=` the false condition is `bcs` with Z=0... Let me handle: emit the compare, then:
    - `<`: `bcc Ltrue`
    - `>`: `bcs Ltrue`
    - `==`: `beq Ltrue`
    - `!=`: `bne Ltrue`
    - `<=`: `bcs Lfalse` then fall through to Ltrue? That requires an extra jump. Or: `bcc Ltrue: beq Ltrue`? That's two branches but correct. Or invert: `bcs Lend: jmp Ltrue`... Let me use: for `<=`, emit `bcc Ltrue` and `beq Ltrue` — wait, if the values are equal, Z=1 and C=0 → `bcc` already taken. So `<=` is just `bcc`! Because with our compare, C=1 means A<B, Z=1 means A==B, C=0&Z=0 means A>B. So `<=` ⟺ C=1 or Z=1 ⟺ (C=1) or (Z=1). Since when Z=1, C=0. So `bcc Ltrue` covers C=1; when C=0,Z=1 we need to also branch. Use `bne`? No: for `!=` we branch on Z=0. Hmm, for `<=` we could use: `bcc Ltrue: beq Ltrue`. Two branches; or use the trick: `bcs Lfalse: ...`. Let me emit for `<=`: `bcc Ltrue` + `beq Ltrue`? Actually if C=1 then `bcc` is taken; if C=0 and Z=1 then `bcc` not taken, `beq` taken. Correct. But it costs an extra 2 bytes. Fine. Alternatively note that `<=` ⟺ `!(A>B)` ⟺ `!bcs`... we can restructure the branch polarity: emit the compare then branch to the *false* label with the inverse condition and fall through to the true label. For `if (a<=b) X else Y`, we can generate the inverted branch. But our generic condition mechanism produces a value or a branch...

    Let me define the 6502 condition interface as: `emit_cond_test(Expr*)` emits code that sets flags, and the caller uses the appropriate branch. For value context (e.g., `x = (a<b)`), we need a 0/1 value: `lda #0: bcc store...`. I'll implement:
    - `cmp_flags(e)` → emits code setting flags per the comparison.
    - In condition context: use the right branch instruction.
    - In value context: `lda #0` then branch-skip: emit `lda #1: bcc L1: lda #0: L1: sta v` — hmm, careful: we want the value 1 if the condition holds. Emit:
      ```
      lda #0
      b<cc> L1     ; hmm, the branch condition must be the *opposite* of "hold"
      lda #1
      L1: sta v+0
      ```
      So: `lda #0: bcs L1: lda #1: L1:` for `<` (holds when C=1 → so branch-over when C=0 i.e. `bcc`). Let me define: for condition `c`, emit `lda #0`, then the *negated* branch, then `lda #1`, then the label. Negated branches: `<` holds on C=1 → negated branch is `bcc`? No: negation of C=1 is C=0 → `bcc`. So `lda #0; bcc L1; lda #1; L1:` — wait, if C=1 (condition true), `bcc` is NOT taken, so we execute `lda #1` → value 1. Correct. If C=0, `bcc` taken → value 0. Correct. 
      
    For `<=` (C=1 or Z=1): negated is C=0 and Z=0 → `bne`? The negation of (C=1 | Z=1) is (C=0 & Z=0). We need a single branch that's taken when C=0&Z=0: `bne` is taken when Z=0 (regardless of C). Not exact. Use two branches or restructure. Let me handle `<=` and `>=` by transforming: `a<=b` ⟺ `!(a>b)` ⟺ `!(b<a)`. Since our compare gives both C and Z, I can emit the compare and then for `<=` use: `bcs Lfalse` ... I'll just emit two branches in value context and handle condition context with a "jump if false" helper that can emit multiple branches:
    
    Define `branch_if_false(cond)`: emits branches that skip to the false label. For `<`: `bcc Lfalse`. For `>`: `bcs Lfalse`. For `==`: `beq Lfalse`. For `!=`: `bne Lfalse`. For `<=`: `bcc Lfalse` then... hmm, `<=` false means `a>b` i.e. C=0&Z=0 → need `bne Lfalse` won't be exact. But note: if C=0 and Z=0 then `bne` is taken (correct: false). If C=0 and Z=1 (a==b) then `<=` is true but `bne` is not taken → falls through to true. Correct! And if C=1 (`<`), `bne` may or may not be taken depending on Z... wait, when C=1 (a<b), what is Z? For our compare, we branch out on `bne` only when the compared bytes differ; when a<b, the top bytes differ (after flipping) so Z=0 → `bne` would be TAKEN → incorrectly jumping to false! Bug.
    
    So for `<=` I need: false iff (C=0 and Z=0). Emit: `bcc Lfalse`? No: C=1 means true; C=0 means maybe false. Ugh. Let me think: conditions C and Z are not independent. Cases: (C=1,Z=?) — when a<b, the compare found a difference → Z=0. So the possible flag states after our compare are: (C=1,Z=0) for a<b; (C=0,Z=0) for a>b; (C=0,Z=1) for a==b. Wait, is that right? Our compare emits `lda A+i: cmp B+i: bne Ldone`. When the values differ, Z=0 and C reflects the unsigned comparison of the differing bytes. When equal, Z=1, C=0 (the last CMP had equal operands → C=0). So indeed only 3 states.
    
    Hmm, but wait: for the *unsigned* comparison, C after `CMP` reflects A_i < B_i for the differing byte pair, which correctly determines the overall unsigned order. And for signed (with flipped top bytes), C reflects the flipped-top-byte order = signed order. Good.
    
    So states: LT=(C=1,Z=0), GT=(C=0,Z=0), EQ=(C=0,Z=1).
    Then:
    - `<` = LT: branch-on-true = BCC (C=1). False: `bcs`.
    - `>` = GT: true = C=0,Z=0. Single branch: `beq`? No: GT has Z=0 and C=0; LT also has Z=0. So Z doesn't distinguish LT from GT; only C does. So `>` true ⟺ C=0. Branch-on-true = `bcc`?? But C=0 also covers EQ (Z=1). So `>` true ⟺ (C=0 and Z=0) = `bne` taken? `bne` is taken when Z=0 → for LT (Z=0) it would also be taken. Bug again.
    
    So single-instruction conditions only work for `<` (BCC) and its negation, `==` (BEQ/BNE), and... Let me handle it robustly by normalizing: I'll emit the compare and then, for conditionals, use a "flag test" sequence that's exact:
    - For a condition that is a simple comparison, I'll emit the compare and then branch using a *combined* test where needed. To keep it simple and always correct, I'll implement condition testing as: emit the compare, then emit a branch sequence that handles the 3 states:
      - `<`: `bcc Ltrue`
      - `>`: `bcs Lfalse_skip?` hmm.
    
    Cleanest: normalize all comparisons to a canonical form by emitting the compare and then using this pattern for any condition:
    ```
    ; after compare, flags: C=1 → LT; C=0,Z=1 → EQ; C=0,Z=0 → GT
    ```
    - `<`: `bcc Ltrue`
    - `<=`: `bcc Ltrue: beq Ltrue` — hmm, two branches but correct: LT→taken by first; EQ→Z=1→`beq` taken; GT→neither → fall through to false. Correct!
    - `>`: `bcs Lfalse`... we want to branch to true when GT. Emit: `beq Lend: bcs Lend`? Let's do: for `>`, branch-to-false when LT or EQ: LT has C=1,Z=0; EQ has C=0,Z=1. A single branch can't capture both. So emit two branch-to-false instructions: `bcc Lfalse: beq Lfalse`? For LT (C=1): `bcc` taken → false ✓. For EQ (Z=1): first not taken, `beq` taken → false ✓. For GT: neither taken → true ✓. Correct.
      So the pattern is: emit up to 2 branches with the *false* condition, then fall through to the true code. Since we're generating `if (cond) A else B` or `while (cond)`, we can arrange: emit the branches-to-false, then the true block, then a jump to the end.
      But careful: for `while (cond) body`, we need to test the condition and jump to the end when false — emitting branches-to-false inside the loop works if we structure it as:
      ```
      loop_top:
        <cmp>
        bcc/bcs/beq/bne Lfalse  (as needed)
        <body>
        jmp loop_top
      Lfalse:
      ```
      Yes, that works.
    - `==`: `beq Ltrue` or `bne Lfalse` — use the false-branch pattern: `bne Lfalse`.
    - `!=`: `beq Lfalse`.
    So a general helper: `emit_branch_false(Expr *cond)` emits 1-2 branch instructions to Lfalse. For logical AND: `a && b` → false if !a, then evaluate b and false if !b. For logical OR: false if !a and !b → emit: on !a, jump to a label Ltestb where b is evaluated and then false-branch. Implement OR as: 
      ```
      <eval a>; emit_branch_false(Lorfalse)  -- no...
      ```
      For `||`: if a is true → true; else evaluate b. Emit: `a` compare; branch to Ltrue if a holds (inverse of branch_false). Hmm, my helper emits branches to *false*; for `||` I need: if a holds → jump to Ltrue. So I need a branch-to-true helper too. Let me define `emit_branch(cond, label, sense)` where sense indicates whether to branch when the condition holds or not. Simpler: define `emit_branch_true(cond, label)` and `emit_branch_false(cond, label)`; for `||`: `emit_branch_true(a, Ltrue); emit_branch_false(b, Lfalse)` — wait, if a is false we evaluate b and branch false if b is false; if b is true we fall through to... we need to jump to Ltrue. So: 
      ```
      <a>; branch_true Ltrue
      <b>; branch_false Lfalse
      jmp Ltrue    (or fall through to the true code)
      ```
      Since after `b` the true case falls through, we can arrange: 
      ```
        <a>
        <branch if a true> Ltrue
        <b>
        <branch if b false> Lfalse
      Ltrue:  (true code follows)
      ```
      Yes! Because if b is false we jump to Lfalse; otherwise fall through to Ltrue. And if a is true we jump to Ltrue. 
    For `&&`: 
      ```
        <a>
        <branch if a false> Lfalse
        <b>
        <branch if b false> Lfalse
      Ltrue:
      ```
      Correct.
    Good, so I need two helpers: `branch_true(cond,label)` and `branch_false(cond,label)`, implemented per condition kind:
    - comparison: as derived.
    - value truthiness: for an integer/pointer value, "true" means != 0. Our compare machinery handles comparisons only. For a non-comparison condition (e.g., `while (p)`), emit: `lda #0: cmp v+0`? To test nonzero: `lda v+0: bne Ltrue` (for the low byte nonzero) — but for multi-byte values, all upper bytes are don't-care... hmm, a value's validity is only in its low n bytes; a pointer is 2 bytes. Test: OR all n bytes and check nonzero. Or simpler: compare against zero using the compare machinery with B=0 buffer → then the flags reflect the comparison of A vs 0. That works: for `x != 0` use the comparison `x != 0`; for a bare `x` condition, treat it as `x != 0`. So in `emit_condition(e)`: if e is a comparison binop, emit the compare and use the appropriate branches; otherwise treat it as `!= 0` (emit a compare of the value against a zero buffer). But for float conditions on x86... fine, that's the x86 backend.
    
    Careful with the sign/width: comparing against 0 — use width n = the value's size, unsigned or signed doesn't matter for zero.

    Hmm, but the compare machinery needs both operands materialized into buffers. For `x != 0` we need a zero buffer: keep a persistent ZP buffer of 8 zero bytes (Z_ZERO) and compare x's buffer against it with width n. Fine.

OK. I'm confident about the 6502 plan now. Let me write the code.

For the 6502, materializing operands: I'll write
```c
static void mat(Op *o, unsigned dst, int n);   /* copy value into ZP buffer dst, width n */
```
And `Op` construction from Expr:
```c
static Op op_of(Expr *e);  /* returns a "simple" operand if possible: IMM, ABS, FP, PTR */
```
For complex expressions, `op_of` returns a special kind OK_VBUF pointing at a value buffer that the expression was evaluated into. Let me add OK_VBUF: the value is at ZP buffer `addr` with width `size`. Then `mat` copies from that buffer. Actually OK_VBUF and OK_ABS are similar (both are absolute addresses); the difference is just provenance. Let me merge: OK_ABS means "value at absolute address A (compile-time known)". A value buffer at ZP address V is an absolute address → OK_ABS works! And OK_PTR means the address is in a ZP pointer slot at runtime. And OK_FP means FP-relative. And OK_IMM. So 4 kinds + we need to know the source width for extension: each Op carries `size`.

So:
```c
typedef struct { int kind; long long imm; unsigned addr; unsigned zp; long fpoff; int size; } Op;
```
- OK_IMM: imm (width=size)
- OK_ABS: value at absolute address `addr` (width=size)
- OK_PTR: value at `*(uint16_t*)zp` (width=size)
- OK_FP: value at FP+fpoff (width=size)

`mat(o, dst, n)`:
- if o->kind==OK_IMM: for i in 0..n-1: `lda #byte_i(o->imm): sta dst+i`. Optimization: skip leading/trailing? Emit all n bytes (n≤8). Could optimize when the constant fits in fewer bytes and the buffer is known... skip.
  Hmm, for a common case like `x = 5`, we'd emit 4 LDA/STA pairs. Acceptable.
  Better optimization: if n <= 1? fine.
- OK_ABS/OK_PTR/OK_FP: copy `o->size` bytes then sign-extend to n if n > o->size, or truncate (just copy the low n bytes) if n < o->size.
  - Truncation: copy only the low n bytes. Correct (two's complement).
  - Sign extension: need the fill. Emit the BPL trick.
  Let me write a helper `fill_sign(unsigned dst, int from, int to)` that fills dst[from..to-1] with the sign of dst[from-1]... Let me implement `sign_extend_buffer(unsigned base, int width)` that takes a buffer whose low `width` bytes are valid and fills bytes width..7 with the sign of byte width-1:
  ```
  lda base+width-1
  bpl L1
  lda #$FF
  L1: sta base+width: sta base+width+1: ... sta base+7
  ```
  Note: `lda base+w-1` sets N; `bpl` branches if N=0. If negative, fall through to `lda #$FF` (LDA doesn't change flags) then fill. Good. If width==8, nothing to do.

OK, and for the reverse (zero extension) — not needed since all integer types are signed.

Now, binary ops: I'll write
```c
static void binop_arith(Expr *e)  /* handles + - * / % and bitwise and or xor, and shifts */
```
with the operation width n determined by the result type.

Let me define the flow for a binary arithmetic op:
1. Determine n = the operation width = size of the result type (for `+`,`-`,`*`,`/`,`%`,bitwise: the usual arithmetic conversion type; for shifts: the promoted left type).
2. Evaluate LHS into buffer A = allocate a value buffer at depth d (using `eval into vbuf(d)`), then RHS into vbuf(d+1)? But careful: for `-`/`/`/`%` order matters; the buffers hold the values, and we compute into a result buffer.
   Let me use: LHS → buffer at depth d; RHS → buffer at depth d+1; result → buffer at depth d (overwrite). Then depth = d+1 after the expression. Hmm, but the result buffer = the LHS buffer, and the RHS buffer at d+1 becomes the next free level. Good.
   Wait, but there's a catch: evaluating the RHS might involve a call, which clobbers all the ZP buffers including the LHS's. So if the RHS may contain a call, spill the LHS first. I'll check `may_call(RHS)`.
3. Emit the operation on buffers A,B → result buffer R.
4. Materialize the result to the destination if the expression is being assigned somewhere? No — the value stays in the buffer as the expression's value; the *consumer* materializes it. Since the expression's type determines the width used by consumers, and the buffer's low n bytes are valid, we're fine.

But hold on: for an expression like `(char)a + (char)b`, the result type is int (promotion), so n=4 and both operands are materialized to 4 bytes with sign extension from 1 byte. Good.

For pointer arithmetic (`p + i`): the result type is a pointer (2 bytes on 6502). n=2. Hmm, but addresses are 16-bit → pointer size 2. So pointer ops use n=2. Fine.

Now, the division/modulo: emit a call to `__udiv<n>` with the dividend and divisor in fixed ZP buffers. I'll define fixed buffers for the helper: dividend at ZP $68 (n bytes), divisor at $70, quotient at $78, remainder at $80 — but n varies (4 or 8). Let me place them as: `DV` at $68 (8 bytes), `DS` at $70, `DQ` at $78, `DR` at $80. For n=4, use only the low 4 bytes of each. The helper `__udiv4` operates on 4-byte buffers at these addresses; `__udiv8` on 8-byte. Since the addresses are fixed, the helpers can use absolute ZP addressing. 

The helper needs to know n — bake it into separate routines `__udiv4`, `__udiv8`, emitted once each when needed.

Signed division: compute sign, take absolute values, divide, negate the quotient and/or remainder. Emit inline code:
```
; A = dividend (n bytes), B = divisor (n bytes)
; signed: 
;   s1 = sign(A), s2 = sign(B)
;   |A|, |B| → divide → quotient Q, remainder R
;   if s1 != s2: Q = -Q
;   if s1: R = -R
```
Testing the sign of the top byte: `lda A+n-1: bpl L` → branch if positive. Emit:
```
lda A+n-1
bpl +
; negate A: 
sec: lda #0: sbc A+0 ... 
```
Hmm, negating an n-byte buffer: `sec: for i: lda #0: sbc buf+i: sta buf+i`. That's n×(2 LDA + SBC + STA) — verbose but fine. Actually `sec: lda buf+0: eor #$FF: adc #1: sta buf+0`? Two's complement negate: `neg` doesn't exist. Use: for i=0: `sec: lda #0: sbc buf+i: sta buf+i` (this is 0 - buf_i - 0 = -buf_i mod 256) and for i>0: `lda buf+i: ...` hmm, the standard negate: 
```
sec
for i in 0..n-1:
   lda buf+i
   eor #$FF
   adc #0        ; hmm
   sta buf+i
```
Let me derive: we want `buf = -buf` (two's complement). Standard: negate each byte with EOR #$FF then add 1 with carry propagation:
```
sec
for i: lda buf+i: eor #$FF: adc #0? 
```
Hmm: `-x = ~x + 1`. Compute `~x + 1` via: for i=0: `lda buf+0: eor #$FF: adc #0` — no, `adc #0` adds the carry which is set by SEC (=1) → gives `~x + 1` for byte 0 with carry-out propagating. Then for i>0: `lda buf+i: eor #$FF: adc #0` adds the carry from the previous byte. But `eor` doesn't affect carry, and `adc #0` adds 0 + carry. So the sequence per byte: `eor #$FF: adc #0` — wait, we need `lda buf+i` first to get the byte into A, then `eor #$FF` (A = ~byte, flags unaffected by EOR), then `adc #0` (A = ~byte + carry, carry = carry-out). With SEC before the loop, byte 0 gets +1 and the carry propagates. Yes! So:
```
sec
for i in 0..n-1: lda buf+i: eor #$FF: adc #0: sta buf+i
```
Careful: `sta buf+i` doesn't affect flags. And `adc #0` affects carry. Good. That's the negate sequence (3n+ bytes).

Hmm, but `lda buf+i` where buf is a ZP constant: `lda $68` (2 bytes) — good.

This inline negation is ~12-24 bytes per use. Acceptable, or emit a helper `__neg<n>`. I'll emit helpers when used more than once? Keep it inline for simplicity — actually let me emit a small set of runtime helpers `__neg8`? Since negation appears in signed division and unary minus, I'll emit helper subroutines for these when needed: `__neg4`, `__neg8`, `__udiv4`, `__udiv8`, `__mul4`, `__mul8`. Emit each once, only when needed. That matches the spec's guidance nicely.

Runtime helper subroutines (6502), emitted once each when needed:
- `__neg<n>`: negate the n-byte buffer at a fixed ZP address? If the buffer address varies, pass it in ZP. Let me make helpers operate on fixed addresses (the operand buffers), so no parameters needed. I'll define the helper's expected buffers as fixed ZP addresses: OPX ($50), OPY ($58), RES ($60), and the division buffers. Then `__neg4` negates OPX in place (4 bytes). Hmm, but OPX is used for the left operand of any op — fine, the helpers just operate on those fixed buffers. 

So: helper subroutines operate on the fixed operand buffers:
- `__mul4`: RES(8) = OPX(4) * OPY(4) as signed 64-bit product? We need the product truncated to the result width. For `int*int` the result is int (4 bytes) → we only need the low 4 bytes of the product. For `long*long` → 8 bytes. So `__mul4` computes the 4-byte product into RES (low 4 bytes) — but the intermediate needs 8 bytes. Let me define: `__mul4` computes OPX(4) × OPY(4) → 8-byte product in a fixed 8-byte buffer RES8, then we copy the low 4 bytes to RES if needed. Simpler: make the multiply helper produce the full 2n-byte product into a fixed 16-byte area, and then the caller copies the low n bytes. Or make the helper take the result width as a parameter... Let me define two helpers per size: `__mul<n>` producing an n-byte truncated product? Truncating after computing the full product is the same as computing mod 2^n, so the helper can just compute the low n bytes. But for `long`×`long` we want the low 8 bytes = the full mod-2^64 product. So `__mul4` → low 4 bytes of the product (mod 2^32); `__mul8` → low 8 bytes. And signedness: since all values are sign-extended/symmetric, computing the product mod 2^n of the *sign-extended* operands... careful: if we treat the operands as unsigned n-byte values, the product mod 2^n equals the signed product mod 2^n. Yes! Because two's complement multiplication mod 2^n is the same whether signed or unsigned. So multiplication needs NO sign handling. 
- `__div<n>`: signed division → handle signs inline (or in the helper). Let me put sign handling in the helper: `__sdiv<n>` takes OPX (dividend, n bytes, sign-extended to n) and OPY (divisor) and produces the quotient in RESq and remainder in RESr, both n bytes, signed semantics. The helper does: extract signs, abs, unsigned divide, negate. That keeps the generated code clean. 

So the helpers: `__mul4`, `__mul8`, `__sdiv4`, `__sdiv8`, `__neg4`, `__neg8`, and maybe `__shl<n>`/`__shr<n>` for variable shifts. Let me also emit `__shl4/8` and `__shr4/8` for runtime shift counts. Keep it simple: implement shifts inline with a loop when the count is a variable.

Hmm, this is a lot of assembly to write by hand in C strings. Let me write the helper emitters as C functions that generate the assembly text for a given n.

Let me write `__sdiv<n>`:
```
; inputs: OPX (n bytes, signed dividend), OPY (n bytes, signed divisor)
; outputs: DQ (n bytes quotient), DR (n bytes remainder)
; Clobbers: OPX, OPY, DQ, DR, Z_T, Z_T2, X, Y
__sdiv4:
    ; 1. compute |OPX| → OPX, remember sign in Z_SG1
    ; 2. compute |OPY| → OPY, remember sign in Z_SG2
    ; 3. unsigned divide: OPX / OPY → DQ, DR
    ; 4. if sign differs: negate DQ
    ; 5. if sign of dividend: negate DR
    rts
```
The unsigned divide routine `__udiv<n>` operating on OPX (dividend) and OPY (divisor) → DQ, DR.

Let me write `__udiv<n>` carefully:
```
__udiv4:
    ; clear DQ (4 bytes) and DR (4 bytes)
    lda #0: sta DQ+0: sta DQ+1: sta DQ+2: sta DQ+3
    lda #0: sta DR+0: ...
    ; bit counter: Z_BC = 31 (for n=4) → we shift the dividend left, taking bits from the MSB
    ; We'll do: for b = 0 to n*8-1: 
    ;    - shift OPX left by 1 (logical), capturing the outgoing MSB into carry, then rotate it into DR
    ;    - if DR >= OPY: DR -= OPY; set the quotient bit
    lda #<31: sta Z_BC
loop:
    ; shift OPX left 1, moving the MSB into DR's LSB
    lda OPX+3        ; top byte
    asl a            ; carry = bit7
    sta OPX+3
    ; rotate carry into DR+0
    lda DR+0
    rol a
    sta DR+0
    ; propagate DR right? no: DR is 4 bytes; shifting DR left by 1 requires propagating from DR+0 upward
    lda DR+1: rol a: sta DR+1
    lda DR+2: rol a: sta DR+2
    lda DR+3: rol a: sta DR+3
    ; now shift the remaining OPX bytes left (OPX+2, OPX+1, OPX+0) with ROL
    lda OPX+2: rol a: sta OPX+2
    lda OPX+1: rol a: sta OPX+1
    lda OPX+0: rol a: sta OPX+0
```
Hold on — the order matters. Let me re-derive. We want, per iteration:
1. `carry = bit7(OPX_top)` (the next dividend bit, MSB-first)
2. `DR = (DR << 1) | carry`
3. shift OPX left by 1 (to expose the next bit next iteration)
4. if DR >= OPY: DR -= OPY; set quotient bit (n*8-1-b) where b is the iteration index.

Step 1 & 3: we can do step 1 with `asl a` on the top byte, which sets carry AND modifies the byte (shifted left) — that's step 3 for the top byte. Then for the remaining OPX bytes, shift left with ROL (which uses the carry — but the carry now holds the bit we extracted in step 1! If we ROL the lower OPX bytes with that carry, we'd be shifting the extracted bit back into OPX's low byte — harmless since we never read those bits again (they're consumed from the top). Wait, we DO read them: after shifting OPX left, the next iteration extracts bit7 of the top byte again. The lower bytes' content doesn't matter for the extraction as long as the top byte is shifted correctly each time. Actually the extraction reads bit 7 of the top byte each iteration; after `asl`, the top byte has shifted left by 1, so the next iteration's bit7 is the original bit 6. Correct. And the carry being consumed by the lower-byte ROLs doesn't affect the top byte. So the order: extract+shift top byte (sets carry), then rotate that carry into DR+0 (step 2 low byte) — but step 2 needs to shift the whole DR left by 1, propagating from DR+0 to DR+3. And the carry-in for DR+0 is the extracted bit. So:
```
lda OPX+3: asl a: sta OPX+3      ; carry = extracted bit; OPX+3 shifted
lda DR+0: rol a: sta DR+0        ; DR<<1 | carry
lda DR+1: rol a: sta DR+1
lda DR+2: rol a: sta DR+2
lda DR+3: rol a: sta DR+3
; now shift the rest of OPX (bytes 0..2) left by 1 with ROL — but careful, ROL brings in the carry from the previous byte, which is now garbage (from DR+3's shift). That's fine since those bits are never extracted.
lda OPX+2: rol a: sta OPX+2
lda OPX+1: rol a: sta OPX+1
lda OPX+0: rol a: sta OPX+0
```
Hmm, wait: there's an ordering bug — we shift OPX+3 with ASL, which sets carry = old bit7 of OPX+3. Then we use that carry for DR. Then we shift OPX+2..0 with ROL, consuming the carry chain — but the carry chain for OPX+2..0 should propagate the *original* bits, and since we only ever read bit7 of OPX+3, the lower bytes are irrelevant. Actually no! We read bit 7 of OPX+3 each iteration, and after each ASL the top byte shifts left, so the bits we extract go: bit7, then bit6 (after the shift, bit6 moves to bit7), etc. So we extract all bits MSB-first correctly. The lower bytes just need to be shifted (any way) — they don't affect the extraction. But careful: the lower bytes must be shifted so that... no, they don't matter at all. Actually they DO matter for nothing — we only ever extract from OPX+3. Wait, that's only true for n=4: we extract bit7 of OPX+3 repeatedly, which after each shift exposes the next bit. So the lower bytes are irrelevant! We could even skip shifting them. But we must shift the top byte exactly n*8 times, and each shift exposes the next bit. Yes! So for the division, only the top byte of the dividend matters, shifted n*8 times. But hold on: we're shifting the top byte left repeatedly, and each shift moves the next bit into position 7. After 8 shifts the top byte is 0 and we'd be extracting zeros forever. That's wrong! Because the bits we need are in the *lower* bytes of the dividend, which must flow into the top byte via the carry chain.

Right — the dividend is a multi-byte number; to read its bits MSB-first we must shift the whole dividend left by 1 each iteration so that bits flow from the lower bytes into the top byte. So yes, all bytes must be shifted with the carry chain. And the carry chain direction: for a left shift, bit0 ← carry_in(0), bit1 ← old bit0, ..., bit7 ← old bit6, carry_out ← old bit7. So processing bytes from low to high with ROL: `lda OPX+0: rol a: sta OPX+0` (with CLC first? The carry-in for OPX+0 should be 0). Then `lda OPX+1: rol a: ...` uses carry = old bit0 of OPX+0 → correct (bit7 of OPX+1 = old bit0 of OPX+0? NO!). 

Hmm wait. For a multi-byte left shift, the bits flow from the LOW byte to the HIGH byte: bit 7 of byte 1 should receive bit 0 of byte 0? No! In a little-endian multi-byte number, byte 0 is the least significant. Shifting the whole number left by 1: bit 0 of the number ← 0, bit 1 ← old bit 0, ..., bit 7 ← old bit 6, bit 8 (= bit 0 of byte 1) ← old bit 7. So the carry flows from byte 0 to byte 1: byte 1's bit 0 receives byte 0's bit 7. With ROL processing byte 0 first: `LDA OPX+0: ROL A` → A = (b0<<1)|carry_in, carry_out = old bit7 of b0. Then byte 1: `ROL` gives (b1<<1)|carry_out = (b1<<1)|old_b7_of_b0. Correct! So process bytes from index 0 upward with ROL, after establishing carry_in.

And the extraction: we want the MSB of the whole number = bit7 of the TOP byte (OPX+n-1). So each iteration:
1. Extract bit 7 of OPX[n-1] into carry: but `ASL A` on the top byte destroys it. We want to both extract and shift. The sequence: process the whole dividend left-shift chain with CLC first (carry_in=0 for byte 0), and the carry OUT of the top byte (= old bit 7 of the top byte) is exactly the bit we want to extract. So:
```
clc
for i=0..n-1: lda OPX+i: rol a: sta OPX+i    ; this shifts the whole dividend left by 1; carry_out = old bit7 of OPX[n-1] = the bit we want
; now carry = the extracted bit
lda DR+0: rol a: sta DR+0                     ; DR = (DR<<1) | carry
for i=1..n-1: lda DR+i: rol a: sta DR+i
```
Wait, but the carry after the dividend chain is the extracted bit; then rotating it into DR+0 works. But then the DR chain consumes the carry. Good. 

So per iteration: dividend chain (n ROLs), extract carry, DR chain (n ROLs). Then compare/subtract and set the quotient bit.

Now, the quotient bit: at iteration k (0-based, k=0..n*8-1), we set quotient bit index (n*8-1-k). Let me maintain the quotient by using a mask: at iteration k, the quotient bit is at byte index j = (n*8-1-k)/8 and bit position p = (n*8-1-k)%8. Since k decreases as we go... let me instead iterate k from n*8-1 down to 0? The bits are consumed MSB-first, so iteration k consumes dividend bit (n*8-1-k) and sets quotient bit (n*8-1-k) — the same index! So let j iterate: define `bit = n*8-1-k`, which goes from n*8-1 down to 0. So I can just maintain a counter `Z_BIT` initialized to n*8-1 and decremented each iteration. Then j = Z_BIT/8, p = Z_BIT%8. Setting the quotient bit:
```
; Z_BIT in ZP
lda Z_BIT: and #$07: tax        ; X = p
lda Z_BIT: lsr a: lsr a: lsr a: tay   ; Y = j  (careful: TAY sets Y=A)
lda DQ: ... we need DQ+y indexed: use "lda DQbuf,Y"? DQ is a ZP constant → "lda DQ,Y" assembles as zero-page absolute indexed → address = DQ + Y (no wrap issue as DQ+7 < $100). 
   ora mask,X   ; mask table in ROM: .byte $01,$02,$04,...
   sta DQ,Y
```
Hmm, `lda mask,X` where mask is a ROM table → absolute,X (3 bytes) or if mask is in ZP... it's in ROM (data segment) → absolute,X. Fine.

Actually simpler: instead of a table, compute the mask by rotating: `lda #1: ... ` we could shift a mask register. Alternative: maintain the quotient bits by *shifting* — hmm. Let me use the table; it's simple. Or: note that as Z_BIT decreases by 1 each iteration, we can maintain the mask byte and shift it right... but the mask must be set (ORed) at the right position; going from a high bit to a low bit, the mask shifts right each iteration: start with mask = $80 for the top byte and shift right each iteration, wrapping to $80 in the next byte when it falls off. Implement:
```
; Z_MASK (byte) and Z_BIDX (byte index) 
; init: Z_MASK = $80, Z_BIDX = n-1
; each iteration: if (quotient bit set) then OR Z_MASK into DQ[Z_BIDX]
;   then shift Z_MASK right by 1: "lsr a" → if the result is 0 (mask fell off), reset to $80 and decrement Z_BIDX
```
Detecting "fell off": after `lsr`, if A==0 → it fell off. But A=0 also happens... only when the mask was $01 → lsr gives 0. So: `lda Z_MASK: lsr a: sta Z_MASK: bne keep: lda #$80: sta Z_MASK: dec Z_BIDX: keep:`. Hmm, `dec Z_BIDX` — the 6502 has DEC absolute. Fine. This avoids the table and the division. But it's about the same complexity. I'll use the table approach — clearer. Actually the mask-shift approach requires a branch and a DEC; the table approach requires a couple of LDA/TAX/TAY. Let me use the table:

```
__masks: .byte $01,$02,$04,$08,$10,$20,$40,$80
```
and 
```
; set quotient bit Z_BIT
lda Z_BIT: and #$07: tax
lda Z_BIT: lsr a: lsr a: lsr a: tay
lda DQlo,Y ??? 
```
Hmm, "lda DQ,Y" — DQ is defined as `DQ = $78`. Then `lda DQ,Y` — will the assembler treat this as zero-page indexed? The operand is an absolute expression (< 256) with Y indexing → yes, zero-page absolute indexed. Good. But there's a subtlety: ca65 might complain about the addressing mode for an absolute value... I think it's fine.

Hmm, to be safe I'll write ZP accesses with explicit `$%02x` numeric addressing in the helper subroutines (which are hand-written assembly strings) — deterministic. And in the generated expression code, use symbolic names (nicer). Mixed is fine. Actually, let me use symbolic names everywhere for consistency and note that the generated code assumes an assembler that selects zero-page addressing for constants < 256 (ca65 and as6502 both do).

Hmm, risk. I'll use numeric `$xx` in the emitted instructions with a comment giving the symbolic name on first use per line? Too noisy. Decision: use symbolic names, and emit the ZP map at the top. Most 6502 assemblers handle this.

Alright, let me now write the code for real. I'll produce the final answer.

Given the length, I'll write the code as compactly as reasonable while keeping it functional. Let me go file by file.

I also need to handle: the 6502 target's `long` is 64-bit and `int` 32-bit etc. Pointer size = 2 bytes.

Let me write the 6502 function prologue/epilogue:

```c
static void emit_prologue(Func *f) {
    long frame = f->frame;   /* includes saved FP (2) */
    out("\n%s:\n", f->name);
    /* S -= frame */
    out("        lda Z_S\n        sec\n        sbc #<%d\n        sta Z_S\n        lda Z_S+1\n        sbc #>%d\n        sta Z_S+1\n", frame&0xff, (frame>>8)&0xff);
```
Careful with `#<imm` and `#>imm` for negative/odd values: frame is positive. `sbc #<frame` where frame could be > 255: `<frame` = frame & 0xFF, `>frame` = (frame>>8)&0xFF. Good.

Hmm, one problem: `sbc #>frame` — the SBC subtracts (imm + (1-C)) — after the first SBC, C is set if no borrow occurred. Standard multi-byte subtract: first byte with SEC then SBC #lo; then the high byte with `sbc #hi` which subtracts hi and the borrow. Correct.

```
    /* save FP: store old FP at frame offset (frame-2)? Let's put saved FP at offset (frame-2) i.e., the top 2 bytes of the frame. */
```
Let me define the frame layout: `[locals: 0 .. localsize-1][savedFP: localsize .. localsize+1]` and `frame = localsize + 2`. So the saved FP is at FP+localsize. But then params are at FP+frame+... = FP+localsize+2+... 

Wait, earlier I derived: param_i offset from FP = frame + sum_{j>i} sz_j. Let me re-verify with the convention that the caller pushes args left-to-right (arg0 first, at the highest address).

Caller: S0 (points to the next free slot; the stack grows down so S is the lowest free address... let me define S = the address of the lowest used byte + 1? Let's define S = the next free byte address, and pushing decrements S then writes at S. So after pushing arg0 of size s0: S = S0 - s0, and arg0 occupies [S0-s0, S0). After pushing arg1: S = S0-s0-s1, arg1 at [S0-s0-s1, S0-s0). So arg_i occupies [S0 - cum_i, S0 - cum_{i-1}) where cum_i = sum_{j<=i} s_j.

Callee prologue: S -= frame → FP = S = S0 - cum_{n-1} - frame. So S0 = FP + frame + cum_{n-1}. Then arg_i's address = S0 - cum_i = FP + frame + cum_{n-1} - cum_i = FP + frame + sum_{j>i} s_j. ✓. Matches my earlier derivation.

So the offset of param i from FP is `frame + sum_{j>i} s_j`. Good, computable.

And the caller after the call: the callee's epilogue restores S to S0 (the value at entry). So the caller doesn't clean up. ✓

Function entry: S holds S0 (the caller's S before pushing args). The callee: S -= frame; FP = S; store old FP at FP+localsize.

Epilogue:
```
    ; S = FP + frame
    lda Z_FP: clc: adc #<frame: sta Z_S
    lda Z_FP+1: adc #>frame: sta Z_S+1
    ; restore FP from the saved slot
    ldy #<localsize: lda (Z_FP),Y: sta Z_T: iny: lda (Z_FP),Y: sta Z_T+1
    lda Z_T: sta Z_FP: lda Z_T+1: sta Z_FP+1
    rts
```
Hmm, careful: `lda Z_FP+1: adc #>frame` — ADC adds the carry from the previous ADC. Correct.

Wait, there's an issue: the epilogue reads the saved FP from `(FP),Y` — but FP must still hold the callee's frame base at that point. Yes, we haven't modified FP yet. ✓

But hold on: what about the case where the function has *no* frame (no locals)? frame = 2 (just the saved FP). Fine, always allocate at least 2.

Now, what about a function that returns a value: store the return value into the RV area (ZP $08-$0F). And the caller copies RV to its destination. But careful: for `return expr;` in a function with a void return, nothing.

Also: what if the function's return type is smaller than 8 bytes — store only that many bytes.

Let me now write the expression codegen for the 6502.

```c
static void ev(Expr *e);   /* evaluate, result in value buffer at current depth */
```
I'll maintain `int vdep` (number of live value buffers). `unsigned VB()` returns Z_VBASE + vdep*8.

For `N_CONST`: materialize the immediate into VB() with width = type size.
For `N_NAME`: build an Op and materialize into VB().
For `N_IDX` / deref: compute the address into a ZP pointer slot, then materialize via OK_PTR.
For binary/unary: as described.
For N_CALL: evaluate args (pushing onto the data stack), emit `jsr func`, then materialize the return value from RV.

Hmm: pushing args onto the data stack: the arg value is in a value buffer (ZP); we push it: 
```
lda Z_S: sec: sbc #<size: sta Z_S: lda Z_S+1: sbc #>size: sta Z_S+1
ldy #0  ... then store the bytes at (S),Y
```
Wait, we need to store the value's bytes at the new S. The value is in a ZP buffer of 8 bytes; store its low `size` bytes at addresses S..S+size-1:
```
ldy #0
for i in 0..size-1: lda VB+i: sta (Z_S),Y: iny
```
Hmm, `sta (Z_S),Y` — Z_S = $00 → assembles as `sta ($00),Y`. Good. But careful: `iny` between stores. And the stores go to S+0, S+1, ... ✓

But there's a subtlety: the arg expression may itself involve a call, and we must evaluate all args before the JSR (order: left to right). Each arg is evaluated into a value buffer and pushed. But the value buffers get clobbered by nested calls — since we push each arg immediately after evaluating it, that's fine. ✓

Wait, one more: for a `char` argument, we push 1 byte; the callee reads it as 1 byte and sign-extends when used. ✓

For the call: `jsr <label>`. Then the return value is in Z_RV (8 bytes). Materialize from RV into VB(): copy `size` bytes from RV and sign-extend if needed. Since RV is an absolute ZP address, treat it as OK_ABS with size 8? The RV area is 8 bytes holding a sign-extended value? Let me make the callee store the return value sign-extended to 8 bytes in RV. Then the caller can copy all 8 bytes or just the needed ones. Simpler: the callee stores the return value in RV as a full 8-byte sign-extended value, and the caller copies 8 bytes (or the needed prefix) into VB. Let me just always copy 8 bytes from RV to VB (8 LDA/STA pairs) — simple and correct. Hmm, wasteful but fine. Or treat RV as an OK_ABS operand of size 8 and let materialization handle truncation. Yes: `Op{OK_ABS, addr=Z_RV, size=8}` and materialize with the needed width → truncation or nothing. 

Now let me handle assignment: `lhs = rhs`. 
- Determine the LHS address: for a local/global/pointer-deref/index, compute the address into a ZP pointer slot (or use FP-relative/absolute direct addressing). Then evaluate the RHS and store.
- Order: compute the address first (if safe), else after. I'll compute the address first and spill it across calls if the RHS may call. Actually simpler: evaluate the RHS into VB() first, then compute the address and store. But if the RHS modifies the pointer used by the LHS... C says it's unspecified; either is acceptable. Evaluating the RHS first is simpler and avoids the spilling issue for the address. But: if the LHS is `*p` and the RHS is a call that changes `p`, we'd store to the new p — acceptable.
  However, there's a catch: if the RHS may contain a call, evaluating it first clobbers nothing we need (we compute the address after). ✓ So: evaluate RHS → VB, then compute the LHS address, then store VB (with truncation/extension as needed for the LHS type) to memory.
  But for `x = x + 1` where x is a global: evaluate the RHS (reading x), then store. ✓
  Hmm, but what about `*p = f()` where the store target computation involves a pointer that f might modify? Acceptable.
  One more catch: the store must convert the RHS value to the LHS type (truncate). ✓

Store to memory: given a pointer slot (address in ZP), store the value's low n bytes:
```
ldy #0
for i: lda VB+i: sta (ptr),Y: iny
```
✓ (for the LHS being a local, we could use `($04),Y` addressing directly without a pointer slot — optimization; let me use the pointer-slot approach uniformly for simplicity, except for FP-relative locals where I'll emit `ldy #off` + `sta (Z_FP),Y`.)

Let me define an abstraction for "store the value in VB to lvalue L":
```c
static void store_lvalue(Expr *lhs, int n);
```
where the address computation depends on the LHS kind:
- N_NAME with a local: `ldy #off: sta (Z_FP),Y` per byte (with `iny`).
- N_NAME global: `lda #<addr: sta ptr...` or direct `sta addr` per byte! For a global, the address is a compile-time constant → `sta glob+i` per byte. 
- deref/index: compute the address into a pointer slot then `sta (ptr),Y`.

Good.

Similarly, for loading: N_NAME local → OK_FP; global → OK_ABS with the global's address.

Now: how do I know a global's address at compile time? I'll assign global addresses: lay out globals in a data region starting at a configurable base (say `$0400`? no, that's the stack). Let me put globals in a separate region and emit them with labels; for the address I need a numeric value... but I don't know the final address at compile time (the assembler lays out the data). So globals must be addressed symbolically: `lda myglob` (absolute) — the assembler resolves it. For OK_ABS I need a *string* address expression, not a number. Hmm! That breaks the "addr is a number" assumption.

Solution: make the Op's address a string (formatted at construction). E.g., `Op{OK_ABS, .addrstr = "myglob"}`. Then materialization emits `lda myglob+0`? For a global array element we'd need `myglob+i` — the assembler can compute `myglob+3` fine. So store the address as a string and append `+i`? If the address string is a label, `lda myglob+1` works in ca65. But if the label is a forward reference... fine, the assembler resolves it.

Hmm, but for pointer *arithmetic* we need numeric addresses? No — pointer arithmetic is done on 16-bit values at runtime; the compiler only needs compile-time addresses for direct accesses. So strings work: for a global at label `G`, byte i is `G+i`. 

But there's a catch: `&G` produces a pointer value = the address; we emit `lda #<G: sta ptr: lda #>G: sta ptr+1`. The assembler resolves `<G`/`>G`. ✓

So Op carries a string for OK_ABS. Let me restructure Op:
```c
typedef struct { int kind; long long imm; char addr[32]; unsigned zpslot; long fpoff; int size; } Op;
```
Hmm, using a fixed char buffer is clunky. Let me use a malloc'd string or an index into a table. I'll use a small struct with a `char *addr`.

Alternatively: for globals, I can compute a *symbolic offset* and emit `label+i` via formatting at use time: keep `char *base` and format `"%s%+d"`. Fine.

OK, let me write it.

For the x86 backend, globals are just labels too, and operands are strings. Consistent approach: operands as strings for memory, immediates as numbers.

Alright. Writing the final code now. I'll aim for completeness on the important paths.

Let me think about how much code I can realistically output. I'll write it as tight as I can. Let me start.

Also, I should provide the example C-- program and show a snippet of generated output for both targets.

Let me write the code.

```c
/* ------------------------- ccm.h ------------------------- */
```

I'll write the final answer now. Let me carefully produce each file.

Given the constraints on the response length, I'll write the code with minimal but sufficient comments, and focus on correctness of structure.

Let me write out the sema (semantic analysis) essentials:

```c
static Type *promote(Type *t);       /* integer promotion to int */
static Type *usual(Expr *a, Expr *b); /* usual arithmetic conversions */
static void conv_to(Expr *e, Type *t);  /* insert conversion */
```

Conversion representation: I'll insert explicit `N_CAST` nodes? Or handle conversions in the backends based on the types? Let me insert explicit cast expressions (`N_CAST` with a `cvt` sub-op) so the backends just follow them. Conversion kinds: int→int (truncate/extend), int→float, float→int, ptr→ptr, ptr→int? I'll represent a conversion as an Expr with k=N_CAST and a target type; the backend implements it via the source and destination types. Since both types are known, the backend can emit the right code. So `N_CAST` just needs `type` (destination) and `a` (source). Good.

Binary op typing:
```
O_ADD/O_SUB with pointer operand → pointer arithmetic (byte-based)
O_SUB with two pointers → long
otherwise integer/float promotion
```

Now the backends need to know, for each expression, the source and destination types for conversions — available via `e->a->type` and `e->type`. 

Let me write the code.

For brevity I'll write the 6502 backend with the following structure:

- `void t6502_begin(void)`: print header, ZP map, init routine.
- `void t6502_func(Func*)`
- `void t6502_end(void)`: emit the runtime helpers that were flagged as needed (multiply, divide), string data, bss for globals? Globals with initializers go in .data; uninitialized in .bss. I'll emit globals as data at the end.

Let me write it.

I'm going to write the final answer now. Given the size, I'll present the code in full but keep comments concise.

Let me make sure the x86 backend handles:
- int (4), long (8), char (1), short (2), float, double.
- Params: SysV.
- Calls: set up args.
- Structs: none.

x86 register plan:
- `%rax` accumulator for ints; `%xmm0` for floats.
- Spill slots in the frame for nesting.

Let me write `x86_eval(Expr *e)` returning nothing but leaving the value in the accumulator. For binary ops:
```c
static void emit_bin(Expr *e) {
   ...
}
```
I'll write helpers:
```c
static void acc_save(void);   /* push accumulator value into the spill area */
static void acc_restore(void);/* restore from the spill area into the accumulator */
```
Using fixed frame slots for the spill area: `-(rbp - k*8)`. The spill area size = maxdepth*8 computed in a pre-pass.

Actually, I realize the x86 backend can be much simpler if I use the machine stack (`push`/`pop`) for spills, but the alignment issue with nested calls... Since we control all the code and don't use aligned stack accesses, misalignment is harmless on x86-64 for our own code (SSE ops on registers only). But if the generated code is linked with libc (printf), misalignment could break it (printf uses aligned stack ops internally? glibc's printf can use movaps on the stack in some paths → crash). To be safe, use the frame-based spill area. Let me do the pre-pass to compute the max depth.

Pre-pass: compute `f->maxdepth` = max expression nesting depth (in "values") over the function. I'll compute a simple metric: the max number of simultaneously live values. Let me compute it as: for each expression, `depth(e) = 1 + max(depth(children that can be live simultaneously))`. Simple approximation: `d(e) = 1 + max over children d(child)` where for a binary op we need 2 live values in the worst case (LHS spilled + RHS being evaluated). Let me compute:
```
long edepth(Expr *e) {
  switch: N_CONST/N_NAME: 1
  binary: 1 + max(edepth(a), edepth(b))   /* worst case: a is spilled while b is evaluated, and b nests */
  unary: 1 + edepth(a)
  call: 1 + sum of arg depths? (args are pushed/popped, so max(arg depths) + 1)
}
```
Then frame spill area = maxdepth * 8 (+ extra). I'll add a safety margin.

OK writing. Let me also handle the `while` loop and `do-while` with labels: `.L<n>` unique labels.

Let me write the code!

Final consideration on output: I should keep the answer organized and not overly verbose in prose. Let me write the code files with brief explanations.

One more decision: for the x86 target, `long` = 8 bytes and `int` = 4; for 6502 the same per the spec. Pointer size: 2 for 6502, 8 for x86-64.

Let me write everything now.

For string literals on x86: emit into `.section .rodata` with a label.

Alright, writing the final answer.

I need to be careful that the code compiles. Let me write it thoughtfully, keeping the C simple.

Let me write out the code in full now.

```c
/* ===== ccm.h ===== */
#ifndef CCM_H
#define CCM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

void err(const char *fmt, ...);
void wrn(const char *fmt, ...);
void *xz(size_t n);
char *xs(const char *s);
char *xf(const char *fmt, ...);

typedef enum { TK_CHAR,TK_SHORT,TK_INT,TK_LONG,TK_FLOAT,TK_DOUBLE,TK_PTR,TK_ARRAY,TK_VOID } TKind;
typedef struct Type Type;
struct Type { TKind k; Type *base; long size; long count; };
extern Type *tyc,*tys,*tyi,*tyl,*tyf,*tyd,*tyv;
Type *typt(Type*b); Type *tyar(Type*e,long n);
long tsz(Type*t);
void tname(Type*t,char*b,int n);

typedef struct Func Func; typedef struct Expr Expr; typedef struct Stmt Stmt;
typedef struct Sym {
  struct Sym *next; char *name; Type *type;
  int isfunc,isparam,isglob,index; long off; Func *fn; Expr *init; void *be;
} Sym;
typedef struct Scope { struct Scope *up; Sym *syms; } Scope;
struct Func {
  char *name; Type *ret; Sym **params; int nparams;
  Stmt *body; int defined; Scope *sc; long frame, maxdepth; int idx; void *be;
};
typedef enum { N_CONST,N_NAME,N_BIN,N_UN,N_ASSIGN,N_CALL,N_IDX,N_CAST,N_COMMA } NK;
typedef enum { O_ADD,O_SUB,O_MUL,O_DIV,O_MOD,O_SHL,O_SHR,O_BAND,O_BOR,O_BXOR,O_EQ,O_NE,O_LT,O_GT,O_LE,O_GE,O_LAND,O_LOR } BO;
typedef enum { U_NEG,U_BNOT,U_LNOT,U_DREF } UO;
struct Expr { NK k; BO bo; UO uo; Type *type; long long ival; double dval; Sym *sym; Func *fn; Expr *a,*b; long slot; void *be; };
typedef enum { S_BLOCK,S_IF,S_WHILE,S_DOWHILE,S_EXPR,S_RETURN,S_DECL,S_EMPTY } SK;
struct Stmt { SK k; Expr *e; Stmt *a,*b,*c; Stmt **l; int nl; long id; };

typedef struct { const char *id; int floats; long sc,ss,si,sl,ptr; void (*begin)(void); void (*func)(Func*); void (*end)(void); } Target;
extern const Target TGT6502, TGTX86;

/* lexer/parser */
typedef enum { T_EOF,T_IDENT,T_NUM,T_CHARLIT,T_STRLIT,T_PUNCT,T_KW } TKK;
typedef struct { TKK k; char *txt; long long ival; double dval; int line; unsigned char bytes[8]; int nbytes; } Token;
extern Token *toks; extern int ntoks, tpos;
void parse_all(const char *file);
void analyze(void);
#endif
```

Hmm, keywords: I'll treat keywords as T_KW with text. Simple.

OK, let me write the final version in the answer. I'll now compose the whole thing carefully but efficiently. I'll accept that some parts are "best effort" and note limitations.

Let me write the answer.

Actually — realistically, I should be careful about the total length. Let me target something like 1200-1600 lines of C total across files. I'll write compact code.

Let me write it.

I'll write `ccm.h`, `cc.c` (diag+lex+parse), `sema.c`, `g6502.c`, `gx86.c`, `main.c`, `Makefile`, `tests/fact.cmm`.

Let me go. I'll write the code now in final form, being careful about consistency between files.

For `sema.c` I need to handle:
- Global symbol table (top-level scope).
- Function definitions and prototypes.
- Local scopes with frame offsets.
- Type checking + conversion insertion + constant folding.
- Computing frame sizes and max depth.

Frame offset allocation for locals: `long off` counts upward from 0; each local gets `[off, off+size)`, then `off = align8(off+size)`. Params are addressed as FP-relative via the calling convention (6502) or spilled to frame slots (x86). Hmm, for x86 I said params get frame slots too. Let me unify: assign frame offsets to params as well (the backend moves register args into their slots at entry). For the 6502, params live on the caller's stack at FP+frame+... — I'll compute those offsets in the backend, not in sema. So sema assigns offsets only to *locals declared in the body*, and the backend computes param offsets per-target. Let me have sema set `sym->off = -1` for params and let the backend assign. Cleaner: sema assigns `off` for locals (in declaration order, including those declared inside blocks — allocate from a per-function bump allocator, ignoring block nesting for simplicity → all locals get distinct slots). Params: `off` left as a special value; the backend assigns.

Actually simplest: sema assigns offsets to *everything* including params, using a bump allocator: params first (in order), then locals. For the 6502, params must be at FP+frame+sum(...), which is determined by the calling convention, not by the bump allocator. So the 6502 backend computes param offsets itself. For x86, params can use bump-allocated slots. To avoid confusion: sema assigns offsets only for non-param variables; each backend computes param offsets (6502: convention formula; x86: assign after sema using a bump from `f->frame`).

Hmm, but x86's frame size must include param spill slots. Let me have the 6502 backend compute `f->frame` and the x86 backend too. I'll have sema leave `f->frame = 0` and let the backend fill it. But the backend needs param offsets before emitting the prologue — it can compute them at the start of `func()`. Fine.

For x86 param slots: allocate them in the backend: `long off = 0; for each param: p->off = -(off += align8(size))`. Then locals also need offsets — sema assigned them as positive numbers... Let me have sema assign *positive* offsets to locals starting at 0, and the backend maps local `off` → `-(off + paramAreaSize)` for x86 or `off` (FP-relative) for 6502. Wait, for the 6502, locals are FP-relative positive offsets and params are at FP+frame+... — both positive. For x86, everything is negative below rbp. So: sema assigns `off` ≥ 0 to locals; the backend decides the sign/placement. For x86, local slot address = `-(paramArea + off + 8)`. OK.

Let me simplify x86: use `%rbp`-relative negative offsets: local at `-(base + off + size)`... I'll just compute `-(off + delta)` where delta accounts for param slots and the spill area. I'll define in the x86 backend: `long localoff(Sym *s) { return -(s->off + s->baseoff); }` where `baseoff` is a per-function constant = (param area + spill area). Good.

Alright, writing now. Final answer.

Let me write the code, being careful about the details but not agonizing further.

For the x86 backend I'll write operand strings:
```c
static char *op_str(char *buf, size_t n, const char *fmt, ...);
```
I'll just use `xf()` to build operand strings and pass them to `out()`.

Let me define helper functions in gx86.c:
- `static const char *slot(Sym*)` → string like `-16(%rbp)`
- `static const char *glob(Sym*)` → label string

And instructions emitted with `out("        addq %s, %%rax\n", ...)`.

For binary ops on x86:
```c
case N_BIN:
  if (isfloat) { eval a → xmm0; spill; eval b → xmm0; ... }
```
Let me write it concretely:
```c
static void ev(Expr *e);   /* result: int in %rax, float in %xmm0 */
```
For binary int ops:
```c
ev(a); acc_push();      /* store %rax into the spill slot */
ev(b);                   /* %rax = b */
acc_pop_reg("%rcx");     /* %rcx = a */
/* now compute %rax = a OP b using %rcx */
```
For shifts: `movl %ecx,%ecx?` we need the count in %cl: `movq %rcx,%r8?` Let me do: `movl %ecx, %ecx`? For a shift, the count must be in %cl (8-bit) → `movq %rcx, %rdx`? Hmm, `%cl` is the low byte of `%rcx`; if the count is in %rcx and we do `sall %cl, %eax`, that works if the count is in the low byte of %rcx. Since the count value is small, fine. So: put the right operand (count) in %rcx and use `%cl`.

Careful: `%rcx` as the "a" register conflicts if a is in %rcx... it's fine, we control it.

Division: left in %rax (or %rcx after the pop?). Let me arrange: after `acc_pop` the left operand is in %rax and the right in %rcx. Then:
- `O_DIV`: for 32-bit: `cltd? ` In AT&T: `cltd` is written `cltd`? The Intel mnemonic is `CDQ`; AT&T is `cdq`? Hmm: Intel `CDQ` sign-extends EAX into EDX:EAX. AT&T uses the same mnemonic `cdq`? Actually AT&T uses `cltd`? No: the instruction is `CDQ` (Convert Double-Quadword) — hmm, it's `CDQ` in Intel and `cdq`... I recall AT&T gas accepts `cltd`? Let me think: The x86 instruction is "CDQ" — CD = "CD"? The instruction mnemonic is CDQ (Change to Quadword)? No — the instruction is `CDQ`? Let me recall the 80386 instruction set: CDQ — "CDQ Convert Doubleword to Quadword". Yes, the mnemonic is CDQ. In AT&T gas, you write `cdq`? gas accepts both `cltd`?? Hmm, I'm quite sure gas accepts `cltd`?? No. The correct mnemonic is `cdq`. Hmm, wait: there's also `cqo` (Convert Quadword to Octaword) for 64-bit. And `cwde`, `cdqe`. For 32→64 sign extension: `cltd`? The 386 instruction list: CD, CDQ, CWDE, CDQE, CQO... The instruction "CDQ" exists. I'm fairly confident the mnemonic is `cdq` (and gas uses `cdq`). Hmm, but I've also seen `cltd` in AT&T output... In AT&T syntax, gas renames some instructions? No, gas uses the same mnemonics as Intel for most instructions (just operand order differs). So `cdq`. Hmm, but actually I recall the AT&T mnemonic for CDQ being `cltd`... Let me avoid it entirely: for 32-bit signed division, instead of relying on `cdq`, I can sign-extend explicitly: `movl %eax,%eax`? No. Use: to divide a 32-bit signed value, sign-extend EAX into EDX:EAX manually:
```
movl %ecx, %eax? 
```
Let me structure: left operand (dividend) in %rax (as a 32-bit value), right (divisor) in %rcx. For signed 32-bit division:
```
movl %eax, %r8d? 
```
Manual sign extension of %eax into %edx:%eax: `movl %eax, %edx` then `sarl $31, %edx` → %edx = 0 or -1 = the sign extension. Then `idivl %ecx`. That avoids `cdq` entirely! Similarly for 64-bit: `movq %rax,%rdx; sarq $63,%rdx; idivq %rcx`. 

And for unsigned division we don't have unsigned types, so signed only. 

For shifts with a variable count, x86 masks the count to 5 bits (mod 32/64) — matches C's undefined behavior; fine.

Now, the `%cl` requirement: put the shift count in %cl → since the count is in %rcx, `%cl` is its low byte. ✓

Let me write the code.

For float ops on x86 (SSE):
- `+`: `addss %xmm1,%xmm0`? We need the left operand saved. Sequence: ev(a) → xmm0; `movaps`? Use spill: `movss %xmm0, slot`; ev(b) → xmm0; `movss slot, %xmm1`; `addss %xmm1, %xmm0` → xmm0 = xmm0 + xmm1 = b + a. For commutative ops fine; for sub/div use `subss %xmm1,%xmm0` = xmm0 - xmm1 = b - a → wrong order. So arrange: left in xmm1, right in xmm0? Let me define: for a binary float op, put the LEFT in %xmm1 and the RIGHT in %xmm0, then use `addss %xmm0, %xmm1`? In AT&T, `addss %xmm0, %xmm1` means xmm1 = xmm1 + xmm0 (dst is the last operand). So if left is in %xmm1 and right in %xmm0, then `addss %xmm0,%xmm1` gives left+right ✓; `subss %xmm0,%xmm1` gives left-right ✓; `divss %xmm0,%xmm1` gives left/right ✓. 
  So: ev(a) → xmm0; spill to %xmm1 (via a spill slot or `movss %xmm0,%xmm1`); ev(b) → xmm0; then op with left in xmm1, right in xmm0.
  But ev(a) leaving the result in %xmm0 and then moving to %xmm1 is fine (a register move). And no call can intervene between the move and the use. ✓ So: 
  ```
  ev(a); movss %xmm0,%xmm1 (or movsd); ev(b); <op> %xmm0,%xmm1
  ```
  But careful: if `a` is a memory operand (a local), we could load directly. Keep it uniform.
  For comparisons: `comiss %xmm0, %xmm1` compares xmm1 with xmm0 → sets flags for xmm1 vs xmm0 = left vs right ✓. Then `seta %al` for `>` etc.

Good. Let me write it.

x86 conversions:
- int→float (32-bit int): `cvtsi2ssl %eax, %xmm0`? In AT&T: `cvtsi2ssl %eax, %xmm0` — hmm, the AT&T form is `cvtsi2ssl %eax, %xmm0` meaning xmm0 = (float)eax. The instruction `CVTSI2SS xmm, r/m32` in Intel; AT&T reverses: `cvtsi2ssl %eax, %xmm0`. ✓
- long→float: `cvtsi2ssq %rax, %xmm0`.
- float→int (32-bit): `cvttss2sl %xmm0, %eax` (AT&T: `cvttss2sl %xmm0, %eax`). Hmm, in AT&T the destination register is the first operand? For `CVTTSS2SI r32, xmm` Intel → AT&T `cvttss2sl %xmm0, %eax`. ✓ (operands reversed)
- float→double: `cvtss2sd %xmm0, %xmm0`. double→float: `cvtsd2ss`.
- For char/short: compute at int width and truncate on store/load. Loading a char: `movsbl slot, %eax` (sign-extend byte). Loading a short: `movswl`. For a global char: `movsbl glob, %eax`. ✓
- Storing: int→char: `movb %al, slot`. int→short: `movw %ax, slot`. int→int: `movl`. int→long: sign-extend from eax: `movslq %eax,%rax` then store? Storing an int value to a long slot requires sign extension: `movslq %eax, %rax; movq %rax, slot`. I'll handle in the store path: when storing a value of type S to a location of type L, convert first.

I'll implement conversions as explicit steps: `emit_cvt(Expr *src_value, Type *from, Type *to)`.

To keep the x86 backend manageable, I'll define:
- `ev(e)`: leaves an int value in `%eax` (as a 32/64-bit value per the type) or a float in `%xmm0`.
- `ev_as(e, Type *t)`: evaluates and converts to type t (used for args/assignments).

Let me write the code with a `convert_value(Type *from, Type *to)` emitter that assumes the value is in the "current" location (eax or xmm0) and produces it in the same class register.

Alright, writing. For real this time. Let me produce the final answer text.

I'll write the code and keep the prose short. Let me go.

Let me carefully write the 6502 helper assembly emitters.

`__mul<n>` (n=4,8): computes the product of OPX (n bytes, signed) and OPY (n bytes, signed), truncated to n bytes, into RES (n bytes). As established, the product mod 2^n is the same for signed/unsigned, so:
```
__mul4:
    ; RES = 0 (8 bytes to hold the full 8-byte product? For n=4 we only need the low 4 bytes of the product, but the shift-add algorithm accumulates into a 2n-byte area; we can accumulate into an n-byte area with the top bits discarded via the carry (which we ignore). Let me accumulate into an n-byte RES and ignore overflow — the low n bytes are correct.
```
Algorithm: `RES = 0; for b in 0..8n-1: if (OPY bit b) RES += (OPX << b)`. Implement with:
- `bb` = a copy of OPY (n bytes) shifted right each iteration (to test bit b at iteration b)
- `sh` = OPX shifted left by b (maintained in an n-byte buffer, discarding overflow)
- RES += sh when the bit is set.

Buffers: OPX at ZP $50, OPY at $58, RES at $60, BB at $68, SH at $70. For n=4 and n=8 these overlap differently — I'll define the buffers with fixed base addresses per size: e.g., for n=4: OPX=$50, OPY=$54, RES=$58, BB=$5C, SH=$60. For n=8: OPX=$50, OPY=$58, RES=$60, BB=$68, SH=$70. Since only one size is active at a time within an expression? No! Mixed sizes can occur: `int * long`? The usual arithmetic conversions make both operands the same size for the multiply. So OPX and OPY have the same size n. But different *statements* use different sizes; the buffers can be shared if I define them per-size with the same base addresses and just use different widths. E.g., OPX base = $50 always; for n=4 we use $50-$53, for n=8 $50-$57. Overlapping is fine as long as we don't mix within one operation. But nested expressions could interleave? An operation is atomic (no calls inside for mul... well, `__mul4` is called and clobbers OPX/OPY/RES/BB/SH — but at that point the operands are already materialized into those buffers, and the result goes to RES. Nested expressions inside the multiply operands were evaluated before. ✓ But careful: the *caller* may have live values in ZP value buffers (Z_VBASE region) — those are separate addresses, and the helper only clobbers $50-$7F. I must ensure the ZP value buffers (Z_VBASE..Z_VBASE+depth*8) don't overlap $50-$7F. Let me set Z_VBASE = $10 and cap the depth at 8 → $10..$4F. Then helpers use $50-$7F. And pointer temporaries: I need ZP slots for runtime pointers — those are in the value-buffer scheme? A pointer value lives in a value buffer (2 bytes) — but for dereferencing we need the address in a ZP *pointer* slot for `($ptr),Y` addressing. Hmm: `($50),Y` reads the pointer from $50-$51 — so a pointer slot is just 2 bytes in ZP that we can use as a value buffer. But when we dereference `*p`, we need the pointer value in a ZP word; we can put it in a dedicated pointer slot and use `($slot),Y` addressing. If the pointer value is in a value buffer at $10, we can't use `($10),Y`? Actually yes we can! `($10),Y` = zero-page indirect indexed with the pointer at $10-$11. So if the pointer value occupies bytes $10-$11 of a value buffer, `lda ($10),Y` dereferences it! Nice — no separate pointer slots needed, as long as we keep the pointer in a value buffer and don't clobber it. But nested expressions clobber value buffers... we manage depth carefully: when we need to dereference a pointer held in buffer B, and the sub-expression `*(p + i)` requires evaluating `p + i` (which uses deeper buffers), the pointer value in B must survive. Since deeper buffers are at higher addresses and we don't overwrite B, it survives — unless a call happens. So: for a deref, evaluate the address expression into a deeper buffer, then copy it into... hmm, we need the address in a ZP word to use `($addr),Y`. We can copy the address from the deeper buffer into a dedicated pointer slot. Let me allocate dedicated ZP pointer slots at $78-$7F (4 slots) managed with a stack. Then helpers use $50-$77. Let me lay out:

```
Z_S    = $00   (2)
Z_FP   = $02   (2)
Z_T    = $04   (2)
Z_T2   = $06   (2)
Z_RV   = $08   (8)   return value
Z_VB   = $10   expression value buffers (8 * 8 = $40) → $10..$4F
Z_PTR  = $50   pointer slots (4 * 2 = 8) → $50..$57
Z_HELP = $58   helper scratch: for mul: OPX/OPY/RES/BB/SH... 
```
But OPX/OPY/RES are used by the expression evaluator as operand buffers... Let me define: the expression evaluator keeps values in Z_VB buffers; binary ops materialize operands into dedicated operand buffers. Do I need separate operand buffers, or can I use the value buffers directly? A binary op takes LHS (in buffer at depth d) and RHS (in buffer at depth d+1) and writes the result to buffer at depth d. So the op works on buffers at $10+8d and $10+8(d+1) → I can pass buffer addresses to the op emitter. The helper subroutines, however, need *fixed* addresses (they're emitted once). So the multiply helper must operate on fixed buffers. Solution: for multiply/divide, copy the operands into fixed helper buffers, call the helper, copy the result out. So:
```
Z_HA = $58  (8)   ; helper operand A (dividend/multiplicand)
Z_HB = $60  (8)   ; helper operand B (divisor/multiplier)
Z_HC = $68  (8)   ; helper result (product/quotient)
Z_HD = $70  (8)   ; helper remainder
Z_HX = $78  (1)   ; helper byte counters
```
Then Z_VB $10-$4F, Z_PTR $50-$57, helpers $58-$78, and $79-$FF free. 

Now the helper routines:
- `__m4`: HA(4) * HB(4) → HC(4)  [truncated to 4 bytes]
- `__m8`: HA(8) * HB(8) → HC(8)
- `__d4`, `__d8`: signed divide HA/HB → HC (quotient), HD (remainder)
- `__n4`, `__n8`: negate HA in place

Let me write `__m4` (and generalize the emitter to n):

```
__m4:
    ; clear HC (4 bytes) and SH? we need a buffer for the shifting multiplicand
```
Let me define the multiply algorithm with buffers HA (multiplicand, shifted left each iteration), HB (multiplier, shifted right each iteration), HC (accumulated product). Buffers: HA at $58 (4 bytes for n=4, but for n=8 we need 8 → use $58-$5F for HA (8 bytes), HB at $60-$67, HC at $68-$6F, HD at $70-$77. Then for n=4, HA uses $58-$5B and HB $60-$63 etc. But careful: for n=4, HB at $60 with 4 bytes = $60-$63; for n=8, HB = $60-$67. Overlapping across sizes is fine (different operations).

Multiply emitter (parameterized by n):
```
__mN:
    ; HC = 0 (N bytes)
    ; copy HB? No: we use HB directly, shifting it right (destroying it — acceptable since the operand is consumed)
    ; copy HA into a shifting buffer: we shift HA left each iteration (destroying HA — acceptable)
    lda #0: sta HC+0 ... (N stores)
loop:
    ; test bit 0 of HB
    lda HB+0: and #$01: beq skip
      ; HC += HA  (N-byte add with carry chain)
      clc
      for i: lda HC+i: adc HA+i: sta HC+i
    skip:
    ; shift HB right by 1 (logical): for i=0..N-1: first i=0 with LSR? 
```
Hmm, careful: to shift the N-byte HB right by 1 with a carry chain from the low byte to the high byte, process i=0 first: `lda HB+0: lsr a: sta HB+0` (carry = old bit0 of HB+0); then `lda HB+1: ror a: sta HB+1` (brings the previous carry into bit7) — correct.
```
    ; shift HA left by 1: for i=0..N-1: "lda HA+i: rol a: sta HA+i" with CLC first for i=0
```
Wait, for a left shift we need carry-in = 0 at bit 0 and propagate bit7→next byte's bit0. Processing i=0 upward with ROL: `clt`? Use `clc` before the chain: `clc: lda HA+0: rol a: sta HA+0: lda HA+1: rol a: ...`. ✓

```
    ; decrement bit counter; loop until 8N iterations
    dec Z_BC: bne loop    ; hmm, need "bne" after dec — DEC sets Z. ✓ but we must ensure the counter starts at 8N and we loop 8N times: use "dec" then "bne" with the counter initialized to 8N: after 8N decs we hit 0 → exits. Wait: initialize Z_BC = 8N; loop body; dec → 8N-1; bne → loop... after the 8Nth iteration, dec gives 0 → exit. ✓ (8N ≤ 64 fits in a byte ✓)
    rts
```
Careful: `dec Z_BC` where Z_BC is a ZP byte → `dec $78` (absolute) ✓.

Wait, there's an issue with the bit-testing loop: we test bit 0 of HB at iteration 0, then shift right — so at iteration b we test the original bit b ✓. And HA is shifted left by b at iteration b ✓. 

Signed multiply: not needed (product mod 2^n is the same) ✓.

Divide emitter `__dN` (signed):
```
__dN:
    ; HA = dividend (N bytes signed), HB = divisor
    ; compute signs: 
    ;   Z_SG1 = (HA negative?), Z_SG2 = (HB negative?)  -- use ZP bytes
    lda HA+N-1: bpl L1: ... set Z_S1 = 1 else 0
    ; simpler: store the sign bytes as 0/1 using branches:
    lda HA+N-1
    bpl +
    lda #1
    +sta Z_S1        ; hmm, need labels
```
Let me write it with explicit numeric labels. Using ca65 numeric local labels `.1`? I'll use unique named labels like `_d4L1`. Fine.

Then abs(HA) → HA, abs(HB) → HB (using the negate sequence), then unsigned divide HA/HB → HC (quot), HD (rem), then conditionally negate.

The unsigned divide needs the bit counter and mask table. Let me write `__udivN` inline within `__dN`? Emit a separate `__udivN` routine and have `__dN` call it. Or inline everything into one routine per size. Let me emit one routine `__dN` containing the whole algorithm (with the negate code inline). It'll be ~80 lines of assembly per size. Acceptable.

Unsigned divide core (N bytes, HA=dividend, HB=divisor, HC=quot, HD=rem):
```
    ; clear HC, HD
    ; Z_BIT = N*8-1  (we'll count down)
    ; Z_BC = N*8 (loop counter)
loop:
    ; shift HA left 1 (carry chain, clc first)
    clc
    for i=0..N-1: lda HA+i: rol a: sta HA+i
    ; carry now = old bit7 of HA[N-1] = the next dividend bit
    ; shift HD left 1 with carry-in = that bit:
    for i=0..N-1: lda HD+i: rol a: sta HD+i
```
Hmm wait: the first ROL of HD+0 uses the carry left over from the HA chain — which is exactly the extracted bit ✓. But then the HA chain also left a carry from its last byte; we use it for HD+0 ✓. But careful: the HA chain's carry-out (after HA+N-1) is old bit7 of HA[N-1] ✓. 

But there's a subtlety: the HA chain shifts HA left by 1 each iteration, so after 8N iterations HA is 0 — fine.

```
    ; if HD >= HB then HD -= HB and set the quotient bit
    sec
    for i=0..N-1: lda HD+i: sbc HB+i: sta HD+i
    bcs keep        ; carry set = no borrow = HD >= HB
      ; add HB back
      clc
      for i=0..N-1: lda HD+i: adc HB+i: sta HD+i
    keep:
```
Hmm, careful: after the SBC chain, the carry indicates no-borrow (carry=1 means HD >= HB). If carry=1 we keep; else we add back. So `bcs keep` jumps when carry=1 → keeps. ✓ Wait, `BCS` branches if carry set → yes, keep. ✓

```
    ; set the quotient bit for bit position Z_BIT
    lda Z_BIT: and #$07: tax
    lda Z_BIT: lsr a: lsr a: lsr a: tay
    lda HC: ... we need HC+Y: "lda HC,Y"? HC is a ZP constant → "lda HC,y" → zero-page indexed. But HC for N=4 is at $68 and Y ranges 0..3 → $68..$6B ✓ (no page wrap since we're in page 0 and $68+7 < $100) ✓
       ora MASKS,x
       sta HC,y
    dec Z_BIT: bne? 
```
Careful with the loop termination: Z_BIT goes from N*8-1 down to 0; when it reaches 0 we still need to process bit 0, then exit. Use a separate loop counter Z_BC = N*8 and `dec Z_BC: bne loop`? Initialize Z_BC = N*8; each iteration dec → after N*8 iterations it's 0 → exit ✓. And Z_BIT is decremented separately. But careful: `dec Z_BIT: bne` would exit when Z_BIT hits 0, skipping the last bit. So use Z_BC for the loop count and dec Z_BIT inside. But Z_BIT reaching 0 must still be processed: with Z_BC controlling the loop, we process Z_BIT = N*8-1 ... 0 → N*8 iterations ✓.

Setting Z_BIT/Z_BC each time: `lda #N*8-1: sta Z_BIT` etc. But `lda #imm: sta Z_BIT` — for values ≤ 255 ✓ (N*8 ≤ 64).

Mask table: `.byte $01,$02,$04,$08,$10,$20,$40,$80` in ROM; `ora MASKS,x` → absolute,X? MASKS is in ROM (a label in the data/code segment) → `ora MASKS,x` assembles as absolute,X (3 bytes) ✓.

Hmm, `TAX` then `ora MASKS,x`: fine. But careful: `lda Z_BIT: and #$07: tax` — `and` sets flags but TAX doesn't affect flags; then `lda Z_BIT: lsr a: lsr a: lsr a: tay` ✓.

Then the sign corrections for the signed divide:
```
    ; quotient sign: negate HC if (S1 != S2)
    lda Z_S1: eor Z_S2: bne negate_hc
    ; remainder sign: negate HD if S1
    lda Z_S1: beq done
negate_hc: ...
```
Let me write:
```
    lda Z_S2
    eor Z_S1
    beq noqneg
    <negate HC (N bytes)>
noqneg:
    lda Z_S1
    beq done
    <negate HD (N bytes)>
done:
    rts
```
Negate N bytes: `sec: for i: lda buf+i: eor #$FF: adc #0: sta buf+i`. But careful: `eor #$FF` doesn't affect flags, `adc #0` adds carry ✓ with SEC before the loop ✓.

Hmm, one problem: negating HC in place — but HC is used as the destination; fine.

Also, division by zero: undefined; we could add a check but skip (or trap with an illegal opcode / BRK). I'll add a check that calls a trap? Skip; document.

OK. Now let me write everything.

Let me also handle the `%` operator → remainder = HD.

Alright. Let me write the final code. I'll write it now, for real, in the answer. I'll try to be concise but complete. Let me allocate effort: the 6502 backend and x86 backend are the biggest.

I'm going to write the answer now. I'll include a note about limitations at the end.

Let me write the code files.

(Writing...)

For `sema.c`, key functions:

```c
static Scope *cur;  /* current scope */
static Sym *lookup(Scope *s, const char *name);
static Sym *declvar(const char *name, Type *t, int isglobal);
```

Function table: a global list of Func.

Let me write the parser to produce a list of top-level items (declarations and function definitions), then sema processes them in two passes (collect prototypes/definitions, then check bodies) — simpler: process sequentially, and require prototypes before use (with implicit... no, require declaration). I'll do a pre-pass that registers all top-level functions and globals, then a second pass that checks bodies. That allows forward references.

Let me write it.

OK writing the answer now. Final.

One more: for `while` loops on the 6502, structure:
```
Ltop:
   <cond>            ; sets flags
   <branches to Lend>
   <body>
   jmp Ltop
Lend:
```
And for `do..while`:
```
Ltop:
   <body>
Lcond:
   <cond>
   <branches to Lend>
   jmp Ltop
Lend:
```

For the branch helpers: `branch_false(cond, label)` emits 1-2 branches; `branch_true(cond, label)` similar. I'll implement:
```c
static void cmp_flags(Expr *e);  /* e is a comparison or a value; sets 6502 flags for e's truth */
```
Hmm, for a value condition (`while (p)`), the truth test is `p != 0`. I'll emit the compare against a zero buffer. Let me define:
```c
static void cond_test(Expr *e, int *nbranches?) 
```
Let me define two functions:
```c
static void branch_when(Expr *e, const char *label, int when); /* when: 1 = branch if e is true, 0 = branch if e is false */
```
Implementation: if e is a comparison binop (O_EQ..O_GE), emit the compare (setting flags) and then emit the appropriate branch(es) based on the operator and `when`. If e is not a comparison, treat it as `!= 0`: emit a compare of the value against zero and branch on NE (or EQ).

For the comparison operators, using the flag states (C=1→LT, C=0&Z=1→EQ, C=0&Z=0→GT):
- `<` true: C=1 → branch: BCC (when=1) / BCS (when=0)
- `>` true: C=0 → but C=0 covers EQ too. So for `>` we need C=0 and Z=0. Branch-if-true needs 2 tests. Let me implement with a small helper that emits the needed branch sequence for a given (op, when):
  - For op `<`: branch-if-true = BCC; branch-if-false = BCS.
  - For op `>`: true = (C=0,Z=0): branch-if-true = `beq Lend`? no. Let's think: we want to branch when the condition holds. For `>` we branch when C=0 and Z=0. There's no single 6502 branch for that. Options: branch when Z=1 (EQ) → that's the opposite; or branch when C=1 → LT. Hmm. We can do: `bcc Ltrue` for `<`... For `>`: invert by swapping the operands! `a > b` ⟺ `b < a`. So emit the compare with the operands swapped for `>` and `>=`. Then:
    - `>` ⟺ swap → `b < a` → branch-if-true = BCC (on the swapped compare) ✓
    - `>=` ⟺ `b <= a` → `<=` needs the two-test approach.
    - `<=` ⟺ `!(a > b)` ⟺ `!(b < a)` → branch-if-false = BCS (on the swapped compare) ✓
    So with operand swapping, `<`, `>`, `==`, `!=` all map to single branches. And `<=`, `>=` map to "branch-if-false = BCS on swapped" / "branch-if-false = BCC on unswapped"? Let's define for `<=`: true ⟺ not(a > b) ⟺ not(b < a). Using the swapped compare (B vs A): `b < a` is tested by BCC (C=1). So `a<=b` true ⟺ NOT(C=1) ⟺ C=0. Branch-if-true when C=0 → but C=0 also includes EQ (where `<=` is true too!) — wait: for `a <= b`, the true cases are LT and EQ. LT gives C=1 on the *unswapped* compare; EQ gives C=0,Z=1. So on the *swapped* compare (comparing B vs A): LT(a<b) becomes C=0 (since B>A), EQ stays C=0,Z=1. So `a<=b` true ⟺ (C=0 and Z=1) or (C=0 and Z=0) = C=0! Because both LT and EQ of the original have C=0 in the swapped compare, and GT (C=1 in swapped) is false. ✓ So `a<=b` ⟺ C=0 in the swapped compare → branch-if-true = BCS? No: branch when C=0 → `bcc`? `BCC` branches when C=0 ✓. 
    Hmm wait, I need to double check: in the swapped compare we compare B vs A. The flag states: C=1 → B<A; C=0,Z=1 → B==A; C=0,Z=0 → B>A.
    - `a<=b` true ⟺ a<b or a==b ⟺ (in swapped terms) B>A or B==A ⟺ C=0 ✓ → branch-if-true = BCC.
    - `a>=b` ⟺ a>b or a==b ⟺ (swapped) B<A or B==A ⟺ C=1 or Z=1. Two tests, or use the unswapped compare: for the unswapped (A vs B): a>b → C=0,Z=0; a==b → C=0,Z=1; a<b → C=1. So `a>=b` true ⟺ not(C=1) ⟺ C=0 → branch-if-true = BCC. Oh nice — but that's the same as `<`... no: for the unswapped compare, `<` true ⟺ C=1 → branch-if-true = BCS?? 

    I'm confusing myself. Let me redo cleanly. Define a helper that, given the comparison operator and desired branch sense, emits the compare plus branches. Let me define the canonical compare as: compare A (left) with B (right), producing flags per the standard `CMP` semantics of the last executed byte comparison: after `LDA A_i: CMP B_i`, the flags reflect A_i vs B_i (unsigned). For the multi-byte case we scan from the top byte down and stop at the first difference. Result: C=1 ⟺ A<B (unsigned for that byte pair, which correctly determines the overall unsigned order); Z=1 ⟺ all bytes equal.
    For a *signed* comparison we flip bit 7 of the top bytes before comparing, making the unsigned comparison of the flipped values equivalent to the signed comparison of the originals.
    So after the compare: (C,Z) ∈ {(1,0): A<B, (0,1): A==B, (0,0): A>B}.
    Branch instructions:
    - A<B ⟺ C=1 → `BCC` branches when C=0. So branch-if-(A<B) = `BCS`? No: BCS = branch if carry set = branch if C=1 ✓. So "branch if A<B" → `BCS`. Hmm, that's confusing but correct: BCS branches when C=1, and C=1 means A<B. OK.
    - A==B ⟺ Z=1 → `BEQ` ✓
    - A>B ⟺ C=0,Z=0 → need a compound test. But note A>B ⟺ !(A<=B) and A<=B ⟺ (C=1 or Z=1). So branch-if-(A>B) = branch when C=0 and Z=0. Two branches: `BCS Lfalse`?? We want to branch when A>B. Equivalent: branch-to-false when A<=B, i.e., when C=1 or Z=1 → emit `BCS Lfalse` and `BEQ Lfalse` (two branches) — or since Z and C are mutually exclusive-ish (Z=1 implies C=0), we can use... Let me just emit up to 2 branches; it's cheap.
    
    So a general rule: for a comparison op with operands (A,B), the "true" set is a subset of {(1,0),(0,1),(0,0)}:
    - `<`: {(1,0)} → single branch `BCS` (branch if C=1)
    - `>`: {(0,0)} → complement is {(1,0),(0,1)} → branch-if-false = `BCS` + `BEQ`; but we want branch-if-true... 
    Let me define the interface as `emit_test(op, label, sense)` where sense=1 means "jump to label if the condition is true" and sense=0 means "jump if false". I'll implement by computing which flag combos make the condition true and emitting branches:
      - If the true set is exactly one state, emit one branch.
      - If the true set is {(1,0),(0,1)} (= `<=`), emit... we need "branch if C=1 or Z=1" = two branches to the same label: `BCS L: BEQ L:` ✓ (both jump to L).
      - If the true set is {(0,0)} (= `>`), that's "C=0 and Z=0" — branching to L when both are clear requires the complement: jump to Lfalse when C=1 or Z=1. So for sense=1 with true-set {(0,0)}, I can't do it directly with a single branch. Solution: use the *negated* comparison! `a > b` ⟺ `b < a` — i.e., emit the compare with swapped operands and treat it as `<`. Similarly `a >= b` ⟺ `b <= a`. So I'll normalize: for `>` emit the compare as (B,A) with op `<`; for `>=` emit the compare as (B,A) with op `<=`. Then only three cases remain: `<`, `<=`, `==`, `!=`:
        - `<` true = {(1,0)} → `BCS L` (sense=1) / no branch needed for sense=0? For sense=0 (jump if false) we'd need "C=0" → `BEQ L`? No: false means C=0 which includes EQ. Hmm, for sense=0 with `<`: jump to L when the condition is false, i.e., when (C,Z) ∈ {(0,1),(0,0)} = C=0 → `BEQ L` won't work (Z=1 only covers EQ; GT has Z=0 → `BNE` covers GT but not EQ... ugh).
          So: for `<`, branch-if-false needs "C=0" which spans two states → two branches: `BEQ L: BNE L:`? That's silly (BEQ then BNE covers everything). Hmm: C=0 states are (0,1) and (0,0). A branch taken when C=0: `BCC L` branches when C=0! Yes — `BCC` = branch if carry clear = C=0 ✓. 
          Oh wait, I mixed up: BCS = branch if carry set (C=1), BCC = branch if carry clear (C=0). And our C=1 means A<B. So "branch if A<B" = `BCS` ✓, "branch if A>=B" = `BCC` ✓. And for `==`: `BEQ`/`BNE` ✓. And for `!=`: `BNE`/`BEQ` ✓.
        So after normalization (`>`→swap+`<`, `>=`→swap+`<=`), we need:
        - `<`: true ⟺ C=1 → sense=1: `BCS L`; sense=0: `BCC L`
        - `<=`: true ⟺ C=1 or Z=1 → sense=1: `BCS L: BEQ L:`; sense=0: true-set false = {(0,0)} → branch when C=0 and Z=0 → `BCC`? No, BCC branches when C=0 regardless of Z, which includes EQ (where `<=` is true). Hmm: for `<=`, false ⟺ A>B ⟺ (C=0,Z=0). Two conditions → two branches: `BNE L: BEQ L:`? That covers Z=0 or Z=1 = everything. Bad. 
          Hmm, the issue: (0,0) can't be tested by a single branch, and its complement {(1,0),(0,1)} = C=1 or Z=1 requires two branches (BCS + BEQ) which is fine for sense=1 but for sense=0 we need the complement test = (C=0 AND Z=0), which needs... two branches can only OR the conditions. AND requires either a compound test or restructuring.
          Solution: for sense=0 with `<=`, emit the branches for the *false* case using the fact that false = (C=0,Z=0): we can't OR two ANDs. But we can invert the branch structure: instead of "jump if false → Lfalse", use "jump if true → Ltrue" and fall through. Since I control the loop/if structure, I can always arrange to use the "branch if true" form! For `if (c) A else B`: if the "branch if true" form is available (a single BCS/BCC/BEQ/BNE or the OR-of-two form), we can emit `branch_if_true(c, Lthen)` and then fall through to the else code. For `while (c) body`: emit `branch_if_true(c, Lbody)`? No — for a while loop we need to jump to the end when false: 
          ```
                branch_if_false(c, Lend)
                body
                jmp Ltop
          Lend:
          ```
          or equivalently:
          ```
          Ltop: branch_if_false(c, Lend) ...
          ```
          Alternatively structure the while loop as: 
          ```
                jmp Ltest
          Lbody: body
          Ltest: branch_if_true(c, Lbody)
                ...end
          ```
          Hmm, `branch_if_true(c, Lbody)` for `<=` requires the two-branch OR form (BCS + BEQ) — that works! Both branches jump to Lbody. ✓ So for while loops, using the "branch if true" form works for all our ops (since the true sets are always expressible as an OR of single-flag conditions: `<`→C=1, `<=`→C=1|Z=1, `==`→Z=1, `!=`→!(Z=1)=Z=0 which is a single condition BNE, `>`→ normalized to `<` on swapped operands ✓).
          
          Wait, `!=` true ⟺ Z=0 → `BNE` ✓ (single). And what about unordered? No floats on 6502. ✓
          
          So all conditions can be handled with the "branch if true" form (1 or 2 branches). For `if (c) A else B`, emit `branch_if_true(c, Lthen)` then the else code then `Lend`. But the true-set for `>` normalized to a swapped `<` — the operand swap means emitting the compare with A and B swapped, which is fine (just materialize in the other order).
          
          So: `emit_cond_true(Expr *e, const char *label)` emits code that jumps to `label` when `e` is true. For a non-comparison condition (a value), treat it as `!= 0`: compare the value against a zero buffer and `BNE label`. ✓

          For `&&` and `||`, use the same helper:
          - `a && b`: `emit_cond_false?` — using branch_if_true: `if a then evaluate b and branch_if_true(b, Ltrue)`. Structure:
            ```
            <a is comparison?> 
            ```
            Hmm, with only a "branch if true" primitive, `&&` needs: if a is false, skip to false. Using branch_if_true we can't easily do that... but we can restructure: for `&&`, the false case is the "fall through" path:
            ```
            ; a && b
            <test a>; branch_if_false? 
            ```
            Ugh. Let me provide BOTH primitives and handle the AND-of-two-negative-conditions problem by noting: for `&&`, the condition is false when either operand is false. The false sets: for `<`, false = C=0 (single branch BCC ✓). For `<=`, false = (C=0,Z=0) — AND of two conditions. So `a<=b && ...` would need an AND test. 
            Solution: normalize `<=` as `!(a > b)` = `!(b < a)`: so `x <= y` false ⟺ `x > y` ⟺ `y < x` ⟺ (in the swapped compare) C=1. So the false set for `<=` is expressible as C=1 in the swapped compare → `BCS Lfalse` ✓. Similarly, `>=` false ⟺ `a < b` (unswapped) → C=1 → BCS ✓. And `<` false = C=0 → BCC ✓. And `==` false = Z=0 → BNE ✓; `!=` false = Z=1 → BEQ ✓.
            So with the right operand order per operator, both primitives are single branches:
            - op `<` (operands A,B): true: C=1 (BCS); false: C=0 (BCC)
            - op `<=` → implement as swapped `<` (B vs A): true: C=1 (BCS on swapped); false: BCC on swapped
            - op `>` → swapped `<`: same as `<=` case
            - op `>=` → swapped `<=`: true: C=1; false: BCC (on swapped)
            - op `==`: true: Z=1 (BEQ); false: BNE
            - op `!=`: true: BNE; false: BEQ
            So the pattern: for `<` and `>=` (non-swapped): true=C=1. For `<=`,`>`: swapped compare, true=C=1. For `==`: Z=1. For `!=`: Z=0.
            So: after emitting the compare (with the possibly-swapped operand order), the branch for "true" is `BCS` for relational ops and `BEQ`/`BNE` for equality ops. And "false" is the complement. 
            So all conditions are single-branch! And `&&`/`||` work with the standard short-circuit structure using these primitives.
            
            So I need `emit_cond(Expr *e, const char *label, int sense)` where sense=1 → jump to label if true, sense=0 → jump if false. Implementation:
            - If e is a comparison binop: determine the operand order (swap for `>`/`<=`... wait, for `>` we swap to get `b < a`; for `<=` we swap to get `b >= a`?? Let me redo: `a <= b` ⟺ `b >= a`. Hmm, that's `>=`, not `<`. Let me use: `a <= b` ⟺ `!(a > b)` ⟺ `!(b < a)`. So the *true* condition of `a<=b` is the *false* condition of `b<a`. So if I emit the compare as (B, A) with the relational test `<`, then the "true" flags (C=1) correspond to `b < a` which is the *negation* of `a<=b`... no: `b < a` ⟺ `a > b` ⟺ NOT(a <= b) (for non-NaN). So `a<=b` true ⟺ `b<a` false ⟺ C=0 → branch-if-true = BCC. 
              OK so the rule: for `<=`, emit the compare with operands swapped (B vs A) as a `<` test, and the branch polarity is inverted. Similarly `>` ⟺ swap and invert.
              Let me define it concretely in code:
              ```
              /* returns the branch mnemonic for "true" */
              if (op is O_LT) { order = (A,B); trueBranch = "bcs"; }
              if (op is O_GE) { order = (B,A)?? }
              ```
              Simpler: handle each op explicitly:
              - O_LT: compare (A,B); true ⟺ C=1 → "bcs"; false → "bcc"
              - O_GT: compare (B,A); true ⟺ C=1 → "bcs"; false → "bcc"
              - O_LE: compare (B,A); true ⟺ C=0 → "bcc"; false → "bcs"
              - O_GE: compare (B,A); true ⟺ C=0 → "bcc"; false → "bcs"
                Check: `a >= b` ⟺ `b <= a` ⟺ NOT(b > a) ⟺ NOT(a < b)... hmm let me verify: `a >= b` ⟺ `b <= a`. And `b <= a` ⟺ NOT(b > a) ⟺ NOT(a < b)? No: `b <= a` is true when b<a or b==a. Using the compare (B,A) with a `<` test: C=1 means B<A i.e. b<a. But `b<=a` also includes b==a. So `a>=b` true ⟺ (b<a) or (b==a) ⟺ NOT(b>a) ⟺ C=0 in the (B,A) compare? In the (B,A) compare: C=1 ⟺ B<A; C=0,Z=1 ⟺ B==A; C=0,Z=0 ⟺ B>A. So C=0 covers both B==A and B>A. But `a>=b` ⟺ B<=A ⟺ (B<A or B==A) = NOT(B>A). Hmm, "NOT(B>A)" is C=0 or Z=1... Since (C=1 ⟺ B<A) and (C=0,Z=1 ⟺ B==A) and (C=0,Z=0 ⟺ B>A): the set {B<A or B==A} = {(1,0),(0,1)} which is NOT expressible as a single flag test! Because C=0 includes both (0,1) and (0,0).
                
                Argh. OK so `>=` and `<=` genuinely need a 2-state test in one direction. Let me look again:
                - `{(1,0)}` = "less" → BCS ✓ (single)
                - `{(0,1)}` = "equal" → BEQ ✓
                - `{(1,0),(0,1)}` = "less or equal" → BCS+BEQ (two branches, OR) ✓ for branch-if-true
                - `{(0,0)}` = "greater" → complement is {(1,0),(0,1)} → so branch-if-false = BCS+BEQ; but branch-if-true requires an AND.
                So: "less or equal" is expressible as branch-if-TRUE (OR of two), but not as branch-if-FALSE with a single OR. And "greater" = complement.
                So the available primitives: for each op, we can emit either branch-if-true (as an OR of conditions) or branch-if-false (as an OR of conditions), whichever is an OR-expressible set:
                - `<`: true-set {(1,0)} OR-expressible ✓; false-set {(0,1),(0,0)} = C=0 ✓ OR-expressible as BCC ✓. Both fine.
                - `<=`: true-set {(1,0),(0,1)} ✓ (two branches); false-set {(0,0)} ✗ (AND).
                - `>`: true-set {(0,0)} ✗; false-set ✓.
                - `>=`: true-set {(1,0),(0,1)}... let me compute: `a>=b` ⟺ a>b or a==b ⟺ {(0,0),(0,1)} = Z=0 ✓ (BNE). 
                  Oh nice: `>=` true-set = {GT, EQ} = Z=0 → single BNE ✓. And `<=` true-set = {LT, EQ} = C=1 or Z=1 → two branches ✓. And `<` = {LT} → BCS. And `>` = {GT} → needs Z=0 and C=0 → but note {GT} = complement of {LT,EQ} = complement of (Z=0)... no: {LT,EQ} = C=1 or Z=1; its complement is C=0 and Z=0 = {GT} ✓. So `>` false-set = {LT,EQ} which is OR-expressible (BCS+BEQ), and `>` true-set = {GT} = AND → not OR-expressible. So for `>` use branch-if-false.
                So each op has at least one OR-expressible sense:
                - O_LT: true via BCS
                - O_LE: true via BCS+BEQ (or use BNE? no) — two branches
                - O_GT: false via BCS+BEQ
                - O_GE: true via BNE
                - O_EQ: true via BEQ; false via BNE
                - O_NE: true via BNE; false via BEQ
                So I'll implement `emit_cond(e, label, sense)` where sense ∈ {TRUE, FALSE}, choosing the OR-expressible direction and adjusting the control flow accordingly. But the caller needs to know which sense was used! E.g., for `if (c) A else B`, if I can only branch-if-false for `>`, then I must emit `emit_cond(c, Lelse, FALSE)` and then put A in the fall-through path... but then the else block would execute in the fall-through. Restructure: 
                ```
                <cond>
                b<cc> Lelse      ; if false, skip the then-block
                <A>
                jmp Lend
                Lelse: <B>
                Lend:
                ```
                This works if I have branch-if-false. And for branch-if-true-only ops I'd need the inverse structure. To keep it uniform, let me implement `emit_cond` to always provide the "jump to label" with the correct polarity by emitting the necessary branches, and have the *statement* generators use a canonical structure that works for either polarity. The simplest uniform approach: normalize every condition into one of two canonical forms by pushing the negation into the operator:
                - Use "branch if false" everywhere, where the false-sets are:
                  - `<` false: C=0 → BCC ✓ (single)
                  - `<=` false: {(0,0)} ✗
                  Hmm.
                Alternatively normalize `<=` and `>=` away by rewriting at the semantic level: `a <= b` → `!(a > b)` → and `>` → ... this recursion doesn't terminate nicely.
                
                Cleanest: implement `emit_cond(e, label, sense)` returning which sense was achievable, and have callers use a helper `emit_cond_branch(Expr *e, const char *label)` that emits the *false* branch by constructing the negated condition expression! I.e., for `if (c) A else B`, emit `emit_cond_false(c, Lelse)` where emit_cond_false builds the negation internally: for `a>b`, the negation is `a<=b`... whose false-set is {(0,0)} — infinite regress.

                OK, pragmatic solution: implement the branch emission with a *flag-normalizing preamble*. I.e., after emitting the compare, if the needed sense isn't directly available, emit a tiny flag-fixup that converts the flags into the canonical form. E.g., to get "branch if A>B" we can do: `bcs Lfalse: beq Lfalse`? That's two branches jumping to the same label — that's an OR of conditions (C=1 or Z=1) which equals {LT,EQ} = the FALSE set of `>`. So for `>` with sense=FALSE we can use two branches ✓. And for `>` with sense=TRUE we need {GT} = AND → instead, use the structure "branch if false" and swap the blocks. So the rule: implement `emit_cond_false(e, label)` for all ops (each OR-expressible):
                - O_LT: false = C=0 → `bcc`
                - O_LE: false = {GT} = (C=0,Z=0) → AND ✗ !!
                
                Grr. `<=` false = {GT} which is the AND-set. So for `<=` we must use sense=TRUE (OR-expressible via two branches). And for `>` we must use sense=FALSE.
                
                So the polarity depends on the operator. Solution: the condition emitter returns the polarity it used, and the caller adapts. To avoid caller complexity, I'll introduce a normalization step in the *semantics*: rewrite conditions into a canonical form. Specifically, define a function `norm_cond(Expr *e)` that returns a "canonical comparison" plus a polarity flag. Hmm, but `&&`/`||` complicate it (De Morgan).
                
                Alternative pragmatic solution: **emit the comparison result as a value** (0 or 1) in a buffer, and test the value with a generic "nonzero" test. I.e., avoid flag-based conditions entirely: compute each comparison into a 1-byte value (0/1) using branches, then the condition test is "value != 0" which is a single well-defined test. Cost: a few extra instructions per comparison, but simplicity and uniformity. Let me do that!
                
                Specifically: `eval_bool(Expr *e)` leaves 0 or 1 in a ZP byte (or the low byte of a value buffer). Implementation for a comparison: emit the compare (setting flags) and then materialize the boolean:
                ```
                lda #0
                b<cc> L1
                lda #1
                L1: sta Z_BOOL
                ```
                where `<cc>` is the branch for "true" — which we know how to emit for each op using the OR-of-conditions form... but the problem was the AND-set for the true direction of `>`. To materialize a boolean we need "branch if true" (to set the value to 1) or "branch if false" (to leave 0). For `>` we need the false-branch which is OR-expressible ✓. For `<=` we need the true-branch which is OR-expressible ✓. So:
                - materialize boolean via branch-if-true for ops where the true-set is OR-expressible (`<`, `<=`, `>=`, `==`, `!=`), via branch-if-false for `>`. 
                So: 
                  - `<`: `lda #0; bcs L1; lda #1; L1: sta Z_BOOL`  — wait, `bcs` = branch if C=1 = LT = true. If true, we want the value 1. With the pattern `lda #0; b<cond> L1; lda #1; L1:` the value is 1 when the branch is NOT taken. So the branch must be the *false* condition. For `<`, false = C=0 → `bcc`. So: `lda #0; bcc L1; lda #1; L1: sta Z_BOOL` ✓.
                  - `<=`: true = C=1 or Z=1 → use branch-if-true: `lda #0; bcs L1; beq L1?` no. Pattern for branch-if-true: `lda #1; b<true-cond> L1; lda #0; L1:` — the value is 1 unless a branch is taken... Let me define two patterns:
                    P1 (jump-if-false): `lda #0 / bF L1 / lda #1 / L1:` → value = 1 if no branch taken.
                    P2 (jump-if-true): `lda #1 / bT L1 / lda #0 / L1:` → hmm, that gives value 0 if no branch taken. Let me define P2 as: `lda #0 / (nothing)`... 
                    Let me think: for a condition whose true-set is OR-expressible as branches to a label L: emit `lda #1; bT L1; lda #0; L1: sta bool`? Then when the branch is taken (true), A=1 is loaded but then we jump over `lda #0` to L1 where we store... we need the store after L1. So: `lda #1: bT Lstore: lda #0: Lstore: sta Z_BOOL` — wait, the `bT` branches to Lstore which is where `sta Z_BOOL` is; the fall-through path loads 0 then falls into Lstore and stores 0. So the taken branch stores 1 ✓ and the fall-through stores 0 ✓. But the taken branch jumped over `lda #0` — correct, A still holds 1 ✓. 
                    So: for jump-if-true conditions: `lda #1 / bT L / lda #0 / L: sta Z_BOOL`. Hmm, but if the branch is taken we jump to L and store A=1 ✓; if not taken we execute `lda #0` then fall to L and store 0 ✓. 
                    And for jump-if-false: `lda #0 / bF L / lda #1 / L: sta Z_BOOL` ✓ (taken branch stores 0; fall-through stores 1).
                    Both need the label; fine.
                  So for each op I choose whichever direction is OR-expressible:
                    - O_LT: false = C=0 → `bcc` (jump-if-false pattern) ✓
                    - O_LE: true = C=1|Z=1 → jump-if-true pattern with `bcs`+`beq` ✓
                    - O_GT: false = {LT,EQ} = C=1|Z=1 → jump-if-false with `bcs`+`beq` ✓
                    - O_GE: true = Z=0 → `bne` ✓
                    - O_EQ: true = Z=1 → `beq` ✓
                    - O_NE: true = Z=0 → `bne` ✓
                  For non-comparison conditions (a value): true ⟺ value != 0. Compare the value's bytes against zero: emit `lda #0 / cmp`? To test nonzero, OR all bytes then `bne`. Using the compare machinery against a zero buffer: `lda Z_BOOLSRC...`. Simpler: emit `lda v+0: ora v+1: ... : bne L`? For a value of width n, test all n bytes: `lda v+0` then `ora v+i` for i≥1 then test with `bne`/`beq`. Then use the jump-if-true or jump-if-false pattern. Since a nonzero test is symmetric (both senses OR-expressible), pick jump-if-false: `lda #0 / beq L1 / lda #1 / L1: sta Z_BOOL`? Hmm, we need the *value* test's flags: after ORing the bytes, Z=1 iff zero. For "true = nonzero": jump-if-false = `beq`. So: `lda #0: beq L1: lda #1: L1: sta Z_BOOL` ✓.
                  But careful: for a *signed* comparison of multi-byte values against zero, using the unsigned compare against 0 is fine (zero test is sign-agnostic) ✓.
                
                Then conditions in control flow become: evaluate the condition into Z_BOOL (0/1) and test it with a generic branch on the boolean. That's uniform and simple, at the cost of ~4-6 extra instructions per condition. I'll take it. Actually, I can special-case: when a comparison condition is used directly in an `if`/`while`, I could emit the flags directly, but uniformity wins. Let me do the uniform "bool value" approach but with a small optimization: `emit_bool(Expr*)` produces the 0/1 in ZP `Z_BOOL`, and `test_bool()` emits the branch. For `&&`/`||` short-circuit, use the bool tests.

                Good, this resolves the 6502 condition problem cleanly.

Hmm, but this makes the generated code slower. It's fine for a reference compiler; I'll note it.

OK, now I'm confident. Let me write the code.

For the x86 backend, conditions: use flags directly with setcc → 0/1 values, uniform. Easy.

Let me write everything now. Final answer.

I'll write the code now in the response. Let me be organized and produce it.

Given the extreme length, I'll write reasonably compact code. Here goes.

Let me write the final code, file by file, and double-check consistency of names.

Common header (ccm.h) — as drafted above, plus function prototypes:
```c
void lex(const char *fname);
void parse(void);
extern Stmt *g_top;  /* linked list of top-level items */
void semanalyze(void);
```

I'll have the parser produce a list of top-level `Stmt`s: S_DECL for global declarations and a special kind for function definitions. Let me add a top-level structure:
```c
typedef struct Item { struct Item *next; int isfunc; Func *f; Sym *syms; int nsyms; Type **types; ... } Item;
```
Simpler: the parser fills a global array of top-level items:
```c
typedef struct Top { struct Top *next; Func *fn; Sym *sym; Expr *init; int isdecl; } Top;
```
For a global declaration with multiple declarators, I'll expand into multiple Top entries (one per variable). And function declarations (prototypes) produce a Top with isfunc and no body.

Let me define:
```c
typedef struct Top {
    struct Top *next;
    Func *fn;        /* function declaration/definition */
    Sym *gvar;       /* global variable (if isdecl) */
    int isdecl;
} Top;
extern Top *tops;
```
For a global variable declaration `int a, b[4];` → two Top entries with isdecl and gvar pointing to the Sym (which has the type and initializer Expr).

Sema then: pass 1 registers all functions (prototypes + definitions) and globals; pass 2 fills in bodies.

OK writing.

Let me write the final code. I'll now produce the response.

Note: I must also handle `sizeof`. `sizeof(T)` — we don't parse type names in sizeof (that'd need a type parser). Support `sizeof expr` only. Good enough.

Let me write.

Also: implicit int? No. Require explicit types.

Let me write the code.

Final check on the 6502 "value buffer" depth: I'll compute `f->maxdepth` in sema and allocate ZP accordingly, emitting a check. The ZP map will be generated with the actual depth.

Let me write out the code.

I'll write the answer now — for real. I'll keep prose minimal.

Let me think about how the generated 6502 file looks overall:

```
; Generated by ccm
        .include "targetdef.inc"?  no
; ---- zero page map ----
Z_S       = $00
...
        .segment "CODE"? 
```
I'll emit no segments (let the user's linker place it) — but ca65 requires segments for some targets. I'll emit `.segment "CODE"` guarded? Let me just emit plain directives and note that the user may need to wrap it in a segment. Hmm, for ca65 with the standard cc65 config, code goes in `.segment "CODE"`. I'll emit `.segment "CODE"` at the top and `.segment "RODATA"`/`"DATA"`/`"BSS"` for data. And zero page via `.segment "ZERO_PAGE"?` Hmm, ca65 has a "ZERO_PAGE" segment in some configs. I'll emit the ZP definitions as constants and not emit ZP-reserved storage (the user must reserve it, or I emit `.res` in a segment). Let me emit:
```
        .segment "ZERO_PAGE"? 
```
Hmm, cc65's default zero page usage conflicts. I'll emit the ZP map as constants and add a comment telling the user to reserve that range, plus optionally emit `.res` in a "ZP" segment guarded by a flag `-z`? Keep it simple: emit the constants and a comment; document that the user must ensure the ZP range is free (or reserve it in their linker config). Actually, I can emit:
```
        .segment "CPPZP"     ; custom segment for the compiler's zero page use
        .res 128
        .segment "CODE"
```
Hmm, if the segment doesn't exist in the linker config, ca65 errors. I'll make it optional via a flag, defaulting to just constants + a comment. Let me emit the ZP definitions and a note. I'll keep it simple: emit the constants, and if `-zpres` is given, emit a `.res` block in a segment named `ZP`. Hmm, too many knobs. I'll just emit the constants and document.

OK writing the answer NOW.

Let me write it all out. I'll do my best.

For the x86 target I'll emit:
```
        .text
        .globl main
main:
        pushq   %rbp
        movq    %rsp, %rbp
        ...
        .section .rodata
.Lstr0: .ascii "..."
        .section .bss / .data for globals
        .section .note.GNU-stack,"",@progbits
```

Alright. Writing.

I'll write the code now and keep it as correct as I can.

Let me write the answer.

(Note: I'll include a `--help`, `-t` flags, etc.)

Let me finally write. I'll produce the response with the code.

For length management, I'll write the 6502 backend fully but tersely, and the x86 backend similarly.

Let me go.

Actually, one simplification for the x86 backend: I'll represent memory operands as strings built with `xf()`, and use a small number of helper functions. Let me write it.

Writing the final answer now.