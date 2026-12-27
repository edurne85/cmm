Three defects, two of them mine and one a doc error caused by my fix being wrong. The test suite did exactly its job here — it caught all three — and my "21 passed" prediction was wrong.

## 1. Exit status: the driver ignored the diagnostic engine

**Root cause.** In `dumpTokensForAll` I updated `status` only in the missing-file branch:

```cpp
if (file == cc::kNoFile) { ...; status = kExitCompilationFailed; continue; }
```

The lexer reported E0006 correctly, but nothing ever read `diagnostics.any_errors()`, so the function returned `kExitOk` and the process exited 0. Every one of the eight `exit` = 1 cases was affected.

**Fix.** Make the diagnostic engine the single source of truth for the exit status, rather than per-branch bookkeeping. This also fixes the E0001 message, which I had reduced to just the quoted path instead of the catalogue text:

### `src/main.cc` — replace `dumpTokensForAll`

```cpp
int dumpTokensForAll(const std::vector<std::string>& inputs) {
  cc::DiagnosticEngine diagnostics;
  cc::SourceManager sources;
  diagnostics.set_source_manager(&sources);

  for (const std::string& path : inputs) {
    const cc::FileId file = sources.AddFile(path);
    if (file == cc::kNoFile) {
      cc::Diagnostic diagnostic;
      diagnostic.id = cc::kIdCannotOpenInputFile;
      diagnostic.severity = cc::Severity::kError;
      diagnostic.message = std::string("cannot open input file '") + path + "'";
      diagnostics.report(diagnostic);
      continue;
    }

    cc::Lexer lexer(sources, file, diagnostics);
    const std::vector<cc::Token> tokens = lexer.LexAll();
    dumpTokens(tokens);
  }

  // D16: exit 1 whenever any error was reported, regardless of which stage
  // produced it or how many files were involved. Warnings never change the
  // status.
  return diagnostics.any_errors() ? kExitCompilationFailed : kExitOk;
}
```

The local `int status` variable goes away entirely; the return statement is the only place the exit code is decided.

### `docs/coding-style.md` — add to the C++ section

```markdown
- Exit status is derived from the diagnostic engine's error count (D16). No stage
  and no helper decides the process exit code on its own; report diagnostics and
  let the driver aggregate.
```

That rule is what would have prevented this: the bug was a *local* variable tracking a *global* property.

## 2. `ACCEPT: parameter not set`

**Root cause.** `run.sh` assigns `accept=${ACCEPT:-0}` at the top and then tests `$ACCEPT` — the unassigned name — at line 110. Under `set -u` that aborts the script. It only fires on the failure path (`case_ok != 1`), which is why it stayed hidden until the exit-status bug made eight cases fail.

### `tests/harness/run.sh` — one line

```sh
    if [ "$accept" = "1" ]; then
```

While you are in the file: `mismatch` is assigned in three places and never read. Delete it, or use it — dead variables under `set -u` are harmless but they are noise that invites the same mistake as `$ACCEPT`.

## 3. Your `@CASE@` fix is correct; my documentation was not

My version stripped `tests/` from `name` for display and then reused the stripped value as a path. Your `tests/${name}` is right. Two follow-ups:

### `docs/testing.md` — correct the `@CASE@` section

```markdown
## `@CASE@`

Inside a case's `flags` file, `@CASE@` expands to the case directory **including**
the `tests/` prefix, relative to the repo root (e.g. `tests/tokens/empty`). Use
it to reference a case's own `input.c--` without hard-coding a path. Substitution
happens in `flags` only, not in `expect` files.
```

### One fragility worth writing down

Your `escape-unknown` output shows `2:1 end-of-file`, which means that input file ends with a newline. The EOF token's location therefore depends on the exact bytes of every `input.c--`, and editors that add a final newline will shift it. The goldens in `tests/tokens/{simple,keywords,operators,numbers,comments,literals}` assume the byte-exact contents specified in the M1 test table. Add to `docs/testing.md`:

```markdown
## Input files are data, not prose

`input.c--` files are compared byte-exactly by the EOF token's location, which
depends on whether the file ends with a newline. Do not let an editor append one;
if a golden shifts, the input file changed, not the compiler.
```

## Verify

```sh
make clean && make compile-commands && make && make check
# expect: 21 passed, 0 failed, 0 skipped

# the negative control from the M0 close-out now also exercises the $accept path
printf 'nope\n' >> tests/tokens/empty/expect
make check; echo "exit=$?"     # expect: 20 passed, 1 failed, exit=1  (no ACCEPT error)
git checkout -- tests/tokens/empty/expect

make accept && git diff --stat  # must show nothing; if it shows anything, a golden drifted
```

If `make accept` produces a non-empty diff after the fix, stop and show me the diff — that would mean a golden drifted for a reason other than the three bugs above.

## Still open

**O11 (license)** remains the only undecided item, and it blocks SPDX headers on every new file from M2 onward. It does not block M2, so I can start on the preprocessor (`#include`, flag `#define`, `#ifdef`/`#ifndef`/`#else`/`#endif`, line markers across includes, `tests/pre/`, IDs E0010+) whenever you confirm the three fixes are in.
