## Direct answer: nothing is missing — 4 is the correct count, and my "5" was wrong

Your tree is exactly right. The mistake is mine: in the M0 verification block I wrote `make check # 5 cases: help, version, unknown-option, no-input, (input-file once M1 lands)`. That parenthetical was a placeholder for an M1 case, not an M0 case, but I wrote "5" as if it were present. The M0 suite is **4 cases**. No file is absent.

Two notes on files you have that I failed to list in the M0 manifest — both are required, and you were right to add them:

| Case | File you have | Required content | Why |
|---|---|---|---|
| `cli/help` | `flags` | `--help` | Without it no option is passed, so the driver takes the no-input path and the `expect.contains` assertions fail |
| `cli/version` | `flags` | `--version` | Same reason |
| `cli/unknown-option` | `flags` | `--definitely-not-an-option` | As specified |
| `cli/no-input` | `flags` | *(empty, 0 bytes)* | As specified; an empty file is the correct way to say "no extra flags" |

`$(cat ...)` strips the trailing newline, so a final newline in each `flags` file is fine.

## One file worth a deliberate decision: `cli/no-input/expect`

You have an `expect` file there that I did not specify. The harness only compares when the file exists, so:

- If it is **0 bytes**, keep it — it is a meaningful assertion that the diagnostic goes to stderr and stdout stays empty. That is a real property worth pinning.
- If it is non-empty, `make check` would be failing that case; since your suite is green it is presumably empty.

Confirm with `wc -c tests/cli/no-input/expect`. I'd keep it and note the convention in `docs/testing.md`: *an empty `expect` file asserts empty stdout; it is not the same as an absent file.* (Beware `make accept`: it writes both `expect` and `expect.err` for every case, so running it would create `expect`/`expect.err` across the whole suite. That is expected behaviour, not corruption — review the diff, per D18.)

## The genuine gap: `--stages` is untested

`main.cc` implements `--stages` and the README/DoD workflow depends on it as the progress dashboard, but no case exercises it. Adding it now makes the count 5 legitimately:

`tests/cli/stages/flags`
```
--stages
```

`tests/cli/stages/expect.contains`
```
pipeline stages
preprocess
codegen
```

After that: `make check` → `5 passed, 0 failed, 0 skipped`.

## Prove the harness can fail

A test harness that cannot fail is not a gate, and it is the foundation for M1–M10. Run this negative control once and record the result:

```sh
cp tests/cli/version/expect.contains /tmp/ec.bak
printf 'this-string-is-not-in-the-output\n' >> tests/cli/version/expect.contains
make check; echo "exit=$?"    # expect: 4 passed, 1 failed, exit=1
cp /tmp/ec.bak tests/cli/version/expect.contains
make check                    # expect: 5 passed, 0 failed
```

If the middle invocation does not exit non-zero, stop and fix the harness before M1 — everything downstream depends on `make check` being able to say no.

## M0 checklist, closed

- `tests/`: 4 cases (→ 5 with `stages`), harness executable in git's index (`git ls-files -s tests/harness/run.sh tools/*.sh` must show `100755`).
- `src/`: `main.cc`, `support/version.hh`, `support/version.cc` — the Makefile now errors with `missing required source file(s)` if any go missing.
- `tools/`: `gen_compile_commands.sh`, `ci.sh`.
- `docs/`: `decisions.md`, `language.md`, `abi-6502.md`, `coding-style.md`, `testing.md`.
- Root: `Makefile`, `README.md`, `.gitignore`, `.editorconfig`, `.vscode/*`.
- `make clean && make && make check && make compile-commands` green; `tools/ci.sh` green.

We deliberately do not pin the test *count* in any doc — it changes every milestone and would only generate churn.

## Before M1: four decisions are still unanswered

I asked these at the end of M0 and they are still open. M3 (parser) is where O1 and O2 become expensive to change, so they are worth settling now rather than at M3:

1. **O1 — integer promotions.** With `int` = 32 bits, C-exact promotion makes every `char`/`short` operation 32-bit on the 6502. My recommendation: C-exact, measured at M8.
2. **O2 — `elseif` spelling.** My recommendation: `else if` only in v1.
3. **D1 — `=>`.** Confirm it was a typo for `>=`, giving `< > <= >= == !=`.
4. **O11 — license.** Blocks SPDX headers, so it blocks M1's new files.

Answer those (or tell me to proceed on the recommendations and record them as Accepted) and I'll produce the M1 file set: source manager, token types, lexer, diagnostic engine with `E####`/`W####` IDs, `--dump-tokens`, and the `tests/tokens/` + `tests/diag/` cases.
