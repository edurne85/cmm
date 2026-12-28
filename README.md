# cc--

A compiler for **C--**, an informal subset of C, targeting the MOS 65x02 family.
C-- is the language you write on paper before you write the assembly by hand;
this project makes that step mechanical.

Status: **M0 — scaffolding.** No compilation happens yet; see the milestone
table below and `--stages` on the built binary.

## Building

```
    make # build/cc-- make check # run the test suite make clean
```
Requirements: a C++17 compiler (GCC), GNU Make, POSIX shell. No third-party
libraries. E2e tests additionally need ca65 and a 6502 emulator; they skip
cleanly when those are absent.

## Layout
```
src/            compiler sources (support/, pre/, parse/, sema/, ir/, backend/)
tests/          test cases; tests/harness/run.sh is the runner
tools/          helper scripts (compile_commands.json generation, CI)
docs/           language definition, ABI, decision record, style, testing
runtime/        C-- / assembly runtime library (M6+)
targets/        target descriptions (M6+)
```

## Milestones

| # | Milestone | Status |
|---|-----------|--------|
| M0 | Scaffolding: layout, build, harness, docs | [done](https://github.com/edurne85/cmm/releases/tag/milestone-M0) |
| M1 | Lexer, source manager, diagnostics, `--dump-tokens` | [done](https://github.com/edurne85/cmm/releases/tag/milestone-M1) |
| M2 | Preprocessor (`#include`, flag `#define`, conditionals) | not started |
| M3 | Parser → AST, `--dump-ast` | not started |
| M4 | Semantics: scopes, types, conversions, `const` folding | not started |
| M5 | IR, lowering, verifier, `--emit-ir` | not started |
| M6 | 6502 backend v0 + runtime + e2e on an emulator | not started |
| M7 | Language completion: pointers, arrays, strings, recursion | not started |
| M8 | Register allocation, ZP management, peephole | not started |
| M9 | Minimal optimizer | not started |
| M10 | Packaging and documentation | not started |

## Documents

- [`docs/language.md`](docs/language.md) — the language
- [`docs/abi-6502.md`](docs/abi-6502.md) — target ABI (provisional)
- [`docs/decisions.md`](docs/decisions.md) — decision record and open questions
- [`docs/coding-style.md`](docs/coding-style.md) - coding style guidelines for this project
- [`docs/testing.md`](docs/testing.md) - testing guidelines and instructions
- [`docs/diagnostics.md`](docs/diagnostics.md) - catalogue of error and warning IDs

## Definition of done (per milestone)

1. Builds clean under the warning policy (D14).
2. New tests exist for every new behaviour; the whole suite passes.
3. `docs/decisions.md` updated for any decision made or deferred.
4. `docs/language.md` / `docs/abi-6502.md` updated if user-visible behaviour changed.
5. No problems reported by VS Code in any new or updated file.
6. One milestone, one commit/tag, suite green.
