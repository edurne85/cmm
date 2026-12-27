# Testing

## Principles

1. Every milestone adds tests for the behaviour it introduces, in the category
   that owns that behaviour.
2. Tests assert on **identities** (diagnostic IDs, IR node kinds), not on prose.
3. Golden files are regenerated only by `make accept`, and the resulting diff is
   reviewed like any other change (D18).
4. A test that is skipped must say why in a `skip` file.

## Categories

| Directory | Owns | Created |
|-----------|------|---------|
| `tests/cli/` | command line, exit statuses, option parsing | M0 |
| `tests/tokens/` | lexer | M1 |
| `tests/pre/` | preprocessor | M2 |
| `tests/parse/` | AST dumps | M3 |
| `tests/sema/` | type checking, diagnostics | M4 |
| `tests/ir/` | lowering and verification | M5 |
| `tests/codegen/` | emitted assembly | M6 |
| `tests/e2e/` | compile → assemble → link → run | M6 |

## Case contract

See the header of `tests/harness/run.sh`. Summary: a case directory may contain
`flags`, `exit`, `expect`, `expect.err`, `expect.contains`,
`expect.err.contains`, `stdin`, `skip`. Paths inside `flags` are interpreted
relative to the repository root; the harness `cd`s there first.

## Running

```
make check                 # everything
make check TEST='cli/*'    # one category
make check TEST='e2e/fib'  # one case
make accept                # regenerate golden files, then review
```

## Emulator-dependent cases

E2e cases require a 6502 emulator (D12). They must `SKIP`, not fail, when no
emulator is configured, so that `make check` passes on a bare checkout. The
emulator command comes from the environment, never from a hard-coded path.

