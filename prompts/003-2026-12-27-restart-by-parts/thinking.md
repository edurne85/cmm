The user wants a detailed plan for a C-- compiler project. They explicitly said: "For now, produce a detailed plan, but don't write any code yet." So no code — but plans with maybe pseudo-code sketches, file layouts, Makefile structure described in prose. I should be careful: they said don't write any code yet. I can describe structure, file names, module responsibilities, data structures described in words, algorithms described in prose. Maybe minimal illustrative pseudo-code is fine but better to avoid actual C code. I'll use tables, lists, and prose descriptions. Maybe small pseudo-code for algorithms is acceptable as "plan" but I should keep it clearly pseudo-code, not C code. I think a modest amount of pseudo-code is helpful and doesn't violate "don't write any code" if labeled as pseudo-code. Let me keep it light.

Also they mentioned "Working by parts" — the prompt is a restart of the process with steps. So the plan should be structured in phases/stages, each stage being independently testable, and each stage should be a self-contained deliverable. Since earlier attempts failed by tackling everything at once, the plan should emphasize incremental milestones with clear acceptance criteria.

Target architecture: "65x02" — a generic 6502-family (MOS 6502). That's a key constraint: 8-bit accumulator, limited addressing modes, 256 bytes zero page, indirect jumps only via absolute indirect (`jmp ($nn)` — broken on 6502 without the zero-page bug workaround), no multiply/divide instructions, no compare-with-memory... etc. Also 65C02 additions: `stz`, `bra`, bit-testing instructions (`trb`, `tsb`), reduced cycle indirect access fix, etc. So "65x02" family.

Key design considerations for 6502 codegen:
- Value representation: what integer width do C `char`/`short`/`int`/`long` map to? On 6502 you can't address more than 64K, so pointers are 16-bit. Plan: map `char` = 8-bit, `short`/`int` = 16-bit, `long` = 32-bit. Or provide a compile-time choice. Suggest the "native type" concept: T_INT = 16 bits (like cc65's int), long = 32 bits, and maybe a "long long"/64-bit as extension. But the user said `long` is 64 bits. Hmm. 64-bit arithmetic on 6502 is painful but doable (addition, subtraction, shifts, comparison; division is nasty). Plan should propose a staged approach: implement 8/16/32-bit fully first, 64-bit ops via runtime library calls where feasible; make width a per-type property so it generalizes.

Actually better: design the codegen around an abstract "value model" with widths 8, 16, 32, 64 and register allocation on an 8-bit machine, and make the IR backend-agnostic so 6502 is just the first target. That's an important architectural decision to avoid rewriting later.

Pipeline stages:
1. Preprocessor (lexing, `#include`, `#define` flags, conditional compilation) — token-based, file inclusion with tracking of file/line for diagnostics.
2. Lexer (tokens with source location).
3. Parser → AST (recursive descent or precedence-climbing for expressions). C grammar subset.
4. Semantic analysis: symbol table (scopes, block/global), type checking, implicit conversions (integer promotions, usual arithmetic conversions), constant folding of `const`, diagnostics with source positions.
5. Lowering: AST → IR (a simple, flat, three-address-ish IR with explicit types, explicit casts, explicit memory addressing modes). Maybe SSA-lite or just virtual registers with unlimited count.
6. Optimization: optional, small set of peephole/constant folding passes; keep off-by-default initially.
7. Codegen: IR → assembly text for target; register allocator (linear scan or naive with spill), addressing mode selection, calling convention.
8. Assembly output: `.asm` for an existing assembler (e.g., ca65 or an in-house assembler) — decision point: emit for ca65/as65 or write our own assembler. Recommend emitting text assembly and using an existing assembler for early stages, then optionally writing our own assembler/linker later.

Also need: runtime library in C--/assembly (division, multiplication, comparison of wide types, printf-ish support, string functions), memory model (zero page, stack, static data, BSS, heap pointer), the 6502 indirect-jump bug workaround for function pointers/switch jumps.

Calling convention: for a 6502 target, use a simple convention. cc65 uses register-based (A, X, Y + zero page params). Plan: start with a simple stack-based convention (args pushed, callee pops) or a custom convention with a small param area in zero page. Trade-offs. Recommend: 16-bit values in zero-page "parameter slots" or on stack; keep it simple and documented. Actually simplest robust approach: stack-based args (like a classic C cdecl-ish) with 16-bit values as two bytes little-endian; return in zero-page temp or A/X. Provide option later.

Since the user is doing this incrementally and hit problems tackling everything at once, the plan must be broken into stages with explicit deliverables and tests, plus a definition of "done" per stage. Also they want the "full restart" to be a working process — maybe include guidance about how to structure the work sessions (small commits, each stage a milestone), risk register, and what to defer.

I should also ask/flag open questions: which 6502 variant (65C02 features), assembler choice, whether to emit text assembly vs. direct object code, whether we write our own assembler/linker, 64-bit type width on target, string literal handling, variadic functions (needed for printf?), etc.

Given "Full restart - working by parts", I'll structure the plan as:

Part 0: Ground rules & project scaffolding
Part 1: Scope freeze / decisions register (with recommended answers)
Part 2: Architecture overview (pipeline diagram in text)
Part 3: Detailed stage breakdown (stages 1..N) each with: goal, deliverables, key data structures (described), algorithms, tests, exit criteria, effort estimate, risk
Part 4: Cross-cutting: diagnostics, testing harness, build system, documentation
Part 5: 6502 target design specifics (memory map, calling convention, value representation, addressing mode selection, codegen patterns for each operator, runtime library)
Part 6: Known hard problems & mitigations (indirect jump bug, 64-bit ops, division, tail calls/recursion depth, expression evaluation stack in zero page, aliasing between const and variables)
Part 7: Milestone schedule & the "working by parts" workflow (how to sequence prompts/commits)
Part 8: Open questions for the user
Part 9: Deferred to later versions

Let me be detailed but readable. Use tables where useful. Avoid writing actual code — but pseudo-code blocks for e.g. expression evaluation, register allocation are fine and helpful. I'll label them "pseudo-code" and keep them short and non-C-ish where possible (use notation rather than C syntax).

Let me think carefully about some technical specifics so the plan is credible.

**6502 addressing modes**: implied, accumulator, immediate (#imm8), zero page, zero page,X, absolute, absolute,X, absolute,Y, (indirect), (indirect,X), (indirect),Y, (indirect,S) on 65C02, relative branches. Relative branch range ±128 bytes — critical for codegen (jump tables, long branches need trampolines). Absolute indexed wraparound behavior. No 16-bit registers → every multi-byte op is a sequence; the X register is 8-bit so 16-bit indexing needs manual work.

**Zero page budget**: 256 bytes. Plan a layout: zero-page usage plan table. Typical usage: expression temporaries (an evaluation stack), scratch for multiply/divide library, pointer/temp vars, the "sp" pointer for parameter passing. Keep low 0x00–0x0F for indirect/jump scratch? Actually page 0xFF... Note hardware stack is at 0x0100–0x01FF; we don't use hardware stack for expressions, we use a software evaluation stack in zero page (fixed size, e.g., 16-32 bytes) — but recursion needs the software stack for locals? Actually locals can live on the hardware stack if we allocate them at known offsets from S, but 6502 addressing can't do stack-pointer-relative addressing except 65C02's (indirect,S)... which requires the SP to point at a table of pointers — messy. Standard approach (cc65): allocate locals in statically-assigned stack frames via `jsr`/`rts` with a per-function fixed frame, using absolute addressing to fixed offsets? No — cc65 does use the hardware stack with fixed offsets? Let me recall: cc65 generates code where local variables are addressed as fixed absolute addresses in the stack area? No, that's wrong for recursion.

cc65 approach: local variables and parameters are accessed with absolute addressing at fixed addresses in a special memory region? Hmm. Actually cc65 uses the 6502 hardware stack: the compiler knows the frame size and generates addressing like `$0100+offset`? That can't work with recursion.

Real cc65: For the native calling convention, arguments are passed in a "parameter window" and locals are accessed relative to the stack pointer via... Let me recall more carefully. cc65's ca65 has no stack-relative addressing on the plain 6502. cc65 solves this by using the hardware stack and generating code that pops args into zero-page temps? No.

I recall cc65 does use absolute addressing for locals via the stack pointer being at a *known fixed location* — this is only true for non-reentrant code. cc65 does support recursion, so how? I believe cc65 generates local variable access as absolute addresses computed at compile time from a fixed "stack offset" that is *relative to a base pointer kept in zero page*? Hmm, I think cc65 actually uses `lda $XX` style with the frame in a fixed area? Let me think about known cc65 output: functions typically do `lda <temp` etc. For local variables cc65 emits absolute addressing like `lda $0010`? That wouldn't be recursive.

Actually I'm fairly confident cc65 handles locals on the hardware stack using addressing modes that combine the stack... no such mode on 6502. Alternative: cc65 passes locals in a fixed-size "frame" allocated statically per function, and for recursion... cc65 does have recursion support; I recall that cc65 stores locals at fixed absolute addresses and this is fine because... no, recursion breaks.

Let me reason from first principles instead and design my own scheme, and note in the plan that this is a design decision to research (I can mention cc65 as reference and that we should verify how it handles locals with recursion).

Design options for locals with full recursion on 6502:
(a) Hardware stack + SP-relative addressing via a base pointer in zero page: requires saving/restoring the base pointer around calls → extra cycles but correct. Access becomes `lda (frameptr),Y`? That's (indirect),Y — but that's ZP-relative indirect: the operand is a ZP address whose content is a pointer... Actually (zp),Y means: take ZP address A, read 16-bit pointer at A, index with Y. Y is 8-bit so indexing works only for offsets 0-255 within the frame — fine for frames ≤ 256 bytes but the frame base must be page-... no wraparound issue if Y is added to the 16-bit pointer with no wrap. Good: this gives stack-relative addressing with a range of 256 bytes per frame. Need to keep frameptr in a known ZP location and ensure it's valid at all times (restore on function entry/exit and around calls).
(b) Pure hardware-stack push/pop for each local access — too slow and complex for arrays/loops.
(c) Use 65C02 `(zp,S)` mode — elegant if we target 65C02 and keep SP as frame pointer... but 65C02's S-indexed modes require S to be used as an index and the hardware stack pointer is S; using S as frame pointer conflicts with hardware stack usage unless we keep S constant and use JSR-pushed return addresses... Hmm, actually cc65's approach might be: keep locals in the stack area addressed as absolute addresses at compile-time-known offsets from the stack pointer, where the stack pointer value is deterministic because each function has a fixed frame and calls are nested — but recursion changes SP... unless the compiler emits code that computes the address at runtime by reading from... 

I recall now! cc65 does handle this: for the "native" cc65 calling convention, local variables are accessed via absolute addressing where the address is computed as a fixed offset — and cc65 supports recursion by... hmm, I also recall cc65 has an option to use a "frame pointer"? I'm not certain. Rather than assert, I'll present options and mark it as a research decision with a recommendation: scheme (a) — a dedicated zero-page "frame pointer" (call it FP) per function, maintained by prologue/epilogue, with `lda (FP),Y` style access (or `lda (FP)`/`lda (FP),Y`). Wait — but with scheme (a) we need the indirect load to be ZP-indirect: the operand is a ZP address holding the pointer. So we need FP as a ZP location holding the frame base pointer. Frame base = SP-adjusted. Access: `lda (FP),Y` where Y = compile-time-known offset within frame. That works if the frame base is 16-bit and offset 0..255. Good. And around calls, FP must be updated (callee sets its own FP) and restored after return — so prologue pushes FP... but pushing to hardware stack and pulling costs; simpler: prologue computes new FP and stores to ZP FP, epilogue restores from a saved slot in the frame. That's 2 ZP writes per call. Fine.

Also parameters: pass in registers where cheap (first arg in a zero-page "param area"), rest on stack. Or all on stack. Recommendation for v1: simplest correct convention — all args pushed right-to-left, callee accesses them at fixed frame offsets (FP-relative), return value in a dedicated ZP word (or A/X for 16-bit), caller cleans up (or callee pops with PLA/PLA and adjusts... on 6502 you can't easily pop into nothing without losing flags; use `PLA` twice or `TSX/TXS` tricks). Note: JSR/RTS push return address on hardware stack; nested frames give us FP-relative access to args easily.

Important subtlety: with args on the hardware stack and FP-relative access, the callee's FP must point to args after the prologue. Fine.

Also `char` args: sign extension needed per convention. Define the convention precisely in a doc: e.g., all values are stored little-endian, width = type width, sign-extended as needed by the callee... Standard: caller sign/zero-extends per the declared prototype. Document it.

**Value representation & widths**: The user wants char=8, short=16, int=32, long=64. On 6502 with 16-bit pointers, 32/64-bit ints are expensive but possible. Recommendation: keep the type table driven by a target description ("data model" table: sizes and signedness per type keyword), so the 6502 target can be configured, e.g., `int`=16-bit for the first milestone and 32-bit later, since the IR is width-parameterized. Actually the user explicitly specified sizes; I should respect them but flag the cost and propose a "target data model" table so we can experiment. Note: a 64-bit `long` on a machine with 16-bit pointers is unusual; suggest making it a target-level decision and defaulting to the user's spec but with a switch.

Hmm, be careful not to override the user. Present it as a decision register item with a recommendation and rationale, and note the fallback.

**IR design**: A typed, flat, three-address IR:
- Instructions: binary ops (with type/width and signedness), unary, load/store (with pointer type), call (with signature), branch (cond/uncond), return, parameter setup, label, data directives.
- Virtual registers: unlimited, named `%N`, width-tagged. Lowering does explicit conversions so that every IR instruction has fully-known operand types (no implicit conversions in the backend). This is the key to keeping the 6502 backend simple.
- Two- or three-address: three-address with virtual registers simplifies codegen; register allocation then maps virtual regs to a small physical pool (A, X, Y, ZP temps) with spilling.
- Memory: only load/store; no memory-memory ops in IR (backend generates them as two-step, then peephole fuses where profitable).

Alternative simpler path: AST → direct codegen per expression with a small helper library in the backend. Risk: optimizations and second target become harder. Recommendation: keep the IR but make it minimal and keep the lowering simple; the IR is where "types" get resolved into widths.

Also consider: constant expressions and `const` are folded at parse/semantic time → the user says const should be replaced by values in compiled code. So folding happens in semantic analysis; IR for `const` produces no storage.

**Type system details** to specify in the plan:
- Type representation: kind (void, integer, pointer, array-of, function-of), base type, width, signedness, qualifiers (const), storage class.
- Integer conversion rules: usual arithmetic conversions (rank, signedness, same-size rules) — on the target, what's the "int promotion" rule? C says char/short promote to int. If int is 32-bit, then arithmetic on chars produces 32-bit intermediates on the 6502 — wasteful. Decision: implement *exact* C semantics (target's int width) or a "6502-optimized" mapping where short/int are both 16-bit? The user's spec says int=32. Flag as decision: Option A (spec-exact: char 8, short 16, int 32, long 64) vs Option B (6502-native: char 8, short/int 16, long 32) and note that pointers must be 16-bit (address space 64K) so pointer size is fixed at 16 bits, and that a 64-bit long is only needed if the user wants it. Recommend Option A per spec but ensure the widths are data-driven so switching is a config change, and add a test suite that runs under both configs. Good — that's honest and useful.

- Division/remainder: signed division with truncation toward zero (C semantics) requires special-casing sign handling on 6502 (no hardware divide). Runtime library routines: `div16`, `mod16`, `div32`, `mod32`, `div64`, `mod64`, plus `mul*`. Shifts: variable shift counts need loops; shifts ≥ width produce 0/-1 per C rules (UB in C, but define ours). Document our defined behavior: define shifts ≥ width as 0 (and note divergence from C's UB).

- Comparison operators generate carry-flag tricks: `cmp`/`sbc` sequences for wide types; `>`/`<` unsigned vs signed distinction (signed compare needs sign-bit handling, e.g., XOR high byte with 0x80 trick).

- Bitwise/logical: `&`, `|`, `^` are straightforward per width; `&&`/`||` short-circuit with label-based codegen producing 0/1 results (not just "all bits set") — decide canonical bool representation in IR: IR booleans are 0/1; the 6502 backend may use flag-based representation internally with materialization at the end. `true`/`false` keywords: user says true = all bits 1, false = 0. Careful: if `true` is all-ones (-1) then `true == 1` is false in C-- semantics; document that `true` is defined as all-bits-set (i.e., -1) per user spec, and that IR normalizes comparisons to 0/1. Flag this as a semantics decision with a test.

- Pointer arithmetic: minimal — `p + n`, `p - n`, `p - q`, comparisons, deref, `&var`, array indexing as `*(p + i)`; scalar decay of arrays to pointers.

- Strings: string literals in .rodata with dedup (optional), escape sequences, adjacent literal concatenation (optional, defer), `char*` and `char[]`.

**Codegen for 6502 — the core hard part.** Plan a "codegen toolkit" module with reusable sequences:
- load immediate (8/16/32/64) with width
- load variable (global/const/local/param) with width and sign extension
- store with truncation/sign extension
- binary add/sub with carry propagation for wide types
- multiply: shift-add loop (8x8→16, etc.), table-driven generation or library call
- divide: restoring division loops, library calls for wide types
- shifts/rotates: variable count loops
- compare & branch: per width/signedness table
- conditional materialization: `sbc #0` / `ror`-based bool materialization (e.g., `sec; lda #0; sbc flag` gives 0 or 1... careful with flags)
- addressing mode selection: ZP vs absolute vs indexed; auto-promote hot locals to ZP (a small allocator), ZP page management (avoid clobbering, keep a reserved region, wrap-around-safe indexed access caution)
- jump distance management: relative branches ±128 → for large functions insert "island" trampolines or use absolute indirect jumps; needs a post-pass fixup (two-pass assembly or a fix-up pass on the generated code). Since we emit text assembly for an assembler, the assembler can handle labels; but branch distance is only known after layout → if we use an external assembler (ca65) it emits proper short/long branches automatically. Recommendation: rely on the assembler for branch relaxation in v1, but keep a note that if we later emit machine code directly we need our own relaxation.

**The 6502 indirect jump bug**: `$nn FF` operand crossing page boundary reads the wrong high byte. Only affects `jmp ($nn)` / `jmp ($nnnn)` without index. Mitigation: our assembler/assembler-directive forces the pointer table to be aligned and emits a fix (e.g., duplicate the high byte at nn+256 or use `.align 256` trick), or avoid absolute indirect jumps by using computed goto → convert switch to a jump table accessed with `jmp ((vec),Y)`? Hmm, there's no indexed indirect absolute mode; only (indirect,X) with 8-bit wrap. Standard workaround: place jump table so the high byte fetch is safe, or use a ZP pointer + `jmp ($fe)` with the pointer aligned such that operand+1 doesn't cross a page. Plan: implement switch → jump table with a documented workaround and a test.

**Register allocation**: Given 6502's constraints, a simple approach: 
- Stage 1 (correctness first): no allocation — every virtual register gets a dedicated ZP cell (ZP pressure!) or a stack slot; this alone yields correct but slow code. Actually ZP is only 256 bytes and we need many; better: each virtual reg gets a ZP cell if we can, spilling to a software stack otherwise. Simpler v1: each IR virtual register maps to a ZP cell with automatic reuse via liveness (a simple greedy/linear-scan allocator over a pool: A, X, Y + N ZP cells). 
- Recommend: implement a linear-scan allocator over a physical pool {A, X, Y, ZP0..ZPk}, with spill to a compiler-managed "temp stack" in ZP or in the stack frame. Include a "no-allocation reference backend" first to validate the pipeline, then add allocation as a separate milestone with a benchmark suite.

**Expression evaluation**: The 6502 backend needs a deterministic evaluation strategy to avoid clobbering: choose left-to-right (document deviation from C's unspecified order) and use a small ZP eval stack; document that evaluation order is unspecified in C so we may define ours (left-to-right, sequence points at operators). This also simplifies codegen for short-circuit operators.

**Testing strategy** — critical for an incremental project:
- Unit tests per stage: preprocessor test files with expected outputs; parser tests dumping AST (a `-ast` textual dump format designed early — extremely valuable for debugging); semantic tests (expected diagnostics); IR dumps (`-emit-ir`); codegen tests (golden .asm files, normalized); end-to-end tests: compile → assemble → link → run under an emulator (e.g., a 6502 emulator: use an existing one like O2, Fake6502, or cc65's sim6502; or write a tiny 6502 emulator ourselves later — no, defer) and compare output.
- Recommend sim6502 (from cc65) or a well-known emulator; also mention `cl65` availability. And a "diff harness" that runs a corpus of test programs and compares to expected output; add a regression runner in GNU Make.
- Fuzzing later (defer).

**Build system**: GNU Make with separate subdirectory makefiles or one top-level with pattern rules; targets: `all`, `test`, `check`, `install`, `clean`, plus `run-<target>`; the compiler is C++ (or C) — decide. The user says C/C++. Recommend C++17 with no exceptions? Or plain C11? Recommend C++17 for convenience of std::vector/unordered_map/optional/variant, with `-Wall -Wextra -Werror` in CI, and a clear rule: no exceptions except fatal diagnostics (longjmp or throw+catch at top). Actually simpler: use C++ with exceptions for internal errors and a catch-all in main. Also mention a portable foundation layer (file reading, string view, arena allocator) so later targets don't break.

Also: the host compiler is GCC; use it for the test emulator? No.

**Diagnostic design**: source locations (file, line, column), a diagnostic engine with categories (error/warning/note), "note:" follow-ups for candidates, error recovery strategy (panic mode + synch tokens; report up to N errors), `-W` flags, and a stable diagnostic ID scheme for tests (each test checks for specific IDs) — this is important for maintaining a big test corpus.

**Milestones** — the heart of "working by parts". I'll define ~10 milestones, each independently shippable, with deliverables, exit criteria, and estimated size, and a rule that each milestone ends with a green test suite and a tag/commit.

M0: Repository scaffolding: directory layout, Makefile, CI-ish script, coding standards, test harness skeleton, a "hello world" stub that prints the pipeline stages and exits, version/commit stamping.
M1: Lexer + source reading + diagnostics skeleton + token dump CLI (`--dump-tokens`).
M2: Preprocessor (`#include`, `#define` flags, `#ifdef/#ifndef/#endif`, plus `#if defined` maybe defer) + line markers for diagnostics + tests.
M3: Parser for declarations + statements → AST dump. Full expression parser with precedence climbing; unresolved-name checking deferred.
M4: Semantic analysis: symbol tables, scopes, type checking, implicit conversions, diagnostics; const folding; produce a typed AST or an annotated AST.
M5: IR definition + lowering + IR dump + verifier pass (types well-formed, no unresolved symbols).
M6: 6502 backend v0 ("correctness only"): naive codegen, no register allocation, direct assembly text output; hand-write the runtime library; assemble+link+run tests on emulator; target a small test set (arithmetic, control flow, functions, recursion).
M7: Calling convention + memory model + locals/params/pointers/arrays/strings + full recursion; runtime library v1 (mul/div/shifts/comparisons for all widths); "fibonacci/queens/bogo-sort"-style benchmarks.
M8: Register allocator + peephole + ZP management; performance pass; benchmarks tracked.
M9: Optimizations (constant folding in IR, dead code elimination, strength reduction, loop-invariant hoisting — optional, keep minimal, measure).
M10: Packaging: CLI options (`-O0..`, `-t target`, `-S/-c`, `-M` deps?), docs, language reference, target ABI doc.
Later: extra targets (6809? Z80? x16? custom), 64-bit, floats, structs, switch/for/goto, variadic printf, etc.

Wait — the user's spec doesn't mention `switch`, `for`, `goto`, structs; those are deferred. But `for` loops are so common... The spec says simple `while` and `do..while`. I should flag `for` as a trivial addition (desugar) and recommend including it, or at least ask. Also `switch`, `goto`, `break`, `continue`, `return`, function prototypes vs definitions, static/extern storage, arrays beyond strings, variadic functions. The plan should have an explicit "scope questions" section listing these with recommendations, since the user's list is minimal and real test programs will want them.

Also `break`/`continue` are needed for practical while loops. Defer or include? Recommend including `break`/`continue` early (M3/M4) since they're trivial in parser and cheap in codegen, and needed by any nontrivial test. Flag as a question.

**Risks & mitigations table**: 
- 6502 code quality/size → mitigation: library-first for wide ops, benchmark gates.
- Branch distance and code size → mitigation: use assembler relaxation; measure code size; add jump islands if needed.
- Scope creep → mitigation: scope freeze doc, decision register, defer list.
- Semantic ambiguity (bool representation, evaluation order, shift counts, signed division, overflow) → mitigation: write a semantics document with tests first (executable spec).
- ZP exhaustion → mitigation: ZP allocator with overflow diagnostics and a documented budget table.
- Hardware stack depth vs. recursion → note 256-byte stack: recursion depth limited; document frame sizes; provide stack overflow guard? (defer).
- Testing on emulator → pick one emulator early (M0) and script it.

**Memory map for generated programs**: define a standard layout: ZP reserved regions, .data/.bss/.rodata placement, stack at $0100 growing down, heap pointer variable, configurable via linker script; since we emit text asm, provide a template "crt0" and linker config per assembler.

**Assembler choice**: ca65 (from cc65) is free, supports labels/macros/syntax we control; or as65; or write our own minimal assembler later (a nice milestone but defer). Recommend emitting ca65 syntax first (fast path, mature), but keep the emitter behind an interface (`AssemblyEmitter` with `emitLabel`, `emitDirective`, `emitInstruction`) so we can add another backend/emitter later. Also mention that using ca65 gives us macros for the runtime library — or write the runtime in C-- (better: validates our own compiler! dogfooding) — recommend runtime in C-- compiled by our own compiler where possible, with assembly only for truly 6502-specific bits (mul/div loops can be C-- actually).

Nice detail: dogfooding the runtime library in C-- validates the compiler; keep an asm fallback for bootstrap.

**Directory layout proposal** — describe in a table with responsibilities. Keep it generic: `src/lex`, `src/pre`, `src/parse`, `src/sema`, `src/ir`, `src/backend/{common,mos6502}`, `src/diag`, `src/support`, `runtime/mos6502`, `tests/{pre,parse,sema,ir,codegen,e2e}`, `docs`.

Also the "working by parts" workflow: each session should target exactly one milestone, produce a diff, run tests, update the docs/decisions log. Include a suggested "definition of done" checklist and a rule about not starting a milestone before the previous one is green. Also propose keeping a `docs/decisions.md` (ADR-lite) and `docs/semantics.md`.

I should also include an estimate of scale (e.g., LOC per module, rough ordering) — maybe rough effort in "sessions/commits" rather than time.

Let me also carefully handle the expression grammar and operator set given the user's list: note that `=>` is listed as a comparison — that's non-standard (C uses `>=`). Flag it: is `=>` intended as `>=`? Ask. Also the user lists `&` under logic/bitwise and also under pointer handling (address-of) — same token, context-dependent, fine. `*` is both multiply and deref, `&&`/`||` etc. Also `~`, `<<`, `>>`, `^`. No `/` by zero defined → define behavior (trap? 0? library call?). Overflow behavior → define as wrapping (two's complement) and document.

Also: function declarations and calls — need prototypes for type checking; recursion allowed; forward declarations; no function pointers in v1? The user says "-> shouldn't be relevant for the types supported by the initial version" — implies pointers exist but no structs. Function pointers deferred? Ask.

Let me now also detail the AST/IR data structure designs in prose (not code): describe node kinds, storage strategy (arena/pool allocation, stable pointers, indices), source location on every node, and the type interning strategy (canonical types with structural hashing so type identity is pointer-equality).

Also mention: keep an "unresolved → resolved" strategy: parser builds a shallow AST with names; semantic pass annotates in place or builds a typed IR-ready tree. Recommend: parser produces a raw AST (with syntax-only info), semantic analysis produces a *typed* AST (annotated copy) or an IR directly; simplest: single pass "sema during parse" is tempting but hurts error recovery. Recommend separate passes with an annotated AST that also serves as the lowering input.

Let me think about how much detail on 6502 codegen patterns to include — the user asked for a plan, and this is the crux. Include a table of operation → codegen strategy per width. That's valuable and shows depth. Keep it compact.

Examples of codegen patterns (no real code, just descriptions):
- 16-bit add: `clc; lda lo_a; adc lo_b; sta lo_r; lda hi_a; adc hi_b; sta hi_r` (BCD off; document CLD requirement in crt0).
- 16-bit sub: `sec; sbc`.
- 16-bit compare signed: `eor #$80` on high bytes then unsigned compare, or use `cmp`/`sbc` trick with carry.
- 16x16 multiply: shift-add loop generating inline code or a library routine with a documented interface (16-bit operands in ZP, result in ZP).
- 8-bit immediate load: `lda #imm`.
- Branch materialization: `sec; lda #0; sbc flag` → 0/1; or `lda flag; beq L; lda #1`.
- Variable shift: loop with `asl`/`lsr` and a counter in ZP.
- Division: restoring long division, ~10 lines of asm or a C-- routine; sign handling: negate operands, divide, negate quotient/remainder appropriately (truncation toward zero per C).

Include a note about CLD/SETPBC? no, decimal flag must be clear: crt0 does `cld`.

Also mention that the 6502 has no way to do a 16-bit indirect load through a register — pointer deref requires either (indirect),Y with a ZP pointer, or manual LDA (ptr)/LDA (ptr+1) sequences; plan a "pointer register" convention: keep the active pointer in a fixed ZP pair (e.g., $F8-$F9 or a documented region) during deref, or use `sta ZP; inx...`. Standard cc65 trick: copy the pointer to ZP and use `(zp),Y` or `lda (zp)` + `lda (zp+1)`... careful: `lda ($fe)` uses the pointer at $fe/$ff. So reserve $FE-$FF for pointer scratch. Document ZP map.

Also the 6502 `jmp ($nn)` bug and `(zp,X)` wrap issues.

Also self-modifying / computed gotos deferred.

OK. Also: "Rely on hardware stack when available and reasonable, implement software-based solutions when needed." — address this: use hardware stack for call frames and the expression eval stack where cheap; provide a software stack for varargs/alloca-like needs later; note the 256-byte limit and the "stack pointer underflow" hazard; maybe provide an option for a large software stack in a later target with more addressing modes.

Now, about presentation format. The user wrote a fairly structured prompt with bullets. They want a detailed plan. I'll write in Markdown with headers, tables, and short lists. Length: this is a big planning doc; but I should keep it organized and skimmable. Aim for maybe 2000-3000 words? Given "detailed plan" and the project scope, a longer doc is warranted, but I must avoid bloat. I'll target something thorough but tight — maybe ~2500-3500 words with tables. Use headers ## and ###, numbered milestones, tables for the decision register and codegen patterns.

I must not write code. Pseudo-code blocks: I'll use them sparingly and clearly as pseudo-code (e.g., for the allocation algorithm or the evaluation strategy). Maybe one or two tiny pseudo-code sketches. Actually, to be safe and respectful, I'll avoid code-like blocks entirely except maybe a pipeline ASCII diagram. I'll describe algorithms in words/numbered steps. That's safer and reads fine.

Let me draft.

Structure:
1. How I read the brief / working agreement (the "by parts" method): rules, DoD, session structure.
2. Scope: what's in v1, what's deferred, and the open questions (decision register table with recommendations).
3. Architecture: pipeline, module boundaries, key data structures.
4. Target abstraction: how to keep the backend portable (target description table, value model, ABI).
5. The 6502 backend in detail: memory map, calling convention, value representation, codegen pattern table, hard spots.
6. Milestones M0–M12 with deliverables/exit criteria.
7. Testing & tooling.
8. Risks.
9. Next immediate step (M0 task list) + what I need from you.

Let me write the decision register with IDs D1..Dn:
- D1: `=>` operator meaning (treat as `>=`?). Recommend: accept `=>` as an alias for `>=` (document), or reject with a helpful diagnostic. Recommend accepting it since the brief lists it, but warn.
- D2: `true` semantics (all bits 1 = -1). Recommend: implement per brief; add a canonical "bool" IR type with 0/1 normalization; test `true == 1` → false? That's odd but consistent with two's complement. Alternative: define true as 1. Ask.
- D3: integer widths on target (spec-exact vs native). Data-driven.
- D4: pointer size 16-bit fixed; pointer-to-pointer allowed?
- D5: `for`, `break`, `continue`, `switch`, `goto`, `return` — include?
- D6: function pointers / arrays of pointers.
- D7: variadic functions (printf). Defer; provide a fixed-arg `puts`-style runtime instead.
- D8: signed division/overflow/shift behavior: define ours (wrap, truncation toward zero, shifts ≥ width = 0).
- D9: evaluation order: define left-to-right.
- D10: assembler/linker: ca65 first? Or our own? 
- D11: language standard-ish: C89-style declarations only at block start vs C99 anywhere. Recommend: allow declarations anywhere in a block (simpler for users) but require block scope symbols; or require at top for simplicity. Recommend: allow anywhere (parser handles it), since it's easy.
- D12: `const` semantics: compile-time substitution only, no write-protection enforcement? Recommend: enforce read-only at compile time (diagnostic on assignment), and place in .rodata if it has a value that can't be folded? The brief says const replaced by values → treat as macros-with-type.
- D13: `static`, `extern`, storage classes in v1.
- D14: string literal mutability, adjacent concatenation, escapes.
- D15: char signedness on target (6502 char signed by default per brief "all signed").
- D16: name mangling / linkage for calling external assembly routines (needed for runtime): define a simple convention (underscore prefix?).
- D17: how to run tests (emulator choice).

That's a lot; I'll compress into a table with "Recommendation" and "Default if unanswered".

Milestones: give each a name, contents, exit criteria, and rough size. Let me define ~12.

M0 Scaffolding & test harness
M1 Lexer + diagnostics + source manager + CLI
M2 Preprocessor
M3 Parser → AST (declarations, statements, expressions) + AST dump
M4 Semantic analysis (symbol tables, types, conversions, folding) + diagnostics
M5 IR + lowering + verifier + IR dump
M6 mos6502 backend v0 (naive, correct) + runtime + emulator test loop
M7 ABI completion: pointers, arrays, strings, recursion, full expression set, e2e test corpus
M8 Register allocation + ZP management + peephole
M9 Optimizer passes (optional/minimal) + benchmarks
M10 Packaging, docs, CLI, install; language reference
M11 (later) second target to prove the abstraction

Also mention "M6.5" maybe. Keep it clean.

Test harness: golden files + a runner; mention `make check`; each test = input file + expected diagnostics/output; use a simple harness script.

Also propose a "conformance corpus" that grows from the deferred-features list, and an executable semantics doc.

Let me also add a short section on "how we work by parts" — session protocol: one milestone per session, no cross-milestone refactors, each ends with tests green and a summary; the model should be given the current state (file list) rather than the whole project.

Also include "Definition of done" checklist.

Estimates: give rough LOC/commit counts, and flag uncertainty.

One more technical consideration: the "expression evaluation stack" in ZP and the need to keep values across calls; and the fact that the 6502 backend will need a "value spilling" strategy. In M6 naive approach: every subexpression gets a ZP temp from a pool with liveness-based reuse → that's basically the allocator; so maybe merge M8 into M6? Better: M6 uses a simple "each IR virtual register = one ZP cell, allocated by a trivial first-fit liveness allocator" — that's not much work and gives decent code. Then M8 adds A/X/Y participation and better spilling. Good: I'll fold a basic allocator into M6 and make M8 the "quality" pass. That keeps M6 achievable.

Hmm, but the plan says keep parts manageable. Fine.

Let me write it now. I'll be careful with formatting: headers, tables, bullets. Avoid overly long tables. Use bold sparingly.

Length check: I'll aim for a well-organized doc; probably ~2500-3200 words. That seems right for "detailed plan" of a compiler.

One more thing: the user's header mentions model `qwen 4`, thinking time, commit hash — it's a prompt template they use. I shouldn't comment on that much; maybe just proceed. I won't dwell.

I'll end with a short list of questions needing answers before M3, and offer to proceed with M0 scaffolding next.

Write it.