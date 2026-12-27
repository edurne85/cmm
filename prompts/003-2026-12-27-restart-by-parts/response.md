# C-- Compiler — Implementation Plan (v0.1 target: MOS 65x02)

## 0. Working agreement ("by parts")

The previous failure mode was breadth. The rule for this project: **one milestone = one deliverable = one commit/tag, ending with a green test suite.** No milestone is started until the previous one's tests pass and its docs are updated. Each session should be given the current file list and the milestone text only — not the whole project.

**Definition of done for any milestone:**
1. Code compiles with `-Wall -Wextra -Werror`.
2. New tests exist for every new behaviour, and the whole suite passes.
3. `docs/decisions.md` updated with any decision made or deferred.
4. `docs/language.md` / `docs/abi-6502.md` updated if user-visible behaviour changed.
5. No file exceeds a rough budget (~600 lines); no module reaches into another's internals.

---

## 1. Scope for v1 (and what is explicitly deferred)

**In:** the operator/type/structural set from the brief, `#include` / flag-`#define` / `#ifdef|#ifndef|#endif`, one backend (65x02), host build with GCC + GNU Make.

**Deferred (listed so it can be refused consciously, not by omission):** floating point, `struct`/`enum`/`typedef`/`union`, function pointers, variadic functions, `switch`, `goto`, `for`, arrays beyond strings, `static`/`extern`/`volatile`/`unsigned`, secondary targets, optimizer beyond trivial folding.

### Decision register (answers needed before M3; defaults shown)

| ID | Question | Recommendation | Default if unanswered |
|----|----------|----------------|------------------------|
| D1 | `=>` in the operator list | Treat as an alias for `>=` (it isn't C) and warn | Accept as `>=` |
| D2 | `true` = all bits set (= −1) | Implement per brief; IR still normalises *comparison results* to 0/1 so `true == 1` is **false** — needs an explicit test | Per brief |
| D3 | Integer widths on 65x02 | Spec-exact (`char` 8, `short` 16, `int` 32, `long` 64) but **data-driven** via a target table, so a "6502-native" model (`int`=16, `long`=32) is a config switch, not a rewrite | Spec-exact |
| D4 | Pointer size | Fixed 16-bit (64 KiB address space); pointer types are 16-bit regardless of D3 | 16-bit |
| D5 | `for`, `break`, `continue`, `return` | `return` is mandatory; `break`/`continue` are ~free in both parser and codegen and are needed by any real loop test; `for` is pure desugaring — recommend all four | Include all four |
| D6 | Declarations anywhere in a block vs. block-top only | Anywhere (C99-ish); costs nothing in the parser | Anywhere |
| D7 | `const` | Compile-time value substitution *and* a diagnostic on assignment; no runtime protection | As stated |
| D8 | Division by zero, signed overflow, shift counts ≥ width | Define our behaviour (trap-free: div-by-zero → library call that loops or returns 0; overflow wraps; shifts ≥ width → 0) and document as divergence from C's UB | Define ours |
| D9 | Evaluation order | Defined left-to-right, fully specified in `docs/semantics.md` | Left-to-right |
| D10 | Assembler for 65x02 output | Emit **ca65 syntax** first (mature, gives us branch relaxation and macros for free); keep the emitter behind an interface so our own assembler can replace it later | ca65 |
| D11 | External linkage / name mangling for the runtime | Single convention: C identifier `foo` ↔ assembler label `_foo` (or none) — fix once, document | Underscore prefix |
| D12 | Test execution | An existing free 6502 emulator (e.g. Fake6502 / O2 / cc65's `sim6502`) driven from `make check` | Pick one at M0 |

---

## 2. Pipeline architecture

```
source files
   │
   ├─ SourceManager      (files, line/column, #line markers, diagnostics)
   ├─ Preprocessor       (#include, #define flags, conditional blocks)
   ├─ Lexer              (tokens carry SourceLocation)
   ├─ Parser             (raw, syntax-only AST; recursive descent + precedence climbing)
   ├─ Semantic           (scopes, symbol table, type checking, conversions, const folding)
   ├─ Lower              (typed AST → IR)
   ├─ Verify             (IR invariants)      [debug builds: always on]
   ├─ Optimize           (v1: constant folding + trivial dead code only)
   ├─ Backend interface  (target description, value model, ABI, register file)
   └─ Emitter            (text assembly per target)
```

**Key structural decisions**

- **Arena/pool allocation for the AST and IR**, never `new`/`delete` per node. Nodes are immutable after construction; pointers are stable; a node index is stored alongside for iteration.
- **Every node carries a `SourceLocation`.** Diagnostics are impossible to retrofit later if this is skipped.
- **Types are interned** (structural hash consing) so type identity is pointer equality and the symbol table can use flat maps.
- **The IR is fully explicit**: no implicit conversions survive lowering, every operand has a known width and signedness, memory is only touched by load/store. This is what keeps the 65x02 backend mechanical.
- **Diagnostics are IDs, not prose**, in tests: each test file lists the expected diagnostic IDs, so renaming a message doesn't break 200 tests.
- **Error recovery**: panic-mode with synchronising tokens at `;` and `}`; cap reported errors per translation unit; never crash on malformed input (a fuzz pass later).

---

## 3. Target abstraction (so the 6502 isn't hard-coded everywhere)

A target description carries: type widths (per type keyword, per D3), pointer width, byte order (little), register file (A, X, Y, ZP pool, hardware stack), addressing-mode repertoire, branch range (±128), and the ABI. The backend queries this rather than assuming. The IR and semantic layers must never mention "6502".

**65x02 specifics that drive the design**

- No 16-bit registers → every multi-byte operation is a documented sequence (see §4).
- 256 bytes of zero page is the scarcest resource → an explicit, documented ZP map with reserved regions.
- Relative branches reach ±128 bytes → rely on the assembler for relaxation in v1; note that a future direct-machine-code emitter will need its own relaxation pass.
- The infamous `$nn FF` page-crossing bug on absolute indirect jumps → jump tables must be emitted with an alignment workaround; needs a dedicated test.
- No stack-relative addressing on the base 6502 → locals require a frame-pointer scheme (below).

---

## 4. 65x02 backend design

### 4.1 Memory map (per program)

| Region | Contents |
|---|---|
| `$0000–$000F` | Reserved scratch: pointer pair used for indirect access, temp for multiply/divide library |
| `$0010–$007F` | Compiler-managed zero-page pool (locals promoted by the allocator) |
| `$0080–$00EF` | Runtime library scratch / parameter window |
| `$00F0–$00FD` | Frame pointer, stack-overflow guard, misc |
| `$00FE–$00FF` | Fixed indirect-pointer pair (`lda ($fe)` / `lda ($ff)` idioms) |
| `$0100–$01FF` | Hardware stack, growing down; call frames and (optionally) the expression evaluation stack |
| `$0200+` | `.data`, `.bss`, heap pointer, `.rodata`, code |

Exact split is fixed in `docs/abi-6502.md` at M6 and tested by a ZP-pressure regression test.

### 4.2 Calling convention (v1)

- Arguments pushed right-to-left on the hardware stack; each argument occupies its full type width, little-endian, sign-extended by the caller per the visible prototype.
- Callee builds a frame: pushes frame pointer, establishes a new frame pointer in a fixed ZP slot; locals and parameters are addressed as fixed offsets from the frame pointer via an indirect-indexed mode, giving O(1) access and full recursion.
- Return value in a dedicated ZP word (or A/X for 16-bit types) — one convention, documented, no register-pressure guessing.
- Caller cleans up (or callee `RTL`-style pops — pick one at M6 and never change it mid-milestone).
- Frame size limit 256 bytes (offset range of the indexed mode) → a diagnostic if a frame exceeds it, plus a documented escape hatch.
- **Recursion depth is bounded by the 256-byte hardware stack**; the docs must state the frame cost per function so users can estimate. A stack-overflow guard is deferred.

This is the single riskiest design item; M6 exists precisely to prove it with a recursive benchmark (fib, Ackermann, quicksort) before anything else is built on top.

### 4.3 Value representation and codegen patterns

All widths are generated from one table, parameterised by (width, signedness). The table below is the contract the backend must satisfy; each row becomes a unit test at the IR level *and* an end-to-end test.

| Operation | Strategy |
|---|---|
| Load immediate | Width-specific; sign-extend on load into wider context |
| Add / subtract | `clc/adc`, `sec/sbc` chains with carry across bytes; low byte first |
| Multiply | Shift-add loop; library call for ≥32-bit; document cycle cost |
| Divide / remainder | Restoring division; sign handled by pre-negation to get truncation-toward-zero (C semantics) |
| Shifts (constant count) | Inline `asl`/`lsr`/`rol`/`ror` chains |
| Shifts (variable count) | Counted loop; count ≥ width → 0 per D8 |
| Bitwise `& \| ^ ~` | Per-byte, low to high; no flag dependence |
| Compare `< > <= >=` | Signed: bias high bytes by `$80` then unsigned compare, or the `sbc`-carry trick; unsigned: `cmp`/`sbc` chain |
| Compare `== !=` | Zero-flag test on the XOR/ difference, width-aware |
| Logical `&& \|\|` | Short-circuit via labels; materialise exactly 0/1 |
| Boolean materialisation | Flag → 0/1 sequence, chosen once and reused everywhere |
| Dereference | Copy pointer to the reserved ZP pair, then indexed-indirect load; never assume the pointer is ZP-resident |
| Address-of | Absolute/ZP per symbol class; no computation |
| Jump tables (if `switch` is admitted) | Emitted with the page-crossing workaround |

A **peephole layer** sits between IR emission and text output: fuse load+compare, collapse redundant sign extensions, drop dead stores. It must be idempotent and must never change semantics — verified by running the whole test corpus with peephole on and off.

### 4.4 Register allocation

- **M6 ships a basic allocator**: first-fit over {A, X, Y} plus a ZP pool, driven by liveness computed on the IR. Correct-but-slow code is the goal here, not fast code.
- **M8 improves it**: live-range splitting, ZP promotion of hot locals, spill slots in the frame, and a documented budget check that errors out (rather than silently corrupting) when ZP is exhausted.
- Allocation is a pure function IR→IR; it is disabled by a flag so bugs can be bisected between "codegen wrong" and "allocator wrong".

---

## 5. Milestones

| # | Milestone | Deliverable | Exit criteria |
|---|---|---|---|
| **M0** | Scaffolding | Repo layout, Makefile (`all`, `check`, `clean`, `install`), CI script, coding standard, `docs/` stubs, chosen emulator wired into `make check`, a stub `cc--` binary that echoes the pipeline stages | `make check` runs an empty suite and passes; commit stamped with hash/version |
| **M1** | Source & lex | SourceManager, Lexer, diagnostics engine with IDs, `--dump-tokens`, `--dump-ast=nope` style CLI | Token tests for every token in the brief, including `=>`, `<<`, `&&`; diagnostics tests with IDs |
| **M2** | Preprocessor | `#include` (quoted/angled, search paths, cycle detection), flag `#define`, `#ifdef/#ifndef/#endif`, line tracking across includes | Preprocessor test corpus incl. nested includes and unbalanced conditionals (must diagnose, not hang) |
| **M3** | Parser | Full expression parser (precedence climbing over the brief's operator set), declarations, `if/elseif/else`, `while`, `do-while`, (+ D5 items), `--dump-ast` in a stable textual format | Parser tests: precedence/associativity table-driven; every AST node kind has a test |
| **M4** | Semantics | Scopes (global + block), symbol table, type checking, integer conversions, pointer rules, `const` folding, diagnostics with notes | Conformance tests: one file per conversion rule; diagnostic-ID tests; no ICEs on a malformed-input corpus |
| **M5** | IR | IR definition, lowering, verifier, `--emit-ir`, constant folding | IR dump golden tests; verifier catches every injected malformed IR in a debug test |
| **M6** | 65x02 backend v0 | Naive-but-correct emitter, frame/ABI as per §4.2, basic allocator, runtime library v0, ca65 build+link+run in `make check` | Recursive fib, nested loops, wide arithmetic (all four widths), signed division truncation — all correct on the emulator |
| **M7** | Language completion | Pointers, arrays as strings, string literals, full expression set end-to-end, `break/continue/for` if admitted, runtime library v1 (mul/div/shift for all widths) | End-to-end corpus: 20+ programs producing byte-identical expected output |
| **M8** | Code quality | Better allocator, ZP management, peephole, benchmark harness with tracked numbers | Benchmark table committed; no regression >5%; ZP exhaustion diagnosed, not corrupted |
| **M9** | Optimizer (minimal) | Constant folding, dead code, strength reduction where measured worth it | Each pass independently disableable and tested; benchmarks recorded |
| **M10** | Packaging | CLI (`-O`, `-t`, `-S`, `-I`, `-W`), `docs/language.md`, `docs/abi-6502.md`, install target | Fresh-clone build works; docs complete enough for a third party to write a program |
| **M11** | (Later) Second target | Prove the target abstraction by adding e.g. 6809/Z80/custom | No changes to lexer/parser/sema/IR |

M6 is the spike that de-risks everything downstream; if the ABI proves wrong, it is cheap to change *there* and expensive to change at M9.

---

## 6. Testing strategy

- **Golden-file tests per stage**: token dumps, AST dumps, IR dumps, emitted assembly, diagnostic lists. Golden files are regenerated by an explicit `make accept` and reviewed in the diff — never silently.
- **End-to-end**: compile → ca65 → link with a template `crt0` → run under the chosen emulator → compare stdout/exit code. This is the only test layer that proves the ABI.
- **Differential testing**: run the whole corpus with the allocator on/off and the peephole on/off; all must agree.
- **Executable semantics doc**: `docs/semantics.md` states every defined behaviour (D2, D8, D9) and each clause maps to a named test.
- **Runtime library dogfooding**: write the runtime in C-- and compile it with our own compiler as soon as M7 allows; keep the hand-written assembly only for bootstrap. This is the cheapest possible stress test of the whole pipeline.

---

## 7. Risks

| Risk | Mitigation |
|---|---|
| 65x02 code size/speed surprises late | Benchmarks tracked from M6, not M9; library-first for wide ops |
| ABI rework after M7 | M6 is deliberately an ABI spike with recursive benchmarks before features pile on |
| ZP exhaustion | Explicit budget table, allocator diagnostic, test that forces overflow |
| Scope creep from D5/D6 questions | Decision register; anything unanswered uses the default and is logged as *deferred*, never half-implemented |
| Branch distance / code size | Rely on ca65 relaxation in v1; record the constraint for a future direct emitter |
| Large-session failures (the original problem) | One milestone per session; each session ends green |

---

## 8. Immediate next step

**M0 only.** Concretely: repo layout, Makefile skeleton, coding standard, `docs/decisions.md` seeded with D1–D12, emulator choice, and a stub binary that builds and passes an empty `make check`.

To unblock M3 I need answers to **D1, D2, D3, D5** — the rest can proceed on defaults. Say the word and I'll produce the M0 scaffolding plan (file-by-file, no code yet) or the M0 diff, whichever fits how you want to drive this.