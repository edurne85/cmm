# Coding style

## C++

- C++17 (D13). No third-party dependencies.
- Files: `snake_case.cc` / `snake_case.hh`; include guards `CC_<PATH>_HH`.
- Naming: types `PascalCase`, functions and variables `snake_case`, constants
  and macros `UPPER_SNAKE`, namespaces lowercase.
- Include order: the file's own header, then project headers, then system
  headers; each group alphabetically, separated by a blank line.
- Prefer `std::string`, `std::vector`, `std::optional`, `std::variant` over
  hand-rolled containers. Allocate AST/IR nodes from arenas, never per node.
- No exceptions for control flow. Diagnostics go through the diagnostic engine;
  violated internal invariants abort (an ICE is a bug).
- Warnings are part of the definition of done (D14). A new warning is fixed, not
  suppressed. If a flag must be relaxed, record it in `docs/decisions.md`.
- 4-space indent, no tabs, 100-column soft limit, LF endings, final newline.
- Exit status is derived from the diagnostic engine's error count (D16). No stage
  and no helper decides the process exit code on its own; report diagnostics and
  let the driver aggregate.

## Shell

- POSIX `sh`, `set -u` at minimum, quoted expansions, no bashisms unless the
  file is explicitly bash and says so.
- Scripts are executable in the repository (`git ls-files -s` must show mode
  100755).

## Documentation

- Markdown, LF, final newline, ATX headings.
- Prose is wrapped for review, not for rendering.
- Every behavioural claim in `docs/language.md` or `docs/abi-6502.md` cites a
  decision ID from `docs/decisions.md`.

## Editor cleanliness (definition of done)

No file in a milestone may introduce a problem report in VS Code. For C++ this
means the build is clean under D14 *and* `compile_commands.json` is up to date
(`make compile-commands`). Run `tools/ci.sh` before committing.
