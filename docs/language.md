# C-- language definition (v1 draft)

Status: **draft, growing with the milestones.** Text in *Provisional* is not yet
covered by tests. Every behavioural claim here traces to a decision in
`docs/decisions.md`.

C-- is an informal subset of C written on paper before it is written in
assembly. It is not a hosted language: there is no standard library in v1.

## 1. Translation unit and files

- A translation unit is one `.c--` file plus whatever `#include` pulls in.
- Recommended extension: `.c--` (D20). The compiler does not enforce it.
- Source is UTF-8; the compiler treats bytes ≥ 0x80 as opaque inside string and
  character literals and comments.

## 2. Types

| Type | Width | Signedness | Notes |
|------|-------|-----------|-------|
| `char`  | 8 bits  | signed | range −128 … 127 |
| `short` | 16 bits | signed | |
| `int`   | 32 bits | signed | |
| `long`  | 64 bits | signed | expensive on 8-bit targets |
| pointers| target-dependent (16 bits on 6502) | — | D4 |
| arrays  | bare minimum: zero-terminated `char` sequences only | | |
| `void`  | function return type only | | |

No floating point, no `struct`/`enum`/`typedef`/`union`, no `unsigned` in v1
(O4, O9, O10).

### 2.1 Value model

- Integers are two's complement; overflow wraps silently (D8).
- Values are stored little-endian in the target's memory (see `docs/abi-6502.md`).
- Conversion between integer types is by value: truncation on narrowing,
  sign extension on widening. There is no unsigned type, so no sign/unsigned
  comparison divergence in v1 — but the *comparison code generator* is still
  written width-aware and signedness-aware so that adding `unsigned` later is
  additive.

### 2.2 Integer promotions  *(Provisional — O1)*

v1 follows C: operands of rank below `int` are promoted to `int` before
arithmetic. Consequence on the 6502 target: `char` and `short` arithmetic is
performed at 32 bits and truncated on store. This is measured, not assumed
away, at M8/M9.

## 3. Constants

- Integer literals are decimal only; leading zeros are decimal (`010` is 10, not
  octal). `0x`/`0X` are diagnosed, not parsed (D23). No suffixes in v1.
- A literal whose value does not fit in 64 bits is diagnosed (E0007).
- Character literals: `'a'`, with escapes per D25. Must close on the same line.
- `true` is `1`, `false` is `0` (D2). Both are keywords of type `int`.
- A boolean *result* is always normalised to exactly `0` or `1`.

## 4. `const`

`const` declares a compile-time value. A `const` with a constant initialiser is
folded at the point of use and occupies no storage (D7). Assignment to a `const`
object is an error. `const` on a pointer parameter (`const int *p`) is not
enforced beyond "read-only through this name" in v1.

## 5. Operators

Precedence follows C. Supported in v1:

| Level | Operators |
|-------|-----------|
| postfix | `a[b]`, `f(a)` |
| unary | `+ - ! ~ * &` (unary) |
| multiplicative | `* / %` |
| additive | `+ -` |
| shift | `<< >>` |
| relational | `< > <= >=` |
| equality | `== !=` |
| bitwise AND | `&` |
| bitwise XOR | `^` |
| bitwise OR | `|` |
| logical AND | `&&` |
| logical OR | `||` |
| assignment | `=` |

Not supported in v1: compound assignment, `?:`, the comma operator, `sizeof`,
`->`, `goto`, labels, casts other than implicit conversions *(O3)*.

### 5.1 Defined behaviour (D8, D9)

- Evaluation order is left-to-right with a sequence point after each operand of
  `&&`, `||` and after each function argument.
- `&&` and `||` short-circuit and yield `0`/`1`.
- `!` yields `0`/`1`.
- Shifts by ≥ width yield `0`; negative constant shift counts are diagnosed.
- Division truncates toward zero; `%` takes the sign of the dividend.
- Pointer arithmetic is minimal: `p + n`, `p - n`, `p - q`, comparison, and
  dereference. No pointer arithmetic across objects, no relational ordering
  guarantees between unrelated objects beyond what the target provides.

## 6. Statements

- Block `{ ... }` — introduces a scope for symbols (D6).
- Declaration statement — may appear anywhere in a block; use before declaration
  is a warning (D6).
- `if (expr) statement [else if (expr) statement]* [else statement]` *(O2)*.
- `while (expr) statement`
- `do statement while (expr);`
- `for (init; cond; step) statement` — desugared to the above in the front end.
- `break`, `continue`, `return [expr]`.
- Empty statement `;`.

## 7. Functions

- A function must be declared before use; the declaration supplies the prototype
  used for argument conversion and return conversion.
- Full recursion is supported, limited by the target stack (see
  `docs/abi-6502.md` § "Stack").
- Only the types in §2 may appear in a signature. Function pointers are out of
  scope in v1 (O5).
- No variadic functions in v1 (O7).

## 8. Scopes and storage

- Global scope: one namespace per translation unit.
- Block scope: lexical, nested; a block may shadow an outer name (a warning is
  optional in a later version).
- No `static`, no storage-class keywords other than `const` in v1 (O8).

## 9. Pointers and arrays

- `&x` yields a pointer to `x`; `*p` dereferences.
- An array name in an expression decays to a pointer to its first element.
- Arrays exist only to support zero-terminated character sequences: indexing,
  `&s[0]`, and pointer arithmetic over them.
- String literals are read-only byte sequences with an implicit terminating `NUL`.
  Duplicate-literal merging is optional and not guaranteed.

## 10. Preprocessor

- `#include "file"` searches the including file's directory, then `-I` paths.
  `#include <file>` searches `-I` paths only (D32).
- `#define NAME` and `#undef NAME` define and clear flags. No macro expansion.
- `#ifdef`, `#ifndef`, `#else`, `#endif` select source text. Nesting is allowed;
  a duplicate `#else` is diagnosed.
- A `#` is a directive introducer iff it is the first token on its line (D31).
- Include nesting is capped at 200 (D33).
- Diagnostics inside a conditionally-compiled-out block are suppressed (D34).
- Directives inside a conditionally-compiled-out block are not processed, except the conditional directives themselves, which must balance.

## 11. Diagnostics

Errors and warnings carry stable IDs (`E####`, `W####`) — D15. The catalogue is
`docs/diagnostics.md`; tests assert on IDs, never on wording (D27).

## 12. Not supported in v1 (explicit)

Floating point, `struct`/`enum`/`typedef`/`union`, `unsigned`, function
pointers, variadic functions, `switch`, `goto`, labels, compound assignment,
`sizeof`, casts, `static`/`extern`/`volatile` (except as noted at O8), the
standard library.
