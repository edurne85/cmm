The user wants me to implement M0: scaffolding — repo layout, Makefile skeleton, coding standard, docs/decisions.md seeded with D1–D12, emulator choice, stub binary that builds and passes an empty `make check`. Also produce initial docs/decisions.md, docs/language.md, docs/abi-6502.md.

I should produce a concrete set of files. Let me be careful about scope: M0 is scaffolding. Deliverables:

- repo layout
- Makefile (all, check, clean, install)
- CI script (optional, keep simple)
- coding standard (docs/coding-style.md)
- docs/decisions.md, docs/language.md, docs/abi-6502.md
- stub `cc--` binary
- test harness wired into `make check`
- commit stamped with hash/version

Also the new DoD criterion: no problems reported by VS Code in any new or updated file. That means: clean compilation with -Wall -Wextra -Werror and no IntelliSense errors; I should add a `.vscode/` config maybe (settings.json, tasks.json, c_cpp_properties.json) to make VS Code sane. Hmm, adding .vscode files — "no problems reported by VS Code" — I could add `.vscode/settings.json` and `.vscode/c_cpp_properties.json` to pin the compiler and include path. That's reasonable for M0. But careful: adding .vscode files to a repo is often disliked. I'll include them but keep minimal, and mention it.

Language choice: C++17 or C11? The brief said "built with C/C++". I earlier recommended C++17. Let's stick with C++17 as recommended in the plan (the plan says C++17 with -Wall -Wextra -Werror). Hmm, but I didn't explicitly commit to C++ in the plan doc... I said "Host build with GCC + GNU Make". In §2 I said no implicit conversions etc. Let me decide: C++17, no exceptions except fatal diagnostics; use std::optional/variant/vector/string/unordered_map. Actually to keep M0 minimal and robust, maybe plain C11 is simpler for VS Code cleanliness? I'll go with C++17 since the plan leaned that way and it eases later data structures. I'll note it in decisions as a new decision D13 (implementation language). Actually I should add new decision entries for things decided now: D13 implementation language C++17; D14 test emulator choice; D15 golden file regeneration; D16 diagnostic ID scheme. Let me keep the decisions doc with D1..D12 recorded as decided, plus new ones D13+.

Emulator choice: Fake6502 (falls), O2, sim6502. Fake6502 is a well-known free emulator by Michael Fargo, MIT-ish license, has a CLI that can run a binary and capture output. sim6502 comes with cc65 — but requires cc65 install. For M0, I should make the emulator pluggable with a configure step: `make check` skips 65x02 e2e tests if the emulator isn't available (with a clear SKIP message), so M0 can pass with an empty suite. That satisfies "empty make check passes" while being honest.

I need to be careful: the user wants me to actually implement M0 now. So I should output the files. Since this is a chat, I produce file contents in a structured way with paths, plus a tree listing, plus verification instructions. That's the deliverable. I cannot run commands. I should state expected results and how to verify.

Let me design the repo layout:

```
.
├── Makefile
├── README.md
├── .gitignore
├── .vscode/
│   ├── settings.json
│   ├── tasks.json
│   └── c_cpp_properties.json
├── config/
│   └── version.mk            (maybe overkill; use git describe in Makefile)
├── src/
│   ├── main.cc               (CLI entry, M0 stub)
│   ├── support/
│   │   ├── version.hh
│   │   └── ...
├── include/cc/...            maybe not yet
├── docs/
│   ├── decisions.md
│   ├── language.md
│   ├── abi-6502.md
│   ├── coding-style.md
│   ├── testing.md
│   └── roadmap.md
├── tests/
│   ├── harness/
│   │   ├── run.sh            (test runner)
│   │   └── ...
│   ├── unit/                 (M1+ tokens, sema, etc.)
│   └── e2e/
├── runtime/
│   └── mos6502/              (empty placeholder + README)
├── targets/
│   └── mos6502/              (empty placeholder)
└── tools/
    └── ci.sh
```

Keep it lean but forward-looking. Don't create too many empty dirs (git doesn't track empty dirs — need .gitkeep or README). I'll put README.md in placeholder dirs where useful, or .gitkeep.

M0 stub binary: what should it do? "a stub `cc--` binary that echoes the pipeline stages and exits". So: parse `--help`, `--version`, maybe `--dump-stages`. And it should have a real skeleton: version from git describe baked in via -D. Tests: a `tests/unit/cli/` set with expected stdout for --version/--help. But the DoD says empty suite passes at M0; I can add a couple of trivial smoke tests to prove the harness works — that's better than an empty suite: the harness itself gets tested. I'll add 2-3 smoke tests: `--version` matches a pattern, `--help` exit 0, unknown option → exit code + diagnostic on stderr. Hmm, but golden tests for --help text will churn. Use pattern-based expectations (regex/substring) for M0, documented in testing.md.

Let me think about what "no problems reported by VS Code" implies practically: -Wall -Wextra -Werror clean, no missing includes, no unused params (use (void) or omit names), no warnings from clang-tidy? VS Code C/C++ extension reports IntelliSense errors. Provide c_cpp_properties.json with compileCommands or defines. Simplest robust: generate compile_commands.json via Makefile (`make compile_commands.json` using bear? not available). Alternative: set c_cpp_properties includePath and defines matching the Makefile. I'll do a simple approach: Makefile has a target that writes `.vscode/c_cpp_properties.json`? That's over-engineering. I'll hand-write c_cpp_properties.json with `compileCommands: "${workspaceFolder}/build/compile_commands.json"` and have the Makefile generate a minimal one for the single translation unit(s) — actually generating compile_commands.json for a multi-file build by hand is easy if we compile with a rule that appends to a file. Let me do: the Makefile compiles each .cc and appends a JSON entry to build/compile_commands.json. That's a neat, dependency-free approach. It's a bit of shell quoting though. Simpler: since M0 has few files, write compile_commands.json generation with a `COMPILE_COMMANDS` accumulation using sed on CXXFLAGS. Let me keep it simple and robust:

```make
compile_commands.json: $(OBJECTS)  # no, needs compile to happen
```

Approach: rule `build/%.o: src/%.cc` runs the compile and then appends an escaped command. Use `printf '%s' "$(CXX) $(CXXFLAGS) -c $< -o $@"` with JSON escaping (backslashes doubled for Windows paths). Keep POSIX-only assumption and document it. That works.

Hmm — is that too much for M0? It's ~10 lines of Makefile and it directly serves the VS Code DoD criterion. I'll include it, with `make compile-commands` as a phony target and note it in the coding standard/testing docs.

Let me now decide C++ standard flags: `-std=c++17 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion`? -Wconversion will be painful later; but for M0 with a tiny file it's fine and it's a good discipline. Maybe include -Wconversion but allow it to be relaxed? I'll include a strict set: `-Wall -Wextra -Wpedantic -Werror -Wshadow -Wcast-qual -Wconversion -Wsign-conversion -Wold-style-cast`? That last one is annoying with ca65? Not yet. Let's use: `-Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion -Wformat=2 -Wswitch-enum -Wnull-dereference -Wno-unused-parameter`? No, don't suppress unused-parameter; just write code without unused params.

I'll define CXXFLAGS strictly but keep an `CXXFLAGS_STRICT` vs base split? Keep it simple: one strict set, documented, with an escape hatch note (override via `make CXXFLAGS+=...`).

Now the stub binary design. M0 stub should establish CLI shape without implementing anything:

- `cc-- --version` → prints something like `cc-- 0.0.0-m0 (git <hash>, <date>)` — but git hash makes golden tests churn. Use pattern-based test.
- `cc-- --help` → usage, exit 0.
- `cc-- --stages` (or `--dump-pipeline`) → prints the pipeline stage list (this is the "echoes the pipeline stages" deliverable) — useful as a progress dashboard during development.
- `cc-- --diagnostic-ids`? no, M1.
- Unknown option → diagnostic to stderr, exit 2.
- No input file → usage error.

Exit codes convention: 0 success, 1 compilation errors, 2 usage error, 3 internal error (ICE). Document in docs.

Also M0 should include the version stamping: `git describe --always --dirty` at build time, fallback when not a git repo (tarball builds). Makefile:

```make
GIT_DESCRIBE := $(shell git describe --always --dirty --tags 2>/dev/null || echo unknown)
```

Careful: `-Werror` and unused macros fine.

Also the "empty test suite passes" — with my smoke tests, `make check` runs 3 tests. I need the harness to be real: a runner script that discovers test cases. Design the harness now (it grows through M1–M10):

tests/
  harness/run-tests.sh — discovers directories, runs each test's `expect` script?

Simplest extensible design: each test is a directory under tests/<category>/<name>/ with a manifest. Categories: unit (token, parse, sema, ir, codegen), e2e, pre. For M0 the only category is `cli`.

Harness contract (document in docs/testing.md):
- Test dir contains `test.sh`? or `case.toml`? Keep to POSIX shell + simple files.
- Proposal: each test directory has a file `expect` (shell script) that runs the command and compares; plus `README`? Too freeform.

Let me define a small, stable convention:
- `tests/<category>/<name>/input.*` — inputs
- `tests/<category>/<name>/expected` — expected stdout (or regex file)
- `tests/<category>/<name>/expected.stderr`
- `tests/<category>/<name>/exit` — expected exit code (default 0)
- optional `tests/<category>/<name>/flags` — extra CLI flags
- optional `tests/<category>/<name>/emulator` / `run` for e2e later

Runner: iterate over dirs; for each, if a `skip` file exists → SKIP. Run `../../..` relative binary path via env `CC--`. Compare stdout/stderr/exit; print PASS/FAIL; summary; nonzero exit on any failure. Also `make accept` to regenerate expected files (guarded: requires `ACCEPT=1`).

That's a workable, minimal harness. I'll write it in POSIX sh (bash is fine; VS Code won't complain about shell). Provide `tools/ci.sh`.

For pattern-based expectations in M0 I said regex/substring. To keep the harness simple and uniform, use exact match by default, and support an `expected.match` file containing a POSIX ERE (one per line, all must match somewhere in stdout). Hmm, complexity. Alternative for M0: make `--version` output testable by having the version string itself be overridable: build with `-DCC_VERSION_STRING=...` and in tests use `--version` with `expected` containing a placeholder? No.

Cleaner: give the CLI a `--print-version-format`? Overkill.

Simplest: for M0, test only the *shape* that is stable:
1. `--help` exits 0 and stdout contains "Usage:" (substring check).
2. `--bogus-option` exits 2 and stderr is non-empty.
3. `--stages` exits 0 and stdout's first line is "cc-- pipeline stages" and contains "lex", "parse", "sema", "ir", "codegen" lines.

Substring check support: add optional file `expect-substr` listing strings that must appear in stdout. That's a small harness feature. I'll support `expect-exact` (default `expected`) and optional `expect-contains` (substring list) and `exit`. Keep it: files `exit`, `expect` (exact stdout), `expect.stderr`, `expect-contains` (substring list), `flags`, `skip`.

Actually for M0 maybe just 2 tests to limit churn: help exits 0 & contains "Usage"; unknown option exits 2. Plus a version test using expect-contains for "cc--". Fine, 3 tests.

Now, the user said the DoD includes "No problems reported by VS Code in any new or updated file." For shell scripts and markdown, VS Code reports problems only with extensions; for .cc/.hh it's the C/C++ extension. I should ensure clean compile and add .vscode settings that disable noisy things? No — better: provide settings that make IntelliSense match the build (compileCommands) so there are no false problems. I'll note in the coding standard that M0's DoD item is satisfied by: (a) `make` with -Werror clean, (b) `.vscode/c_cpp_properties.json` pointing at compile_commands.json.

Files to write. Let me enumerate the actual content:

1. `README.md` — short: what it is, build, test, layout, status.
2. `Makefile`
3. `.gitignore`
4. `.vscode/settings.json`, `.vscode/tasks.json`, `.vscode/c_cpp_properties.json`, maybe `.vscode/extensions.json`
5. `src/main.cc`
6. `src/version.hh` (+ maybe `src/version.cc`), or header-only generated `build/version.hh`? Cleaner: `src/support/version.hh` with a generated `build/cc/version_generated.hh`? For M0 keep it in-tree: `src/support/version.hh` defines macros set by -D with fallbacks. Let's do: `src/support/build_info.hh` that includes generated `build_info_generated.hh` if present? Too fancy. Simplest: Makefile passes `-DCC_PROJECT_VERSION=\"...\"` etc., and `src/support/version.hh` provides fallbacks with `#ifndef`. That's clean and VS Code-clean (IntelliSense will use defines from c_cpp_properties — I should add the same defines to c_cpp_properties.json to avoid squiggles: define CC_PROJECT_VERSION etc. there).

Actually simpler and more robust: `src/support/version.hh` declares `namespace cc { const char* projectVersion(); ... }` implemented in `src/support/version.cc` where the values come from macros with fallbacks. Fine.

7. `src/cli.hh` / `src/cli.cc`? For M0 a single `src/main.cc` plus `src/support/version.cc` is enough; but establishing module boundaries early is good. I'll do:
   - `src/main.cc` (entry, arg parsing dispatch)
   - `src/support/version.cc` + `.hh`
   - `src/support/diagnostic.hh`? No — that's M1. Keep M0 minimal: main.cc + version. Maybe add `src/support/stages.cc`? Overkill; put the stage table in main.cc.

8. `docs/decisions.md`, `docs/language.md`, `docs/abi-6502.md`, `docs/coding-style.md`, `docs/testing.md`, `docs/roadmap.md` (optional — the plan is already in chat; a roadmap file is useful). The user asked for decisions.md, language.md, abi-6502.md explicitly. I'll add coding-style.md and testing.md (referenced by DoD) and maybe `docs/status.md` for milestone tracking. Keep to: decisions, language, abi-6502, coding-style, testing, and a top-level README with status. Add `docs/roadmap.md`? I'll fold milestone list into README or a `docs/milestones.md`. Let me include `docs/milestones.md` briefly — useful for the "by parts" workflow. Hmm, that's 6 docs; acceptable but let me merge: put milestone checklist into README.md. Good: README has layout, build, test, milestones status.

9. `tests/harness/run.sh`, `tests/cli/help/test.sh`? No — data-driven: `tests/cli/help/{flags,expect,exit}`, `tests/cli/unknown-option/{...}`, `tests/cli/version/{...}`.
10. `tools/ci.sh`
11. Placeholder dirs: `src/pre`, `src/parse`, `src/sema`, `src/ir`, `src/backend`, `runtime/mos6502`, `targets/mos6502`, `tests/e2e`. Use `.gitkeep` or short README. I'll add `runtime/mos6502/README.md` and `targets/mos6502/README.md`, `.gitkeep` for others. Actually don't create dirs that aren't needed yet — YAGNI. But the layout is part of M0's deliverable ("directory layout"). I'll create only what M0 uses plus documented future dirs in README's tree with "(M1+)" annotations. That keeps the repo clean. I'll create `src/support/` and `tests/` only, and list the planned layout in README.

Hmm, the user might prefer the full skeleton. I'll create the source dirs that M1/M2 will immediately need? No — keep clean; document planned layout. I'll mention it.

Now let me write actual content.

### Makefile

Needs: all, check/test, clean, install, compile-commands, run (M6+), accept. Use `?=` for overridables. Compile flags strict. Output to `build/`.

```make
# cc-- build
CXX      ?= c++
CXXSTD   ?= -std=c++17
WARNINGS := -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -Wsign-conversion \
            -Wdouble-promotion -Wformat=2 -Wswitch-enum -Wcast-qual -Wundef
CXXFLAGS ?= $(CXXSTD) $(WARNINGS) -Isrc $(EXTRA_CXXFLAGS)
...
```

Careful with `CXXFLAGS ?=` and user override — if user sets CXXFLAGS on command line, our warnings vanish. Use a separate variable `CC_FLAGS` that is always appended: `CXXFLAGS += $(WARNINGS) -Isrc`? Using `+=` on a command-line-defined variable: command-line variables override unless `override` is used. Use `override CXXFLAGS += ...`? That's heavy-handed but guarantees the DoD. I'll do: define `CC_WARN` and use `CXXFLAGS := $(CC_USER_CXXFLAGS) $(CC_WARN) ...`? Simpler: use `override CXXFLAGS += $(WARNINGS) -Isrc`. Hmm, `override` with `+=` in GNU make: yes, supported. But it also surprises. I'll use plain variables named CC_CXXFLAGS and allow `make CC_CXXFLAGS+=...` to append. Actually simplest and clear:

```make
CC_WFLAGS := -Wall ...
CC_CPPFLAGS := -Isrc
override CXXFLAGS := $(CXXFLAGS) $(CC_WFLAGS) $(CC_CPPFLAGS)
```

Hmm `override CXXFLAGS := $(CXXFLAGS) ...` — self-reference with override works? `override CXXFLAGS := $(CXXFLAGS) -Wall` — recursive expansion; should work since $(CXXFLAGS) refers to previous value... but after the override it refers to the new value → infinite? With `:=` it's expanded once at definition time using the previous value; self-reference in a `:=` is allowed and expands the *previous* definition? Actually in GNU make, `CXXFLAGS := $(CXXFLAGS) -x` is an error/infinite? It expands recursively lazily... With `:=` the right side is expanded immediately, at which point CXXFLAGS still has its old value, so it works (like `OBJS := $(OBJS) foo.o`). Yes, that's a known idiom and works. But make prints a warning? No warning. It's fine.

To avoid confusion, I'll name our flags separately and combine at the rule level:

```make
ALL_CXXFLAGS := $(CXXFLAGS) $(WARNFLAGS) $(CPPFLAGS_I)
build/%.o: src/%.cc
	$(CXX) $(ALL_CXXFLAGS) -MMD -MP -c $< -o $@
```

Cleaner. Good.

Version stamping:
```make
GIT_DESCRIBE := $(shell git describe --always --dirty --tags 2>/dev/null || echo v0.0.0-unknown)
GIT_HASH := $(shell git rev-parse --short HEAD 2>/dev/null || echo unknown)
BUILD_DATE := $(shell date -u +%Y-%m-%dT%H:%M:%SZ)
VERSION_FLAGS := -DCC_VERSION_STRING=\"$(GIT_DESCRIBE)\" -DCC_GIT_HASH=...
```
Quoting through shell/make is fiddly. Use `-CCC_VERSION=\"...\"`? Let me define:

```make
CC_DEFS := -DCC_VERSION_STRING='"$(GIT_DESCRIBE)"' -DCC_BUILD_HOST='"$(shell uname -sm 2>/dev/null || echo unknown)"'
```
In Makefile, `'"$(X)"'` yields the literal `"value"` passed to the compiler. Good.

compile_commands.json generation: in the object rule, append a JSON line. Need JSON escaping of the command: backslashes → `\\`, quotes → `\"`. Our command contains `\"` from -D args... which in JSON needs `\\\"`. Messy. Simpler: generate compile_commands.json in a dedicated target that emits one entry per source file with a canonical command built from variables, escaping only `"` and `\`. Let me write a small awk/sed escape:

```make
compile_commands.json: $(SOURCES) | build
	@{ \
	  echo '['; \
	  first=1; \
	  for src in $(SOURCES); do \
	    cmd="$(CXX) $(ALL_CXXFLAGS) -c $$src -o /dev/null"; \
	    esc=$$(printf '%s' "$$cmd" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g'); \
	    ...
	  done; \
	} > $@
```

This is getting long for a Makefile recipe. Alternative: put the generator in `tools/gen-compile-commands.sh`. That's cleaner and testable. But then M0 needs that script — fine, it's small.

Hmm. Is compile_commands.json worth it? The VS Code DoD criterion pushes toward it. I'll include a small script `tools/gen_compile_commands.sh` (POSIX sh) and a phony target. Keep it simple: it writes entries for each source file with the same flags, using a here-doc and a sed escape.

Let me just write it carefully.

Actually — simpler alternative that satisfies VS Code cleanly: `c_cpp_properties.json` with `includePath`, `defines`, `cppStandard`, `intelliSenseMode`. Then no compile_commands.json needed at all, and no drift risk if we keep defines in sync manually (documented). But drift is real. Compromise: generate compile_commands.json AND have c_cpp_properties point to it, with `defines` also set as fallback? If compileCommands is set, defines in the file are ignored for that config. I'll go with compile_commands.json as primary — it can't drift — and note in coding-style.md that `make compile-commands` must be re-run after changing flags.

Decision: include `tools/gen_compile_commands.sh`.

Let me write the script:

```sh
#!/bin/sh
# Generate compile_commands.json for the VS Code / clangd C/C++ extension.
set -eu
: "${CXX:=c++}"
out="${1:-compile_commands.json}"
srcs=$(cd "$(dirname "$0")/.." && ls src/*.cc src/*/*.cc 2>/dev/null || true)
...
```

Globbing in sh: `ls src/*.cc` may fail if none; use a find. Let's write:

```sh
#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cxx=${CXX:-c++}
std=${CXXSTD:--std=c++17}
warn="-Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -Wsign-conversion"
flags="$std $warn -I$root/src"
defs='-DCC_VERSION_STRING="\"v0\"" ...'
```

The -D string quoting duplicates Makefile knowledge → drift. Better: have the Makefile *pass* the flags to the script: `tools/gen_compile_commands.sh "$$ALL_CXXFLAGS"`. Then no duplication.

Script reads flags from argv[1], finds sources under src/, writes JSON.

```sh
#!/bin/sh
# usage: gen_compile_commands.sh "<compiler flags>" [out.json]
set -eu
flags=$1
out=${2:-compile_commands.json}
root=...
tmp=$out.tmp
{
  printf '[\n'
  first=1
  for f in $(find "$root/src" -name '*.cc' | sort); do
    [ $first -eq 1 ] || printf ',\n'
    first=0
    cmd="$cxx_placeholder $flags -c $f -o $root/build/$(basename $f).o"
    ...
  done
}
```

JSON escaping in sh: use sed on the whole command string: `esc=$(printf '%s' "$cmd" | sed 's/\\/\\\\/g; s/"/\\"/g')`. OK.

Write file atomically with mv. Print summary.

Fine.

### src/main.cc

M0 stub. Structure:

```cpp
// src/main.cc
#include "support/version.hh"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
```

Features: `--help`, `--version`, `--stages`, positional input files accepted but rejected with "not implemented" until M1? The brief says stub echoes pipeline stages. Behavior:

- No args → usage to stderr, exit 2? Or print usage exit 0? Convention: exit 2 usage error. Document.
- `--help` → usage stdout exit 0.
- `--version` → version lines stdout exit 0.
- `--stages` → pipeline table stdout exit 0.
- Unknown option starting with `-` → stderr diagnostic, exit 2.
- Input files given → stderr "error: compilation not implemented (M1+)" exit 3? Use exit 1? Define exit codes: 0 ok, 1 compile errors, 2 usage, 3 internal. Input given → exit 1 with "error: not implemented". Hmm, that's a "not implemented" not an error. I'll use exit 2? Let me define: 2 = usage/invalid invocation; 1 = diagnostics emitted for the input; and add "not implemented" as usage-ish → exit 2? I'll say: any input file at M0 produces `cc--: error: compilation is not implemented yet (see docs/milestones.md)` on stderr and exit code 1. Simpler: keep 1 = "compilation failed". Document that M0 never gets past that.

Actually, to reduce test churn, maybe `--stages` should be the "echo the pipeline stages" thing and the M0 stub should not accept input files at all (treat any positional as unknown → usage error). But accepting-and-failing gives an early exit-code contract test. I'll include the positional handling with exit code 1 and a test.

Keep the code tight, no warnings. Use a small struct for the stage table.

Version info printed:
```
cc-- 0.0.0-m0 (v0.0.0-14-gabc1234-dirty, built 2026-...)
```
Hmm, version string from git describe. Plus host info. Keep to one line for --version, more detail with --version --verbose? Keep single line.

`--stages` output: a list of pipeline stages with implementation status:
```
stage  source      (M1)  not implemented
stage  lex         (M1)  not implemented
...
```
That's a nice progress dashboard. I'll include stages: pre, lex, parse, sema, lower/ir, verify, opt, codegen, emit. Mark implemented ones as we go — but hardcoding statuses means editing later; that's fine and it's the point (a dashboard). Maybe derive status from a compile-time macro list? Just keep a table with a `implemented` bool field; M0 sets all false.

Hmm, -Wconversion etc. Keep code simple to avoid warnings: avoid implicit narrowing, use std::string, printf with %s only or use std::cout? Using <cstdio> with printf and format strings: `-Wformat=2` fine.

Let me write main.cc:

```cpp
// SPDX-License-Identifier: MIT  -- do we want a license? The brief says free software tools; the project license is undecided.
```
License is a decision — add to decisions as open (D16?). I'll add an open item "License: undecided (provisional MIT)" and not put SPDX headers yet, or put SPDX only once decided. I'll flag it in decisions.md as pending and avoid headers for now. Good catch — mention in README as TBD.

main.cc content:

```cpp
#include "support/version.hh"

#include <cstdio>
#include <string>
#include <vector>

namespace {

struct Stage {
  const char* name;
  const char* milestone;
};

constexpr Stage kStages[] = {
    {"pre", "M2"}, ...};

void printUsage(std::FILE* out) { ... }
int runStages() { ... }
} // namespace

int main(int argc, char** argv) { ... }
```

Careful with -Wconversion: comparisons int vs size_t in loops → use `for (std::size_t i = 0; i < std::size(kStages); ++i)` and include <cstddef>.

Exit codes enum. Let me write it.

Also: should main.cc be the only file? Add `src/support/version.hh/.cc`. version.hh:

```cpp
#ifndef CC_SUPPORT_VERSION_HH
#define CC_SUPPORT_VERSION_HH
namespace cc {
const char* versionString();   // e.g. "v0.0.0-m0-dirty"
const char* buildStamp();      // e.g. "2026-12-27T...Z"
const char* hostString();
}
#endif
```

version.cc defines fallbacks:
```cpp
#include "support/version.hh"
#ifndef CC_VERSION_STRING
#define CC_VERSION_STRING "v0.0.0-unknown"
#endif
...
namespace cc {
const char* versionString() { return CC_VERSION_STRING; }
}
```
With -Wundef enabled, `#ifndef` is fine (ifndef doesn't trigger -Wundef; -Wundef warns on undefined identifiers in #if). Good, use #ifndef only.

Now the test harness script. Write `tests/harness/run.sh` in POSIX sh:

```sh
#!/bin/sh
# cc-- test harness (M0 skeleton). See docs/testing.md for the contract.
set -u
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
build="$root/build"
cc_bin="${CC--:="$build/cc--"}"   # hmm env var naming
```

Env var: `CC_BIN`. Let's write:

```sh
cc_bin=${CC_BIN:-$build/cc--}
if [ ! -x "$cc_bin" ]; then echo "error: $cc_bin not built" >&2; exit 1; fi
pass=0 fail=0 skip=0
for case_dir in $(find "$root/tests" -mindepth 2 -maxdepth 2 -type d | sort); do ...
```

find -mindepth/-maxdepth is GNU/BSD; acceptable (we target POSIX-ish with GNU tools; document). Or use shell globbing: `for case_dir in "$root"/tests/*/*/; do` — simpler and portable. Use that with null handling: if no match, the literal pattern remains → check `[ -d "$case_dir" ]`.

Per case: read optional files:
- `flags` (single line, appended to command line)
- `exit` (expected exit code)
- `expect` (exact stdout)
- `expect.err` (exact stderr)
- `expect.contains` (substring list)
- `skip` (reason) → skip

Run: `$cc_bin $(cat flags) < input?` For M0 CLI tests, no stdin. Keep: run with stdin from /dev/null to avoid hangs. Capture stdout/stderr to temp files. Compare with `cmp -s`.

Print `ok`/`FAIL`/`SKIP` lines with case name; summary; exit 1 if any fail.

Also support `ACCEPT=1` to rewrite `expect`/`expect.err` — do it? It's a documented feature (`make accept`). Implement minimally: if ACCEPT=1 and content differs, copy captured to expected file and count as pass-with-note. I'll implement it; it's ~10 lines and saves pain later. But careful: don't implement for expect.contains.

Also `make check` should pass when the suite is "empty" — it isn't empty now (3 cases). Fine.

Makefile targets: `check`/`test` → build then run harness. `accept` → ACCEPT=1 make check. `clean`, `distclean`, `install` (PREFIX, installs bin + docs?), `compile-commands`, `help`.

install: install binary to $(PREFIX)/bin and docs to $(PREFIX)/share/doc/cc--? Keep minimal: bin only, plus docs optional. I'll implement bin + docs install.

.gitignore: build/, compile_commands.json, *.o, *.d, .vscode? No, keep .vscode tracked (it's project config). Ignore `compile_commands.json` at root (generated).

.vscode files:
- settings.json: `{"C_Cpp.default.compileCommands": "${workspaceFolder}/compile_commands.json", "files.trimTrailingWhitespace": true, ...}`. Also `"editor.rulers": [100]`? Keep modest: compileCommands, files.insertFinalNewline, files.trimTrailingWhitespace, files.trimFinalNewlines, editor.insertSpaces. Also `search.exclude` for build/.
- tasks.json: build (make), test (make check), clean. Use `$WORKSPACE_ROOT`? Deprecated variable is `${workspaceFolder}`. Provide problems matcher? Keep simple: three tasks, `make` as default build task.
- c_cpp_properties.json: point to compile_commands.json for Linux/Mac configs.
- extensions.json: recommend none? skip.

Also `.editorconfig`? Nice, cheap, helps consistency. Include it. VS Code respects .editorconfig only with an extension; harmless. I'll include it — small.

Hmm, keep the file count sane. Files: README.md, Makefile, .gitignore, .editorconfig, .vscode/{settings,tasks,c_cpp_properties}.json, src/main.cc, src/support/version.{hh,cc}, tests/harness/run.sh, tests/cli/{help,version,stages,bad-option,input-file}/{flags,expect,...}, tools/gen_compile_commands.sh, tools/ci.sh, docs/{decisions,language,abi-6502,coding-style,testing}.md. That's ~25 files, many tiny test fixtures. Reasonable for M0.

Maybe reduce test cases to 3: help, bad-option, input-file. And version tested via contains? I'll do 4: help, version, unknown-option, input-file-not-implemented. Each needs 1-3 fixture files. Let me minimize fixtures:

- tests/cli/help/: `expect` (exact stdout? help text will churn) → use `expect.contains` with "Usage:" and `exit` = 0. 2 files.
- tests/cli/version/: `expect.contains` with "cc--" → 1 file (+ exit default 0).
- tests/cli/unknown-option/: `flags` = `--definitely-not-an-option`, `exit` = 2, `expect.err.contains`? My harness has exact `expect.err` only. Add `expect.err.contains`? Simplify: harness supports `expect.contains` (stdout substrings) and `expect.err.contains` (stderr substrings) and optional exact `expect`/`expect.err`. For unknown-option: exit=2, expect.err.contains = "error:". 2 files.
- tests/cli/input-file/: flags = a nonexistent or real file, exit=1, expect.err.contains="not implemented". 2 files.

Plus a `skip` file example? Skip that; document.

Let me finalize harness semantics precisely in docs/testing.md:

Per test directory `tests/<category>/<name>/`:
- `flags` — optional, one line, appended to the command line.
- `exit` — optional, expected exit status (default 0).
- `expect` — optional, exact expected stdout.
- `expect.err` — optional, exact expected stderr.
- `expect.contains` — optional, one substring per line; each must appear in stdout.
- `expect.err.contains` — optional, one substring per line; each must appear in stderr.
- `skip` — optional; presence skips the case, contents are the reason.
- `stdin` — optional; fed to the process (default /dev/null).
Later categories add more (e2e: `asm`, `link`, `expected.out`).

Harness compares bytes exactly; ignores trailing whitespace? No, exact.

Now docs content. These need to be substantive since the user asked for "initial versions ... with the specs and decisions defined so far."

**docs/decisions.md**: ADR-style. Each decision: ID, title, status (Accepted/Proposed/Deferred), date (2026-12-27 per the prompt header), context, decision, consequences. Record D1–D12 as decided (with the user's answers), plus new ones from this stage:
- D13 implementation language: C++17, no exceptions across module boundaries? Define: internal errors via `assert`/abort in debug; diagnostics via a Diagnostic engine in M1. Let's state: C++17, GCC, no RTTI/exceptions policy TBD? Keep: C++17, -std=c++17, no exceptions used for control flow; errors reported through the diagnostic engine; internal invariant violations abort.
- D14 test emulator: primary = Fake6502 (Michael Fargo) for M6+; harness must degrade to SKIP when absent; alternate sim6502 (cc65). Actually the user said D12 "as recommended" = pick one at M0. I'll pick Fake6502 as primary with a pluggable runner, and document the interface. Note license check needed (Fake6502 is MIT-ish/"free"). Mark as provisional pending a license review, and the harness must not require it at M0.
- D15 assembler: ca65 default 6502 mode (from D10) — covered.
- D15 (new): diagnostic IDs scheme, e.g. `E0001`/`W0001`? Define format: `[CCE0001]`? Let's define: diagnostic IDs of the form `E` + 4 digits for errors, `W` + 4 digits for warnings, listed in `docs/diagnostics.md` (M1). Hmm, adding a doc we don't create yet; just define the scheme in decisions.md and say the catalogue lands at M1.
- D16: exit code convention.
- D17: license undecided (pending).
- D18: build system: GNU Make only, no autotools/cmake; host tools: GCC (g++), GNU make, POSIX sh; no external C++ library dependencies.
- D19: golden test acceptance workflow (`make accept`).
- D20: `=>` removed → operator set final list including `<=` and `>=`? The brief listed `<`, `>`, `<=`, `=>`, `==`, `!=` — with the typo fixed it's `<=` and presumably `>=` intended too. Wait: the original list was `<`, `>`, `<=`, `=>`, `==`, `!=`. If `=>` was a typo for `<=`, then `<=` appears twice and `>=` is missing! The user said "The `=>` operator in the original prompt was a typo. The compiler should support the standard `<=` operator instead." But `<=` was already in the list. So the intended set is probably `<`, `>`, `<=`, `>=`, `==`, `!=`. I should flag this: confirm that `>=` is also supported (obviously it should be — a comparison set without `>=` would be bizarre). I'll record D1 as: `=>` was a typo for `>=`; the supported set is `<`, `>`, `<=`, `>=`, `==`, `!=`, and note the ambiguity was resolved by including both `<=` and `>=`. Good — that's an honest reading and I should call it out rather than silently produce a language missing `>=`.

Also D6 consequence: use-before-declaration → warning (not error). Define warning ID and the rule: within a block, a name used before its declaration in the same TU is a diagnostic (`W...`), and the parser must recover (treat as undeclared? or as a tentative declaration?). C89-ish behaviour: implicit int declaration. Our choice: emit warning and treat as an error? User said "at least a warning" → so warning minimum, could be error. Decide: warning by default, promotable to error with `-Werror` (which we build with... careful: our own build uses -Werror for our code, not for compiled C-- code). Default: warning. Define it as `W0002`-ish in M4. Note in language.md.

D2 consequence for language.md: `true` is 1, `false` is 0; truthiness is non-zero. Note divergence from C where `true` is 1 anyway (stdbool.h true is 1), so this actually matches C better. Also note: with `true`=1, `~true` = -2 etc. And bool as int type: what type are `true`/`false`? Define them as keywords of type... The brief says booleans are basic integer values. Decide: `true`/`false` are keywords yielding type `bool` which is an alias for `int`-sized? Or their own type? v1: treat as keywords of type `int`-compatible? Let me define in language.md: there is no `bool` type keyword in v1; `true` and `false` are keywords of type `int` (the target's `int`, 32 bits per D3) with values 1 and 0. Hmm — but then `char c = true;` stores 1. Fine. But should `true` have type `int` or something narrower? Keep `int`. Note as provisional (D21?). I'll fold into D2's consequences and list as an open item to revisit when `unsigned`/`_Bool` arrives.

Also language.md needs: type table with widths (char 8, short 16, int 32, long 64, pointer target-dependent 16 on 6502), all signed, no unsigned in v1 (note: what about `unsigned` keyword? deferred). Operators table with precedence (C precedence), semantics of each, defined behaviours (div by zero, overflow wrapping, shift counts), statements, scopes, const, preprocessor, function declaration/call rules, recursion, string literals, arrays as minimal (zero-terminated char arrays only? The brief: "Keep array support to the bare minimum to allow handling zero-terminated strings").

Also: what's the "value/range" model: two's complement, wrapping, truncation on assignment, conversion rules (C usual arithmetic conversions but with our width table). Pointer arithmetic minimal. Evaluation order left-to-right (D9). Sequence points.

abi-6502.md: ZP map, calling convention, frame layout, value representation (little-endian, sign extension rules), register usage, branch range, jump table bug workaround, crt0/memory map, name mangling (D11 underscore prefix), stack direction and limits, cycle/size notes, deferred items. Must be marked as provisional/pending validation at M6.

Let me now write everything concretely. I need to be careful that the code actually compiles warning-free under -Wconversion -Wsign-conversion -Wpedantic etc. Let me draft main.cc carefully.

```cpp
// src/main.cc -- cc-- driver entry point (M0 skeleton).

#include "support/version.hh"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace {

// Process exit status codes; see docs/decisions.md (D16).
enum ExitStatus : int {
  kExitOk = 0,
  kExitCompilationFailed = 1,
  kExitUsage = 2,
  kExitInternalError = 3,
};

struct StageInfo {
  const char* name;
  const char* milestone;
};

constexpr StageInfo kStages[] = {
    {"pre", "M2"},
    {"lex", "M1"},
    {"parse", "M3"},
    {"sema", "M4"},
    {"ir", "M5"},
    {"verify", "M5"},
    {"optimize", "M9"},
    {"codegen", "M6"},
    {"emit", "M6"},
};

void printUsage(std::FILE* out) {
  std::fputs("usage: cc-- [options] file...\n", out);
  std::fputs("\noptions:\n", out);
  std::fputs("  --help          show this message and exit\n", out);
  std::fputs("  --version       show version and build information\n", out);
  std::fputs("  --stages        list compiler pipeline stages and their status\n", out);
  std::fputs("\nSee docs/language.md for the language definition and docs/decisions.md for the\n", out);
  std::fputs("record of design decisions.\n", out);
}
```

-Wpedantic with fputs fine. Using `std::fputs` — ok.

Note: `constexpr StageInfo kStages[]` in an anonymous namespace inside a .cc: fine (internal linkage).

printStages:
```cpp
void printStages() {
  std::printf("cc-- %s: pipeline stages\n", cc::versionString());
  for (std::size_t i = 0; i < std::size(kStages); ++i) {
    std::printf("  %-9s %s\n", kStages[i].name, kStages[i].milestone);
  }
}
```
`%-9s` fine.

main:
```cpp
int main(int argc, char* argv[]) {
  std::vector<std::string> inputs;
  bool want_help = false, want_version = false, want_stages = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") { want_help = true; }
    else if (arg == "--version") { want_version = true; }
    else if (arg == "--stages") { want_stages = true; }
    else if (arg.rfind("-", 0) == 0) {  // hmm
      std::fprintf(stderr, "cc--: error: unknown option '%s'\n", arg.c_str());
      ...
    } else inputs.push_back(arg);
  }
```
Detect "starts with -": use `!arg.empty() && arg[0] == '-'`. Simpler than rfind.

Behavior ordering: unknown option → print usage to stderr + exit 2. If want_help → print usage stdout exit 0 (help wins). If want_version → print version exit 0. If want_stages → print stages exit 0. If inputs non-empty → error not implemented, exit 1. If nothing → usage to stderr exit 2.

Version output line: `cc-- v0.0.0-... (built 2026-... on Linux x86_64)`. Use fprintf with %s.

Note: mixing printf/fprintf — fine.

-Wconversion: no numeric conversions. `arg[0] == '-'` char compare fine.

One more: unused variable warnings if want_* not used — they are used.

Let me also ensure no `-Wmissing-field-initializers` etc. Fine.

Should I add `-Werror` to the *compiled C-- programs*? Not in M0.

Now version.cc:

```cpp
// src/support/version.cc
#include "support/version.hh"

#ifndef CC_VERSION_STRING
#define CC_VERSION_STRING "v0.0.0-unknown"
#endif
#ifndef CC_BUILD_STAMP
#define CC_BUILD_STAMP "unknown"
#endif
#ifndef CC_BUILD_HOST
#define CC_BUILD_HOST "unknown"
#endif

namespace cc {
const char* versionString() { return CC_VERSION_STRING; }
const char* buildStamp() { return CC_BUILD_STAMP; }
const char* buildHost() { return CC_BUILD_HOST; }
}  // namespace cc
```

version.hh as above with include guards.

Makefile: let me write it fully.

```make
# cc-- -- build file (M0 skeleton)
#
# Common targets:
#   make            build build/cc--
#   make check      build and run the test harness
#   make accept     regenerate golden test expectations (review the diff!)
#   make compile-commands  regenerate compile_commands.json for the editor
#   make install    install (PREFIX=/usr/local)
#   make clean      remove build output

CXX      ?= c++
CXXSTD   ?= -std=c++17
PREFIX   ?= /usr/local
BUILD    ?= build

WARN_FLAGS := -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion \
              -Wsign-conversion -Wdouble-promotion -Wformat=2 -Wswitch-enum \
              -Wcast-qual -Wundef -Wuseless-cast
CXXFLAGS  ?= -O2 -g
ALL_CXXFLAGS := $(CXXSTD) $(WARN_FLAGS) $(CXXFLAGS) -Isrc

SOURCES := $(wildcard src/*.cc src/*/*.cc)
OBJECTS := $(patsubst src/%.cc,$(BUILD)/%.o,$(SOURCES))
DEPS    := $(OBJECTS:.o=.d)
TARGET  := $(BUILD)/cc--

GIT_DESCRIBE := $(shell git describe --always --dirty --tags 2>/dev/null || echo v0.0.0-unknown)
GIT_HASH     := $(shell git rev-parse --short HEAD 2>/dev/null || echo unknown)
BUILD_STAMP  := $(shell date -u +%Y-%m-%dT%H:%M:%SZ)
BUILD_HOST   := $(shell uname -sm 2>/dev/null || echo unknown)

VERSION_DEFS := -DCC_VERSION_STRING='"$(GIT_DESCRIBE) $(GIT_HASH)"' ...
```

Hmm, keep version string = git describe; and hash separate? `git describe --always --dirty --tags` already includes short hash when no tags. Use `--dirty` marker. I'll set CC_VERSION_STRING to `"$(GIT_DESCRIBE)"` and CC_BUILD_STAMP `"$(BUILD_STAMP)"`, CC_BUILD_HOST `"$(BUILD_HOST)"`. Add GIT_HASH into version string? Redundant. Skip.

Note: `$(shell ...)` with `|| echo` inside make: works (sh -c).

Link: `$(CXX) $(ALL_CXXFLAGS) $(LDFLAGS) $(OBJECTS) -o $@`. LDFLAGS ?= (empty) and LIBS.

Rules with mkdir -p and dep files:
```make
$(BUILD)/%.o: src/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(ALL_CXXFLAGS) -MMD -MP -c $< -o $@
```

include -$(DEPS) guarded: `ifneq ($(DEPS),)` / `-include $(DEPS)`.

check:
```make
.PHONY: check test
check: $(TARGET)
	@CC_BIN=$(abspath $(TARGET)) tests/harness/run.sh
```
Hmm `$(abspath ...)` fine.

accept: `@ACCEPT=1 CC_BIN=... tests/harness/run.sh`

compile-commands: `tools/gen_compile_commands.sh "$(CXX) $(ALL_CXXFLAGS)" compile_commands.json` — but quoting the whole thing as one arg then the script splits it. Let me have the script take flags as a single string and use unquoted expansion for the JSON command (JSON consumers split on spaces; our flags have no spaces inside quotes except the -D values which contain `"` → escaped as `\"` in JSON, and clang handles that). Since -DCC_VERSION_STRING='"v1.0"' contains double quotes, in JSON we escape to `\"v1.0\"` — the compilation database consumer passes it through a shell-like parse; should be OK. Good enough for IntelliSense.

clean/distclean/install/help.

Also a `run` target placeholder? Skip (M6).

Let me write the harness script carefully in POSIX sh.

```sh
#!/bin/sh
# tests/harness/run.sh -- cc-- test harness.
#
# Contract for a test case directory tests/<category>/<name>/:
#   flags               optional, one line: extra arguments for cc--
#   exit                optional, expected exit status (default 0)
#   expect              optional, exact expected stdout
#   expect.err          optional, exact expected stderr
#   expect.contains     optional, one substring per line; all must appear in stdout
#   expect.err.contains optional, one substring per line; all must appear in stderr
#   stdin               optional, fed to the program (default: /dev/null)
#   skip                optional; presence skips the case, content is the reason
# See docs/testing.md.

set -u

harness_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$harness_dir/../.." && pwd)
cc_bin=${CC_BIN:-$root/build/cc--}
accept=${ACCEPT:-0}

if [ ! -x "$cc_bin" ]; then
    printf 'error: compiler not found at %s (run make)\n' "$cc_bin" >&2
    exit 1
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/cc--tests.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT INT HUP TERM

pass=0
fail=0
skip=0
failed_cases=""

for case_dir in "$root"/tests/*/*/; do
    [ -d "$case_dir" ] || continue
    name=${case_dir#"$root"/tests/}
    name=${name%/}
    ...
done
```

Note: `"$root"/tests/*/*/` glob with trailing slash; if no match, literal string, `[ -d ]` false → continue. Good.

Per case:
```sh
    if [ -f "$case_dir/skip" ]; then
        skip=$((skip + 1))
        printf 'SKIP %s (%s)\n' "$name" "$(cat "$case_dir/skip")"
        continue
    fi

    flags=""
    [ -f "$case_dir/flags" ] && flags=$(cat "$case_dir/flags")
    want_status=0
    [ -f "$case_dir/exit" ] && want_status=$(cat "$case_dir/exit")
    stdin_file=/dev/null
    [ -f "$case_dir/stdin" ] && stdin_file="$case_dir/stdin"

    out="$work/stdout"
    err="$work/stderr"
    status=0
    # shellcheck-disable? no
    $cc_bin $flags < "$stdin_file" > "$out" 2> "$err" || status=$?
```
Careful: `set -u` only (not -e), good. `$cc_bin $flags` unquoted for word splitting — intentional; shellcheck would complain but we don't run it. Use `set -f`? No, need splitting. Also pathname expansion on flags could mangle `*` — unlikely.

status capture: `cmd || status=$?` gives the exit status. Good.

Comparisons:
```sh
    case_status=0
    if [ "$status" -ne "$want_status" ]; then
        printf '  exit: expected %s, got %s\n' "$want_status" "$status"
        case_status=1
    fi
    if [ -f "$case_dir/expect" ]; then
        cmp -s "$out" "$case_dir/expect" || { printf '  stdout mismatch\n'; diff ...; case_status=1; }
    fi
```
For diagnostics, print a diff on failure (first N lines). Use `diff -u expected actual | head -40`? Keep: `sed -n '1,20p'`. I'll show diff truncated.

contains:
```sh
    if [ -f "$case_dir/expect.contains" ]; then
        while IFS= read -r needle; do
            [ -n "$needle" ] || continue
            grep -F -q -- "$needle" "$out" || { printf '  stdout missing: %s\n' "$needle"; case_status=1; }
        done < "$case_dir/expect.contains"
    fi
```
grep -F for fixed strings. Good.

ACCEPT: if case failed only due to content mismatch and ACCEPT=1, overwrite expect files. Implement: track whether mismatch is content-only, then copy. Let me implement simply: if ACCEPT=1 and the status matched but content differed, copy captured output into expect files (create if missing) and count as pass with "(accepted)". Keep it simple.

Summary:
```sh
printf '\n%d passed, %d failed, %d skipped\n' ...
[ "$fail" -eq 0 ] || exit 1
```

Also allow filtering: `make check TEST=cli/help`? Nice-to-have: accept a pattern argument: `tests/harness/run.sh [pattern]` filtering case names with case glob. Implement: `filter=${1:-*}` and match `case "$name" in $filter) ;; *) continue;; esac`. Careful with set -u and unquoted pattern. Add it — useful for the "by parts" workflow. And Makefile: `check TEST=...` → pass through. Let me add `TEST ?=` and pass `$(TEST)` (default `*`). If TEST contains a glob with spaces... fine.

Now the fixtures. Content:

tests/cli/help/expect.contains:
```
Usage:
cc--
options:
--help
```
Wait — expect.contains lines are substrings of stdout. "Usage:" appears; also our usage text says "usage:" lowercase in "usage: cc-- [options]". Hmm: I wrote `usage: cc-- [options] file...`. Then substring "Usage:" wouldn't match. Let me make usage print "usage:" and the test check for "usage:" and "--version" and "--stages". Fine.

tests/cli/help: files `expect.contains` (usage:, --version, --stages), `exit` = 0 (default, so maybe omit the file). I'll omit `exit` where 0 and rely on default. But being explicit is clearer for tests that expect non-zero. Keep default omission.

tests/cli/version/expect.contains: `cc--` — also maybe "built". Use contains: "cc--". And to avoid churn from git describe, don't check the version number.

tests/cli/unknown-option: `flags`: `--no-such-option`, `exit`: `2`, `expect.err.contains`: `unknown option`. Also check that stdout is empty? Not needed.

tests/cli/input-file: need an input file. Provide `tests/cli/input-file/input.c--`? The harness feeds flags only; the flags line can contain a path relative to... the harness runs with cwd = wherever make was invoked (root). Use a relative path `tests/cli/input-file/input.c--`? If someone runs the harness from elsewhere it breaks. Better: harness sets cwd to root and passes flags with `@case_dir@`? Simplest: support a placeholder substitution in `flags`: replace `@DIR@` with the case directory. Hmm, adds machinery. Alternative: the input file case can use a file the harness creates. Simplest: flags contains `tests/cli/input-file/empty.c--` and the harness `cd`s to root before running. Document that flags are interpreted relative to the repo root. I'll have the harness `cd "$root"` at start. Then relative paths in flags work. Good, and document it.

Also note the `--` handling: our M0 CLI treats any arg starting with `-` as an option → unknown. Fine.

Also the `.c--` extension: choose source extension. Let's define: `.c--` for C-- source (and `.chi`? no). Document in language.md: recommended extension `.c--`. Add that to decisions (D-new: file extension). Minor; mention in language.md.

Now docs. Let me write them with substance but not bloat.

**docs/decisions.md** — table of contents + ADR entries. Include: status legend, D1..D20ish. Let me enumerate final list:

- D1 comparison operators (`=>` typo → `>=`) — Accepted
- D2 boolean representation (`true`=1, `false`=0, truthiness = non-zero) — Accepted
- D3 integer widths — Accepted
- D4 pointer size target-dependent (16-bit on 6502) — Accepted
- D5 control flow additions (for/break/continue/return; labels+goto later) — Accepted
- D6 declarations anywhere; use-before-declaration warns — Accepted
- D7 const — Accepted
- D8 undefined/divergent behaviours defined — Accepted (provisional)
- D9 evaluation order left-to-right — Accepted
- D10 assembler: ca65, default 6502 mode — Accepted
- D11 name mangling: `_name` — Accepted
- D12 test emulator: pluggable; primary Fake6502 (provisional) — Accepted/Provisional
- D13 implementation language & build: C++17, GCC, GNU Make, no external deps — Accepted
- D14 warning policy for our own build (-Werror) — Accepted (part of D13? separate)
- D15 diagnostic IDs & catalogue — Accepted (catalogue at M1)
- D16 exit status convention — Accepted
- D17 license — Open
- D18 golden test acceptance (`make accept`) — Accepted
- D19 editor integration / compile_commands.json — Accepted
- D20 source file extension `.c--` — Accepted

Maybe also D21: scope of arrays/strings, D22: function prototypes required? Let me not over-expand; but a few important language-level open questions should be listed as "Open questions" section: unsigned types, function pointers, switch, goto, variadic, static/extern, struct, float, pointer-to-pointer, array-of-pointer, char signedness on target (spec says all signed → char signed on 6502).

Wait, D3 says char is 8 bits and signed. The brief says all built-in integer types are signed. So no `unsigned` in v1 → note as deferred, and `char` is signed (range -128..127) on the 6502 target. Document in language.md.

Let me write language.md sections:
1. Status of this document
2. File and translation unit
3. Types (table), value model, conversions
4. Constants and const
5. Operators (table with precedence, semantics, edge cases)
6. Statements (if/elseif/else? — note: C uses `else if`; the brief says "elseif"; define syntax: `else if` and/or `elseif` keyword? The brief wrote "if - elseif - else". I should decide: accept both `else if` (C-compatible) and... Hmm. This is a language decision worth flagging. I'll document that v1 accepts `else if` (standard C spelling) and also the single keyword `elseif`? That could confuse. Better: flag as an open question in decisions.md (D21: `elseif` spelling) with default = accept `else if` only (C-compatible), and note that if `elseif` is wanted it's a lexer alias. I'll list it in Open questions and implement `else if` in M3. Good.
   Also `while`, `do ... while`, `for`, `break`, `continue`, `return`, blocks, declaration statements, empty statement.
7. Functions (declarations, definitions, prototypes, recursion, calling convention ref to abi doc)
8. Scopes and storage (global/block; no static/local static in v1; note)
9. Pointers and arrays (minimal)
10. Strings and character literals
11. Preprocessor
12. Diagnostics (categories, IDs, use-before-declaration warning, -Werror for user code? maybe later)
13. Implementation-defined behaviours table (summary)
14. Not supported in v1 (explicit list)

abi-6502.md sections:
1. Status: provisional, to be frozen at M6
2. Target assumptions (base 6502, ca65 default 6502 mode; no 65C02 instructions)
3. Memory map table
4. Zero page allocation policy
5. Value representation (little-endian, widths, sign extension rules, no unsigned)
6. Calling convention (args, return, frame, frame pointer, cleanup, leaf functions, register preservation contract: A/X/Y are caller-saved)
7. Locals & frames (FP in ZP, frame ≤256 bytes, offsets, addressing modes used, recursion depth guidance)
8. Global data / .data/.bss/.rodata, string literal dedup
9. Name mangling & external symbols
10. Indirect access patterns and the page-crossing bug
11. Branch distance & code size
12. Stack usage & limits
13. Runtime library interface (names, signatures, calling convention; mul/div/shift helpers)
14. crt0 / startup (deferred to M6/M7)
15. Open items / validation plan at M6

That's a lot of content but the user asked for it. Keep each section tight.

Also README.md: project overview, status (M0 done), build/test instructions, layout tree, doc links, contributing/DoD.

And docs/coding-style.md: naming, file layout, headers/guards, includes order, error handling, no exceptions policy, comment style, warning flags, VS Code cleanliness requirement, line length 100?, 2-space indent? Let me pick: 4-space indent for C++, 2-space for docs/shell/Make? Make requires tabs for recipes. Define: C++ 4 spaces, no tabs; shell 4 spaces; Markdown 2-space lists. Naming: types/functions `PascalCase`? Common in Chromium style. Let's define: file names snake_case with .hh/.cc; classes/structs PascalCase; functions snake_case? Mixed conventions cause friction. Decide: types PascalCase, functions and variables snake_case, constants/macros UPPER_SNAKE, namespaces lowercase, file names snake_case. That's Google-ish. Document.

Also docs/testing.md: harness contract, categories, golden files, accept workflow, emulator tests (future), naming of tests, rule that every new feature adds tests, diagnostic-ID tests.

Let me now also double check: "No problems reported by VS Code in any new or updated file." For Markdown/shell/JSON, VS Code may report problems via extensions; I'll ensure JSON is valid, shell is sane. Mention in coding-style that the harness/`.vscode` files are kept problem-free and how to check.

One more consideration: should I include a `tools/ci.sh`? It just runs make clean, make, make check, plus compile-commands validity check (python -m json.tool? or `jq`). Keep: runs `make clean all check compile-commands` and verifies JSON parses with a tiny sh check? Use `python3 -c` if available else skip. Simpler: `tools/ci.sh` = `set -e; make clean; make all; make check; make compile-commands; git diff --exit-code -- docs`? no. Keep minimal: clean build + check + compile-commands generation, and echo the version. Fine.

Let me write out everything now. I'll present files with clear path headers and code fences. Use `sh`/`makefile`/`cpp`/`json`/`markdown` language tags.

Length: this will be long, but it's a scaffolding deliverable. I'll keep prose around the files short and end with verification steps + what's next (M1) + the open questions (elseif spelling, license, emulator, D1 `>=` confirmation).

Let me write the Makefile fully and double-check syntax.

```make
# cc-- build (M0 skeleton). See docs/coding-style.md and docs/testing.md.

CXX     ?= c++
CXXSTD  ?= -std=c++17
PREFIX  ?= /usr/local
BUILD   ?= build
TEST    ?= *

WARN_FLAGS := -Wall -Wextra -Wpedantic -Werror -Werror=vpspecific? no.
```

Just the list I had.

Careful: `-Wswitch-enum` with an enum used in a switch — fine.
`-Wcast-qual` fine. `-Wuseless-cast` is Clang-only! GCC doesn't have -Wuseless-cast. Remove it (would break with -Werror? unknown option → GCC warns "unregistered option"? Actually GCC errors on unrecognized -W options? GCC warns: "unregistered option ... was not valid" and with -Werror becomes an error. So remove Clang-only flags: -Wuseless-cast. Also -Wnull-dereference exists in GCC (yes, GCC 8+). I'll include a conservative set: -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion -Wformat=2 -Wswitch-enum -Wcast-qual -Wundef -Wvla? Skip -Wvla. Also -Wold-style-cast is GCC; could be noisy but fine — skip for now to reduce friction. Keep the list as above minus Clang-only.

Also note: `-Wformat=2` + fprintf with `%s` and c_str() fine.

Let me write final Makefile text:

```make
# cc-- -- GNU make build file (M0 skeleton)
#
# Targets:
#   make                 build build/cc--
#   make check           build and run the test suite (TEST=<glob> to filter)
#   make accept           regenerate golden expectations, then review the diff
#   make compile-commands regenerate compile_commands.json for the editor
#   make install          install the compiler and documentation
#   make clean            remove build output
#   make distclean        remove build output and generated editor files

CXX     ?= c++
CXXSTD  ?= -std=c++xx17?  no -> -std=c++17
PREFIX  ?= /usr/local
BUILD   ?= build
TEST    ?= *

WARN_FLAGS := -Wall -Wextra -Wpedantic -Werror \
              -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion \
              -Wformat=2 -Wswitch-enum -Wcast-qual -Wundef

CXXFLAGS   ?= -O2 -g
ALL_CXXFLAGS := $(CXXSTD) $(WARN_FLAGS) $(CXXFLAGS) -Isrc

SOURCES := $(wildcard src/*.cc src/*/*.cc)
OBJECTS := $(patsubst src/%.cc,$(BUILD)/%.o,$(SOURCES))
TARGET  := $(BUILD)/cc--

GIT_DESCRIBE := $(shell git describe --always --dirty --tags 2>/dev/null || echo v0.0.0-unknown)
GIT_BRANCH   := $(shell git rev-parse --abbrev-ref HEAD 2>/dev/null || echo unknown)
BUILD_STAMP  := $(shell date -u +%Y-%m-%dT%H:%M:%SZ)
BUILD_HOST   := $(shell uname -sm 2>/dev/null || echo unknown)

VERSION_DEFS := -DCC_VERSION_STRING='"$(GIT_DESCRIBE)"' \
                -DCC_BUILD_STAMP='"$(BUILD_STAMP)"' \
                -DCC_BUILD_HOST='"$(BUILD_HOST)"'

ALL_CXXFLAGS += $(VERSION_DEFS)
```

Hmm `ALL_CXXFLAGS += ...` after `:=` definition — fine.

Wait: if user runs `make CXXFLAGS="-O0"`, our ALL_CXXFLAGS still includes WARN_FLAGS and -Isrc. Good.

```make
.PHONY: all check test accept compile-commands install uninstall clean distclean help
.DEFAULT_GOAL := all

all: $(TARGET)

$(TARGET): $(OBJECTS)
	@mkdir -p $(dir $@)
	$(CXX) $(ALL_CXXFLAGS) $(LDFLAGS) $(OBJECTS) -o $@

$(BUILD)/%.o: src/%.cc | ???
	@mkdir -p $(dir $@)
	$(CXX) $(ALL_CXXFLAGS) -MMD -MP -c $< -o $@

-include $(OBJECTS:.o=.d)

compile-commands:
	@tools/gen_compile_commands.sh "$(CXX) $(ALL_CXXFLAGS)" compile_commands.json
	@printf 'wrote compile_commands.json\n'

check: $(TARGET)
	@CC_BIN="$(abspath $(TARGET))" TEST='$(TEST)' tests/harness/run.sh

accept: $(TARGET)
	@ACCEPT=1 CC_BIN="$(abspath $(TARGET))" TEST='$(TEST)' tests/harness/run.sh

install: $(TARGET)
	@mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/share/doc/cc--"
	cp $(TARGET) "$(DESTDIR)$(PREFIX)/bin/cc--"
	cp docs/*.md "$(DESTDIR)$(PREFIX)/share/doc/cc--/"

clean:
	rm -rf $(BUILD)

distclean: clean
	rm -f compile_commands.json

help:
	@sed -n 's/^#   \(make [a-z-]*.*\)/  \1/p' ...
```
Skip fancy help; write explicit echo lines.

Note: `$(abspath $(TARGET))` — abspath is a make function, fine.

Potential issue: `$(BUILD)/%.o: src/%.cc` pattern with BUILD=build → build/support/version.o from src/support/version.cc. Yes patsubst handles it.

Dependency include with -MMD -MP produces build/support/version.d. `-include $(OBJECTS:.o=.d)` works.

Edge: if src/ has no .cc (not our case) — fine.

Now gen_compile_commands.sh:

```sh
#!/bin/sh
# Generate a compilation database (compile_commands.json) for the editor.
# usage: gen_compile_commands.sh "<compiler flags>" [output]
set -eu

flags=${1:?usage: gen_compile_commands.sh "<compiler flags>" [output]}
out=${2:-compile_commands.json}

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cxx=${CXX:-c++}

tmp="$out.tmp.$$"
{
    printf '[\n'
    first=1
    for src in $(find "$root/src" -name '*.cc' | LC_ALL=C sort); do
        [ "$first" -eq 1 ] || printf ',\n'
        first=0
        cmd="$cxx $flags -c $src -o $root/build/$(basename "$src").o"   # basename inside $() in a loop: fine
        esc=$(printf '%s\n' "$cmd" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g')
        dir=$(dirname "$src")
        printf '  {\n    "directory": "%s",\n    "file": "%s",\n    "command": "%s"\n  }' "$root" "$src" "$esc"
    done
    printf '\n]\n'
} > "$tmp"
mv "$tmp" "$out"
```

`set -e` with `[ "$first" -eq 1 ] || printf` — if the test fails, the || branch runs, fine. `set -u` not set; ok but let me add -u? `${1:?}` handles missing. Add `set -eu` and ensure no unbound vars. `$(basename "$src")` fine.

find output unquoted word-splitting: paths have no spaces in our repo. Document assumption. Fine.

JSON escaping of the command: our flags include `-DCC_VERSION_STRING='"v0.0.0"'` → contains `"` → escaped to `\"` in JSON. Valid JSON. Consumers: VS Code C/C++ extension parses compile_commands.json; escaped quotes inside command are handled (it does shell-splitting). Should be OK.

Note: the script should also be executable — mention `chmod +x`. I'll note in README that the scripts must be executable (`git update-index --chmod=+x` if needed) — actually since I'm delivering file contents, I'll add a note: "ensure the .sh files are executable". Include a Makefile check? Add a `check-scripts` step? Overkill; add note in README + .gitattributes? Just note it.

Now let me write everything out. I'll also include a short "Verification" section with expected outputs:

```
$ make
$ ./build/cc-- --version
cc-- v0.0.0-...
$ make check
ok  cli/help
...
```

Harness output format: `PASS cli/help` / `FAIL` / `SKIP`, summary line.

One more thing: the user's new DoD criterion means I should confirm no VS Code problems. I can't run VS Code; I'll state what I did to ensure it (compile_commands.json + strict flags + valid JSON) and ask them to confirm after opening the workspace. Also mention that if their VS Code reports something in .sh/.md files, we add the relevant settings.

Let me write the final answer. Structure:

1. Short intro: M0 delivered, files listed (tree).
2. Files (each with path heading + content).
3. Notes: verification, open items (D1 confirmation re `>=`, elseif spelling, license, emulator), and next step M1.

Keep the tree accurate. Files:

```
.editorconfig
.gitignore
.vscode/c_cpp_properties.json
.vscode/settings.json
.vscode/tasks.json
Makefile
README.md
docs/abi-6502.md
docs/coding-style.md
docs/decisions.md
docs/language.md
docs/testing.md
src/main.cc
src/support/version.cc
src/support/version.hh
tests/harness/run.sh
tests/cli/help/expect.contains
tests/cli/version/expect.contains
tests/cli/unknown-option/{exit,expect.err.contains,flags}
tests/cli/input-file/{exit,expect.err.contains,flags}  + input file
tests/cli/input-file/empty.c--
tools/ci.sh
tools/gen_compile_commands.sh
```

For input-file test, flags = `tests/cli/input-file/empty.c--` (relative to repo root; harness cd's to root). Good.

Should the help test also assert exit 0? default. Fine.

Let me write docs/decisions.md content in full — this is the big one. Use a consistent ADR format:

```
## D1 — Comparison operators (`>=`, not `=>`)
- Status: Accepted (2026-12-27)
- Context: ...
- Decision: ...
- Consequences: ...
```

I'll write ~20 entries, each 4-8 lines. That's long but valuable. Keep each tight.

Let me draft decisions.md:

Header: purpose, status values (Accepted / Provisional / Open / Superseded), how to add an entry, rule that language.md/abi doc must be updated when a decision changes.

Entries D1–D20 plus "Open questions" section.

Now writing language.md. Must reflect: operators include `<=` and `>=`; `true`=1.

Operator table with C precedence levels:
1. postfix: `a[b]`, `*a`(unary? no) — postfix `[]`, function call `()`
2. unary: `+ - ! ~ * &`
3. `* / %`
4. `+ -`
5. `<< >>`
6. relational `< > <= >=`
7. equality `== !=`
8. bitwise AND `&`
9. bitwise XOR `^`
10. bitwise OR `|`
11. logical AND `&&`
12. logical OR `||`
13. assignment `=`
Standard C precedence. Note: no compound assignment, no `?:`, no comma operator in v1 (flag as open? The brief didn't list `?:` or `,`. Note deferred.) Also no `sizeof`? Not listed → deferred (flag).

Semantics notes:
- All integers signed, two's complement, wrapping on overflow (defined).
- Integer promotions: since char/short are narrower than int, operands narrower than int are converted to... In C, integer promotions convert char/short to int (32-bit here) before arithmetic → every char operation becomes 32-bit on the target. That's expensive. Decision needed! This is important: with D3 (int=32), C semantics force char arithmetic to widen to 32 bits. Options: (a) follow C exactly → char ops promote to int (32-bit) — costs code size/speed but is predictable; (b) "no promotion beyond the operand type" (like the 6502-native model). The user said stick to spec'd widths "the aim is to have all four widths available with explicit, simple names" — that's about type widths, not promotion policy. I should raise this as a new decision (D21: integer promotion policy) with a recommendation: follow C promotion rules exactly (promote to `int`), because it keeps semantics familiar and the IR is width-explicit anyway; but note the cost and offer a target flag later. Actually careful: promotion to int (32-bit) for char/short arithmetic means `char a + char b` yields int (32-bit). That's C. It also affects assignment/truncation on store. I'll record it as an open decision with recommendation, defaulting to C semantics. Hmm, the user has been answering decisions; adding a couple of genuinely new ones is good (shows rigor). But don't overload: I'll add D21 (integer promotions), D22 (`elseif` spelling / `else if`), D23 (char signedness on target = signed per brief), D24 (`sizeof`, `?:`, comma operator deferred). Maybe fold some into an "Open questions" list rather than full ADRs. I'll do: ADR entries for the ones the user decided (D1–D12) + new accepted ones I can decide with rationale (D13–D20 build/test/docs), and an "Open questions" section listing D21+ as proposals with recommendations, to be confirmed. That's clean and honest.

So Open questions: O1 integer promotion policy, O2 `elseif` spelling, O3 `sizeof`/`?:`/comma, O4 unsigned, O5 function pointers, O6 switch/goto/labels, O7 variadic, O8 static/extern/volatile, O9 struct/enum/typedef, O10 float, O11 pointer-to-pointer & arrays of pointers, O12 license, O13 emulator final choice, O14 char signedness (recommend signed per brief; note `char` signedness affects comparisons/conversions).

Hmm, but O14 is basically decided by the brief ("all signed"). Keep it as confirmed in language.md, not open.

Also: division truncation toward zero (C), modulo sign follows dividend (C). Shift semantics: for signed left shift overflow → defined as wrapping per D8. Shift count ≥ width → 0 (defined). Negative shift count → diagnostic? Define: diagnostic error (or warning + 0?). Define: constant negative/large shift count → error diagnostic; non-constant → hardware behaviour? Define: for variable counts ≥ width result is 0; negative counts are UB → we'll define as diagnostic-free? Let's define: negative count → undefined; we will diagnose constant cases and document that non-constant negative counts are unspecified. Put in Open? No, define it in D8 consequences and language.md; flag "review later".

OK, writing now. I'll try to keep docs crisp — tables help.

For abi-6502.md, concrete ZP map with addresses. Let me lay it out:

| Address | Name | Purpose |
|---|---|---|
| $00–$0F | reserved scratch | pointer scratch, library temps |
| $10–$7F | zp pool | compiler-allocated temporaries/spills (M8) |
| $80–$EF | param window / library | arg staging, mul/div temps |
| $F0–$FD | control | FP ($F8-$F9?), etc. |
| $FE–$FF | ptr scratch | indirect load/store pair |

Be concrete but mark provisional. Let me assign:
- $00–$02: indirect jump scratch? Let's do:
  - $00–$03: `zp_ptr` scratch for pointer deref ($00/$01 = 16-bit pointer), used by generated deref sequences.
  - $04–$0B: runtime library scratch (mul/div operands/results: 8-byte window).
  - $0C–$0F: spare.
  - $10–$5F: compiler ZP pool (allocated by the allocator, M8).
  - $60–$7F: frame-related: $60/$61 = frame pointer (FP), $62 = ?
  - $80–$FF: reserved for the runtime library / user hand-written code / param staging.

Hmm, I previously wrote a different map in the plan; now I'm defining the real one. Keep it simple and documented as provisional:

| Range | Use |
|---|---|
| $00–$02 | Generated-code pointer scratch: `$00/$01` holds the 16-bit pointer being dereferenced; `$02` holds the index for indexed-indirect access |
| $03–$0F | Runtime library scratch (multiply/divide/shift operands and results) |
| $10–$5F | Compiler-managed zero-page pool (M8 allocator; temporaries and spill slots) |
| $60–$61 | Frame pointer (FP): address of the current call frame base |
| $62–$7F | Reserved (future: stack guard, errno-ish, target-specific control) |
| $80–$EF | Runtime library parameter window and hand-written routine scratch |
| $F0–$FD | Free / future control bytes |
| $FE–$FF | Reserved: fixed indirect pair required by `lda ($fe)`-style idioms |

Note the `$FE/$FF` idiom: `lda ($fe)` loads from the pointer at $fe/$ff. Our generated deref uses $00/$01 as the pointer — then `lda ($00)` reads pointer at $00/$01. That works (indirect mode takes a ZP address whose content is the pointer). Good — so $00/$01 serves double duty; document that `lda ($00)` and `lda ($01)`... careful: `lda ($01)` reads the 16-bit pointer stored at $01/$02 (wrap to $00). So only use even addresses for pointer pairs. Document the rule: pointer pairs must be at even ZP addresses; `$00` is even. And note the 6502 doesn't wrap within ZP for indirect? Actually the indirect mode does wrap $FF→$00 when reading the pointer bytes? The hardware fetches the low byte from the operand address and the high byte from operand+1, and if operand is $FF it wraps to $00. Yes, the 6502 wraps in the indirect mode. So `$FE` pair works via wrap. Fine, but simplest rule: keep pairs even and never straddle... Document.

Also indexed-indirect `(zp),Y` uses Y as 8-bit index → frame offsets 0..255 relative to FP; requires FP even? No requirement for indexed modes. Fine.

Access pattern for locals: `lda ($60),Y`? Wait, `(zp),Y` mode: operand is a ZP address A; the processor reads pointer at A,A+1 and adds Y (with wraparound at the page? No — `(zp),Y` computes pointer + Y with no page wrap; Y is zero-extended to 16 bits and added). So `lda ($60),Y` loads from (FP + Y) where FP = *(u16)$60/$61 and Y is the compile-time offset. Hmm, careful: `(zp),Y` uses the ZP byte at $60 as the low byte of the pointer? No: the operand $60 is the ZP address of the pointer; the pointer is read from $60 (low) and $61 (high). Then Y indexes it. So we need FP stored as a 16-bit little-endian pair at $60/$61, and then `lda ($60),Y` works. Yes! Great, that's exactly the scheme. Cost: each local access is `lda ($60),Y` = 2 bytes + cycles. And for stores `sta ($60),Y`.

Also parameters: at fixed frame offsets too, so args pushed by caller are addressed via FP as well.

Frame layout (growing up from FP):
- FP+0..: saved FP (old frame pointer) — or push on the hardware stack? Simpler: the prologue stores the old FP at a known frame slot; but the old FP address isn't known until FP is set. Order: prologue computes new frame base = S - framesize... Let me define the prologue precisely:

```
; frame layout (offsets from FP)
;  FP+$00 .. FP+$01 : saved frame pointer (caller's FP)
;  FP+$02 ..        : incoming arguments (pushed by caller, right-to-left)
;  FP+$xx           : locals
```
But args are pushed *before* the call, so at entry S points just above the last pushed arg. If the callee pushes nothing, args occupy [S, S+n). Then the callee sets FP = S - n... but S changes. Standard approach: prologue does `tsx; txs`? To capture the argument area base: at function entry, SP points to the byte *above* the topmost pushed argument (the highest address of the last-pushed arg? Args pushed right-to-left: the first arg is pushed first → highest address; last arg pushed → lowest address = at S). So the argument block base = S (the current SP value at entry) — wait after JSR pushes the return address (2 bytes), S decrements by 2. So at entry S = (arg block base) - 2. So base = S + 2. Prologue: `tsb`? no. `tsx` copies S to X (8-bit only!). Problem: X is 8-bit; the stack lives at $0100-$01FF so S is a full 16-bit value with high byte $01. So FP = $0100 | X? Only if the stack is confined to page 1. That's the standard assumption: stack at $0100–$01FF. Then FP low = X, high = $01. So prologue: `tsx; txa`? We need FP = $0100 + X (with wrap consideration when X wraps past $00 → page 2). Keep the rule: the hardware stack must not underflow past $0100; document max recursion depth; optionally add a guard later.

So: `tsx` (X = S), then FP = X + 2 (mod 256) stored at $60/$61 with high byte $01. Then `sty $60; sty $61`? Need to store X: `txa`? Let's just say: prologue computes and stores FP; epilogue restores it. Concretely:

```
entry:  tsx             ; X = S (stack page $01)
        txa             ; A = X
        clc
        adc #2          ; A = S + 2  (points at first argument, low byte? )
        sta $60
        lda #$01
        sta $61
```
Wait: is FP supposed to point at the argument block base? Args were pushed right-to-left, so the *last* pushed arg is at the lowest address = S+2 after the return address push. Little-endian args: each arg occupies its width bytes; the first (leftmost) argument is at the highest address. To access arg i at a compile-time-known offset from FP, we need a consistent base. If FP = S+2 = address of the last-pushed argument's low byte, then arg offsets are computable: with args pushed right-to-left, arg[n-1] (last) is lowest. So FP+0..width-1 = last arg, and earlier args at increasing offsets. Compiler computes offsets from the known widths. OK.

But careful: the caller must clean up (or callee does `tsa`? To drop args: callee can do `tsx; txa; adc #n; ...` and set S via `txs`. Since S is 8-bit and the stack is page-1-resident, restoring S is `txs` after adjusting X. Document: caller cleans up by adjusting S (or by popping with PLA×n — expensive for wide args). We'll define: the *caller* restores S after the call using a fixed sequence (`tsx; txa; clc; adc #n; tax; txs`) or, for small arg counts, `pla`/`pla`. Choose in M6 and freeze.

Hmm, this is a lot of ABI detail for M0 — but the user asked for abi-6502.md with "the specs and decisions defined so far". I'll write it as provisional with the scheme sketched and mark "to be frozen at M6" and list the open sub-decisions (cleanup strategy, whether leaf functions elide the FP setup, etc.).

Good. I'll include a short illustrative assembly sketch in the ABI doc — is that "writing code"? It's documentation of the ABI; a tiny sketch is appropriate and helpful. Keep it as comment-style pseudocode, not compilable code. I think that's fine and valuable. I'll keep it minimal.

Now, let me write the final response. I'll aim for clarity and completeness but avoid duplicating the docs' content in the chat prose.

Also include a short "M0 status" note in README with the milestone table? Put a brief status line.

Let me be careful about one Makefile gotcha: `TEST ?= *` and passing `TEST='$(TEST)'` to the harness; harness uses `$filter` unquoted in a case pattern. If TEST is `*`, everything matches. Fine.

Also `make check` when tests dir has no cases: glob unmatched → `[ -d ]` false → 0 cases → summary "0 passed" → exit 0. Good (matches "empty suite passes").

Write the harness `cd "$root"` so relative flags paths work.

Let me write out all file contents now, carefully.

For docs/coding-style.md, include the VS Code criterion and how to satisfy it.

Final answer structure:
- Brief summary + what M0 delivers
- File tree
- Files (grouped: build, source, tests, docs, editor)
- Verification steps + expected output
- Notes/open items for M1
- Next: M1 proposal

Let me write. I'll keep each doc reasonably concise but substantive.

One more check on -Wundef with `#ifndef`: fine. And include guards style: `CC_SUPPORT_VERSION_HH`.

In main.cc, using `std::printf` requires <cstdio>; `std::size` requires <cstddef> (C++17 provides std::size in <iterator>/<array>? std::size is in <iterator> and <array>; including <cstddef> may not declare std::size). Safer: use `<array>`? Or compute count with a helper: `constexpr std::size_t kStageCount = sizeof(kStages)/sizeof(kStages[0]);` — uses sizeof, no header needed beyond <cstddef> for std::size_t. That's clean and avoids the std::size availability question. Do that.

Also avoid `std::vector` maybe unnecessary; inputs count only. Use a counter instead of vector to keep it minimal? Keeping a vector is fine and shows intent for future. But -Wconversion etc. fine. I'll use a simple counter + first input name for the diagnostic. Actually the M0 behaviour: any input file → error "not implemented". Use a counter and remember the first name. Let's do vector<std::string> inputs and report count. Fine, include <string> and <vector>.

Write it.

Also: should main.cc handle `-` alone as stdin? Not in M0. Unknown option error covers it (starts with '-'). Note in docs that options are exact-match only in M0.

Let me produce the answer.

For the `--stages` output, mark implemented: all "planned (Mn)". I'll print `name  milestone  status`. Keep column formatting.

Final check on the version test: `--version` prints e.g. `cc-- v0.0.0-... built ... host ...`. expect.contains: "cc--". Maybe also "built". OK.

Writing now. I'll number files and use headers like `#### \`Makefile\``.

Length control: The docs are the bulk. I'll write decisions.md fairly fully, language.md fully, abi-6502.md fully, coding-style.md and testing.md moderately.

Go.
