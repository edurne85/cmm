# Decision record

Status values: **Accepted** (implemented or being implemented), **Provisional**
(revisit at a named milestone), **Open** (proposal awaiting confirmation),
**Superseded** (kept for history).

Rule: a behaviour change in `docs/language.md` or `docs/abi-6502.md` must be
traceable to a decision here. Dates are the date the decision was recorded.

---

## D1 — Comparison operators: `>=`, not `=>`
**Status:** Accepted (2026-12-27)

The original brief listed `=>` among the comparison operators. It was a typo.
The supported set is `<`, `>`, `<=`, `>=`, `==`, `!=`. Both `<=` and `>=` are
supported (`<=` was already listed; `>=` is its obvious counterpart). `=>` is
not accepted as an operator and produces a diagnostic suggesting `>=`.

## D2 — Boolean representation
**Status:** Accepted (2026-12-27)

`true` evaluates to `1` and `false` to `0`, matching the normalisation of
comparison results, so `true == 1` is true. Truthiness in a boolean context
(conditional expressions, `!`, `&&`, `||`) is "non-zero", per the brief.
`true`/`false` are keywords, not macros, and have type `int` in v1.
Consequence to revisit if `unsigned` or a distinct `_Bool` type ever arrives.

## D3 — Integer type widths
**Status:** Accepted (2026-12-27)

`char` = 8 bits, `short` = 16 bits, `int` = 32 bits, `long` = 64 bits. All are
signed in v1; `unsigned` is deferred. Widths live in a target description table,
never hard-coded in the semantic layer, so a future target (e.g. 65816) can
choose different widths without touching the front end.

## D4 — Pointer size
**Status:** Accepted (2026-12-27)

Pointer size is a target property. 6502 targets use 16 bits (64 KiB address
space); a future 65816 target will use larger pointers. The IR is width-agnostic
about pointer size; no front-end code may assume 16.

## D5 — Control flow
**Status:** Accepted (2026-12-27)

`return` is mandatory. `for`, `break` and `continue` are included in v1: they are
cheap in the parser and in code generation and are required by any non-trivial
loop test. Explicit labels and `goto` are deferred to a later version but the
parser and IR are kept label-friendly so adding them is not a rewrite.

## D6 — Declarations
**Status:** Accepted (2026-12-27)

Declarations may appear anywhere within a block. Using a name before its
declaration in the same scope is diagnosed: a **warning** by default
(`-Werror`-style promotion for user code is a later question). The diagnostic
must not prevent error recovery.

## D7 — `const`
**Status:** Accepted (2026-12-27)

`const` declarations are compile-time value substitutions: a `const` with a
constant initialiser occupies no storage and is folded at the point of use.
Assignment to a `const` object is a hard error. Runtime protection is not
attempted.

## D8 — Defined behaviour where C is undefined
**Status:** Provisional (review when other targets and floating point land)

- Signed overflow wraps (two's complement); no trapping.
- Division truncates toward zero; remainder takes the sign of the dividend.
- Division by zero is diagnosed for constant expressions; for non-constant
  expressions it calls a runtime helper whose behaviour is "loop forever or
  return 0" — decided at M6, documented in `docs/abi-6502.md`.
- Shift counts ≥ width yield 0. Negative shift counts are diagnosed when
  constant; otherwise unspecified.

## D9 — Evaluation order
**Status:** Accepted (2026-12-27)

Evaluation order is defined left-to-right with a sequence point after each
operand of `&&`, `||`, `,` (if added) and each function argument. This is a
deliberate divergence from C's "unspecified" and is what makes the 6502 backend
mechanical: the code generator may assume a single, documented order.

## D10 — Assembler
**Status:** Accepted (2026-12-27)

Generated assembly targets **ca65** in its default `6502` mode. The emitter sits
behind an interface so that other assemblers or a direct machine-code emitter can
be added later. Other ca65 modes (`6502X`, `W65C02`, …) may be added later as
new targets, not as flags on this one.

## D11 — External linkage / name mangling
**Status:** Accepted (2026-12-27)

C-- identifier `foo` refers to assembler symbol `_foo`. One convention, applied
uniformly to functions and data, documented in `docs/abi-6502.md`.

## D12 — Test execution on 6502
**Status:** Provisional (final choice at M6)

The harness must not require an emulator: e2e cases `SKIP` cleanly when the
emulator is absent, so `make check` passes on a bare checkout. Candidate
emulators: Fake6502, O2, cc65's `sim6502`. The runner is selected by an
environment variable so the choice stays a config decision, not a code change.

## D13 — Implementation language and toolchain
**Status:** Accepted (2026-12-27)

C++17, built by GCC with GNU Make. No third-party C++ dependencies; the only
external tools are the assembler and the emulator used by e2e tests. Exceptions
are not used for control flow: diagnostics go through the diagnostic engine, and
violated internal invariants abort (an ICE is a bug, not a message).

## D14 — Warning policy for our own build
**Status:** Accepted (2026-12-27)

`-Wall -Wextra -Wpedantic -Werror` plus `-Wshadow -Wconversion
-Wsign-conversion -Wdouble-promotion -Wformat=2 -Wswitch-enum -Wcast-qual
-Wundef`. The build must stay clean; a new warning is fixed, not silenced. If a
flag ever has to be relaxed, that is a decision recorded here.

## D15 — Diagnostic identities
**Status:** Accepted (2026-12-27)

Every diagnostic has a stable ID: `E####` (error) and `W####` (warning). Tests
match IDs, not message text. The catalogue is `docs/diagnostics.md`, created at
M1 alongside the first real diagnostic.

## D16 — Exit statuses
**Status:** Accepted (2026-12-27)

`0` success · `1` compilation failed (diagnostics emitted) · `2` usage error ·
`3` internal error. Used by the harness and by any future driver script.

## D17 — retired
Never assigned. The number is retired rather than reused, per the ID-stability
rule established at M1.

## D18 — Golden test acceptance
**Status:** Accepted (2026-12-27)

`make accept` rewrites `expect*` files. It is never run as part of a passing
build; the regenerated diff is reviewed like any other change.

## D19 — Editor integration
**Status:** Accepted (2026-12-27)

`compile_commands.json` is generated from the Makefile's flags
(`make compile-commands`), so IntelliSense cannot drift from the build. It is
git-ignored and regenerated, not hand-edited.

## D20 — Source file extension
**Status:** Accepted (2026-12-27)

`.c--` is the conventional extension for C-- source. The compiler does not
enforce it.

## D21 — Integer promotions (closes O1)
**Status:** Accepted (2026-12-27)

C-exact: operands of rank below `int` promote to `int` (32 bits on this target)
before arithmetic, and results are truncated on store. Measured on the 6502 at
M8; reconsider only with data.

## D22 — `else if` spelling (closes O2)
**Status:** Accepted (2026-12-27)

Only the standard `else if` spelling is accepted in v1. `elseif` is not a
keyword; if it is ever wanted it is a lexer alias, not a new construct.

## D23 — Numeric literal syntax
**Status:** Accepted (2026-12-27)

- Integer literals are decimal only. Leading zeros are decimal: `010` is 10, not
  octal. This is a deliberate divergence from C.
- `0x`/`0X` prefixes are diagnosed (E0009), not parsed; the whole run is
  consumed so the error is reported once.
- No suffixes in v1.
- Values are parsed to 64 bits; a literal that does not fit is diagnosed (E0007).

## D24 — Character and string literals
**Status:** Accepted (2026-12-27)

- Both must close on the same line; a newline inside is E0004/E0005.
- `''` is E0003 (empty character constant).
- Multi-character character constants are not diagnosed by the lexer; value-range
  checking is M4.
- Escape sequences are shared between character and string literals.

## D25 — Escape sequences
**Status:** Accepted (2026-12-27)

Supported: `\\ \' \" \n \t \r \0` and `\x` followed by **one or two** hex digits.
This bounds C's unbounded greedy `\x` rule; `\x414` lexes as `\x41` then `4`.
An unrecognized escape is E0006 and recovery consumes only the backslash, so the
following character is lexed normally.

## D26 — Comments
**Status:** Accepted (2026-12-27)

`//` and non-nesting `/* */`. An unterminated block comment is E0008 and consumes
to end of file.

## D27 — Diagnostic rendering and notes
**Status:** Accepted (2026-12-27)

`path:line:col: severity ID: message`; location-less diagnostics omit the prefix.
Notes carry no ID. Every diagnostic in the catalogue has a test that asserts its
ID.

## D28 — Byte-based columns; non-ASCII outside literals
**Status:** Accepted (2026-12-27)

Columns count bytes, not UTF-8 code points. Bytes ≥ 0x80 are opaque inside
literals and comments but are **not** identifier characters outside them; they
produce E0002.

## D29 — License
**Status:** Accepted (2026-12-27)

The project is MIT-licensed. New source files carry
`// SPDX-License-Identifier: MIT`. Existing files are not
retro-fitted (handled manually by the maintainer).

## D30 — Preprocessor scope
**Status:** Accepted (2026-12-27)

Flag `#define`/`#undef` and `#ifdef`/`#ifndef`/`#else`/`#endif` only. No macro
expansion, no `#if` expressions, no `#include` of macro arguments. `#undef` of an
undefined flag is a no-op, matching C. A lone `#` is a null directive (no-op).

## D31 — Directive detection
**Status:** Accepted (2026-12-27)

A `#` introduces a directive iff it is the first token on its line; whitespace
and comments may precede it. This falls out of the pull-based lexer: comments
produce no tokens, so a directive inside a block comment is invisible.

## D32 — Include search path
**Status:** Accepted (2026-12-27)

`#include "name"` searches the directory of the *including* file first, then each
`-I` path. `#include <name>` searches `-I` paths only. Paths are joined with `/`.

## D33 — Include depth limit, not cycle detection
**Status:** Accepted (2026-12-27)

Mutual includes between two headers are legal in C and rely on include guards, so
"file already on the include stack" is *not* an error. Instead, nesting is capped
at 200 (GCC's default); exceeding it is diagnosed once (E0018) and recursion
stops.

## D34 — Diagnostics in skipped blocks
**Status:** Accepted (2026-12-27)

Lexer diagnostics inside a conditionally-compiled-out block are suppressed. The
mechanism is a muted flag on the DiagnosticEngine, toggled per token by the
preprocessor.

## D35 — Null directive
**Status:** Accepted (2026-12-27)

A lone `#` is a no-op, matching C.

## D36 — Macro-like `#define`
**Status:** Accepted (2026-12-27)

`#define NAME(...)` is diagnosed (E0016) and defines no flag. It is not silently
accepted as a flag define.

## D37 — Source file identity
**Status:** Accepted (2026-12-27)

`SourceManager::AddFile` dedupes by exact path string, so the same file reached
via the same path yields one FileId. Different relative paths to the same file
are distinct FileIds; canonicalisation is deferred.

## D38 — Malformed directive arguments
**Status:** Accepted (2026-12-28)

malformed #define/#undef/#ifdef argument lists are diagnosed as E0020, distinct from E0010 (unsupported directive).
---

## Open questions

| ID | Question | Recommendation |
|----|----------|----------------|
| ~~O1~~ | *Closed by `D21`.* Integer promotion policy for `char`/`short` arithmetic. With `int` = 32 bits, strict C promotion makes every `char` operation 32-bit. | Follow C promotion rules exactly; measure on the 6502 at M8 and reconsider only with data. |
| ~~O2~~ | *Closed by `D22`.* Spelling of `elseif`. The brief wrote `elseif`; C writes `else if`. | Accept `else if` only in v1; add `elseif` as a keyword alias later if wanted. |
| O3 | `sizeof`, conditional operator `?:`, comma operator. | Deferred; `?:` is trivial and may be pulled forward if a test needs it. |
| O4 | `unsigned` types. | Deferred (all types signed in v1, per D3). |
| O5 | Function pointers, arrays of pointers, pointer-to-pointer. | Deferred; the IR must not make this hard. |
| O6 | `switch`, `goto`, labels. | Deferred; label-friendly parser/IR (D5). |
| O7 | Variadic functions (`printf`). | Deferred; provide fixed-arity runtime helpers instead. |
| O8 | `static`, `extern`, `volatile`. | `extern` likely needed at M7 for the runtime; `static`/`volatile` deferred. |
| O9 | `struct`, `enum`, `typedef`, unions. | Deferred by the brief. |
| O10 | Floating point. | Deferred by the brief. |
| O11 | Project license. | Undecided; no SPDX headers are added until this is settled. |
| O12 | Final emulator for e2e tests. | Decide at M6 with real code-size and cycle data. |
