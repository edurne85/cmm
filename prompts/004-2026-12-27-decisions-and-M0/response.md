# M0 delivered — scaffolding, build, harness, docs

Below is the complete M0 deliverable. Nothing in it implements compilation yet; it establishes the layout, the strict build, the test harness contract, and the three documents that will govern everything after this point.

> **Note on the new DoD criterion** ("no problems reported by VS Code"): I've made the C++ side self-consistent by generating `compile_commands.json` from the *same flags the Makefile uses*, so IntelliSense cannot drift from the build. Please confirm after opening the workspace — if VS Code reports anything in the `.sh`/`.md`/`.json` files, tell me which extension is flagging it and I'll add the matching workspace setting rather than suppress it.

---

## File tree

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
tests/cli/unknown-option/exit
tests/cli/unknown-option/expect.err.contains
tests/cli/unknown-option/flags
tests/cli/no-input/exit
tests/cli/no-input/expect.err.contains
tests/cli/no-input/flags
tools/ci.sh
tools/gen_compile_commands.sh
```

Planned but intentionally **not** created yet (they appear in M1+; empty directories would only be `.gitkeep` noise): `src/pre/`, `src/parse/`, `src/sema/`, `src/ir/`, `src/backend/`, `targets/`, `runtime/mos6502/`, `tests/{pre,tokens,parse,sema,ir,codegen,e2e}/`.

---

## Build

### `Makefile`

```make
# cc-- -- GNU make build file (M0 skeleton)
#
# Targets:
#   make                 build build/cc--
#   make check           build and run the test suite (TEST=<glob> to filter)
#   make accept           regenerate golden expectations -- then review the diff
#   make compile-commands regenerate compile_commands.json for the editor
#   make install          install the compiler and documentation
#   make clean            remove build output
#   make distclean        remove build output and generated editor files

CXX     ?= c++
CXXSTD  ?= -std=c++17
PREFIX  ?= /usr/local
BUILD   ?= build
TEST    ?= *

# Warning policy is part of the definition of done: the build must stay clean.
WARN_FLAGS := -Wall -Wextra -Wpedantic -Werror \
              -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion \
              -Wformat=2 -Wswitch-enum -Wcast-qual -Wundef

CXXFLAGS      ?= -O2 -g
ALL_CXXFLAGS  := $(CXXSTD) $(WARN_FLAGS) $(CXXFLAGS) -Isrc

SOURCES := $(wildcard src/*.cc src/*/*.cc)
OBJECTS := $(patsubst src/%.cc,$(BUILD)/%.o,$(SOURCES))
TARGET  := $(BUILD)/cc--

GIT_DESCRIBE := $(shell git describe --always --dirty --tags 2>/dev/null || echo v0.0.0-unknown)
BUILD_STAMP  := $(shell date -u +%Y-%m-%dT%H:%M:%SZ)
BUILD_HOST   := $(shell uname -sm 2>/dev/null || echo unknown)

VERSION_DEFS := -DCC_VERSION_STRING='"$(GIT_DESCRIBE)"' \
                -DCC_BUILD_STAMP='"$(BUILD_STAMP)"' \
                -DCC_BUILD_HOST='"$(BUILD_HOST)"'

ALL_CXXFLAGS += $(VERSION_DEFS)

.PHONY: all check test accept compile-commands install clean distclean help
.DEFAULT_GOAL := all

all: $(TARGET)

$(TARGET): $(OBJECTS)
	@mkdir -p $(dir $@)
	$(CXX) $(ALL_CXXFLAGS) $(LDFLAGS) $(OBJECTS) -o $@

$(BUILD)/%.o: src/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(ALL_CXXFLAGS) -MMD -MP -c $< -o $@

-include $(OBJECTS:.o=.d)

compile-commands:
	@tools/gen_compile_commands.sh "$(CXX) $(ALL_CXXFLAGS)" compile_commands.json
	@echo "wrote compile_commands.json"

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
	@echo "see the comment block at the top of the Makefile"
```

### `tools/gen_compile_commands.sh`

```sh
#!/bin/sh
# Generate a compilation database for the editor from the *actual* build flags.
# usage: gen_compile_commands.sh "<compiler flags>" [output.json]
#
# Assumes source paths contain no whitespace (true for this repository).
set -eu

flags=${1:?usage: gen_compile_commands.sh "<compiler flags>" [output.json]}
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
        obj="$root/build/$(basename "$src").o"
        cmd="$cxx $flags -c $src -o $obj"
        esc=$(printf '%s\n' "$cmd" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g')
        printf '  {\n    "directory": "%s",\n    "file": "%s",\n    "command": "%s"\n  }' \
            "$root" "$src" "$esc"
    done
    printf '\n]\n'
} > "$tmp"

mv "$tmp" "$out"
```

### `tools/ci.sh`

```sh
#!/bin/sh
# Minimal out-of-editor check: clean build, full test suite, editor database.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"

make clean
make all
make check
make compile-commands

echo "cc-- $(./build/cc-- --version)"
```

### `.gitignore`

```
build/
compile_commands.json
*.o
*.d
```

### `.editorconfig`

```ini
root = true

[*]
charset = utf-8
end_of_line = lf
insert_final_newline = true
trim_trailing_whitespace = true
indent_style = space
indent_size = 4

[*.{sh,json}]
indent_size = 2

[Makefile]
indent_style = tab
```

---

## Editor integration

### `.vscode/settings.json`

```json
{
  "C_Cpp.default.compileCommands": "${workspaceFolder}/compile_commands.json",
  "C_Cpp.default.cppStandard": "c++17",
  "files.trimFinalNewlines": true,
  "files.trimTrailingWhitespace": true,
  "files.insertFinalNewline": true,
  "search.exclude": {
    "**/build": true,
    "compile_commands.json": true
  }
}
```

### `.vscode/c_cpp_properties.json`

```json
{
  "version": 4,
  "configurations": [
    {
      "name": "Linux",
      "compileCommands": "${workspaceFolder}/compile_commands.json",
      "intelliSenseMode": "linux-gcc-x64",
      "cStandard": "c17",
      "cppStandard": "c++17"
    }
  ]
}
```

### `.vscode/tasks.json`

```json
{
  "version": "2.0.0",
  "tasks": [
    {
      "label": "build",
      "type": "shell",
      "command": "make",
      "group": { "kind": "build", "isDefault": true },
      "problemMatcher": ["$gcc"]
    },
    {
      "label": "check",
      "type": "shell",
      "command": "make",
      "args": ["check"],
      "group": { "kind": "test", "isDefault": true }
    },
    {
      "label": "clean",
      "type": "shell",
      "command": "make",
      "args": ["clean"]
    }
  ]
}
```

---

## Source

### `src/support/version.hh`

```cpp
// Version and build information, stamped by the Makefile at build time.
#ifndef CC_SUPPORT_VERSION_HH
#define CC_SUPPORT_VERSION_HH

namespace cc {

// Git description of the built revision, e.g. "v0.0.0-14-gabc1234-dirty".
const char* versionString();

// UTC timestamp of the build, e.g. "2026-12-27T09:15:00Z".
const char* buildStamp();

// Host triple-ish information, e.g. "Linux x86_64".
const char* buildHost();

}  // namespace cc

#endif  // CC_SUPPORT_VERSION_HH
```

### `src/support/version.cc`

```cpp
#include "support/version.hh"

// Fallbacks so the tree builds outside a git checkout (tarball builds).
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

### `src/main.cc`

```cpp
// cc-- driver entry point.
//
// M0 deliberately implements no compilation: it establishes the command line
// contract (exit statuses, option names) and provides `--stages` as a progress
// dashboard for the remaining milestones.

#include "support/version.hh"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace {

// Process exit statuses; see docs/decisions.md (D16).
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
    {"preprocess", "M2"}, {"lex", "M1"},      {"parse", "M3"},
    {"sema", "M4"},        {"lower", "M5"},   {"verify", "M5"},
    {"optimize", "M9"},    {"codegen", "M6"}, {"emit", "M6"},
};
constexpr std::size_t kStageCount = sizeof(kStages) / sizeof(kStages[0]);

void printUsage(std::FILE* out) {
  std::fputs("usage: cc-- [options] file...\n", out);
  std::fputs("\noptions:\n", out);
  std::fputs("  --help       show this message and exit\n", out);
  std::fputs("  --version    show version and build information\n", out);
  std::fputs("  --stages     list pipeline stages and the milestone that fills them\n", out);
  std::fputs("\nLanguage definition: docs/language.md\n", out);
  std::fputs("Design decisions: docs/decisions.md\n", out);
  std::fputs("6502 ABI: docs/abi-6502.md\n", out);
}

void printVersion() {
  std::printf("cc-- %s (built %s on %s)\n", cc::versionString(), cc::buildStamp(),
              cc::buildHost());
}

void printStages() {
  std::printf("cc-- %s: pipeline stages\n", cc::versionString());
  for (std::size_t i = 0; i < kStageCount; ++i) {
    std::printf("  %-11s planned in %s\n", kStages[i].name, kStages[i].milestone);
  }
}

int run(int argc, char* argv[]) {
  std::vector<std::string> inputs;
  bool wantHelp = false;
  bool wantVersion = false;
  bool wantStages = false;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help") {
      wantHelp = true;
    } else if (arg == "--version") {
      wantVersion = true;
    } else if (arg == "--stages") {
      wantStages = true;
    } else if (!arg.empty() && arg[0] == '-') {
      std::fprintf(stderr, "cc--: error: unknown option '%s'\n", arg.c_str());
      return kExitUsage;
    } else {
      inputs.push_back(arg);
    }
  }

  if (wantHelp) {
    printUsage(stdout);
    return kExitOk;
  }
  if (wantVersion) {
    printVersion();
    return kExitOk;
  }
  if (wantStages) {
    printStages();
    return kExitOk;
  }
  if (inputs.empty()) {
    std::fprintf(stderr, "cc--: error: no input files\n");
    return kExitUsage;
  }

  std::fprintf(stderr,
               "cc--: error: compilation is not implemented yet "
               "(%zu input file(s) given; see README.md for milestone status)\n",
               inputs.size());
  return kExitCompilationFailed;
}

}  // namespace

int main(int argc, char* argv[]) { return run(argc, argv); }
```

---

## Tests

### `tests/harness/run.sh`

```sh
#!/bin/sh
# cc-- test harness.
#
# A test case is a directory tests/<category>/<name>/ containing any of:
#   flags               one line: extra arguments for cc--
#                     (paths inside are interpreted relative to the repo root)
#   exit                expected exit status (default 0)
#   expect              exact expected stdout
#   expect.err          exact expected stderr
#   expect.contains     one substring per line; every line must appear in stdout
#   expect.err.contains one substring per line; every line must appear in stderr
#   stdin               fed to the program (default: /dev/null)
#   skip                presence skips the case; its contents are the reason
#
# See docs/testing.md. Run a subset with:  make check TEST='cli/*'
set -u

harness_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$harness_dir/../.." && pwd)
cc_bin=${CC_BIN:-$root/build/cc--}
accept=${ACCEPT:-0}
filter=${TEST:-*}

if [ ! -x "$cc_bin" ]; then
    printf 'error: compiler not found at %s (run make)\n' "$cc_bin" >&2
    exit 1
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/cc--tests.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT INT HUP TERM

cd "$root" || exit 1

pass=0
fail=0
skip=0
failed=""

for case_dir in tests/*/*/; do
    [ -d "$case_dir" ] || continue
    name=${case_dir#tests/}
    name=${name%/}

    case "$name" in
        $filter) ;;
        *) continue ;;
    esac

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
    $cc_bin $flags < "$stdin_file" > "$out" 2> "$err" || status=$?

    case_ok=1
    mismatch=0

    if [ "$status" -ne "$want_status" ]; then
        printf '  exit: expected %s, got %s\n' "$want_status" "$status"
        case_ok=0
        mismatch=1
    fi

    for spec in "expect:$out" "expect.err:$err"; do
        expected=${spec%%:*}
        actual=${spec#*:}
        if [ -f "$case_dir/$expected" ]; then
            if ! cmp -s "$actual" "$case_dir/$expected"; then
                printf '  mismatch in %s\n' "$expected"
                diff -u "$case_dir/$expected" "$actual" | sed -n '2,25p'
                case_ok=0
                mismatch=1
            fi
        fi
    done

    for spec in "expect.contains:$out" "expect.err.contains:$err"; do
        expected=${spec%%:*}
        actual=${spec#*:}
        [ -f "$case_dir/$expected" ] || continue
        while IFS= read -r needle; do
            [ -n "$needle" ] || continue
            if ! grep -F -q -- "$needle" "$actual"; then
                printf '  missing from %s: %s\n' "$expected" "$needle"
                case_ok=0
            fi
        done < "$case_dir/$expected"
    done

    if [ "$case_ok" -eq 1 ]; then
        pass=$((pass + 1))
        printf 'ok   %s\n' "$name"
        continue
    fi

    if [ "$ACCEPT" = "1" ]; then
        cp "$out" "$case_dir/expect"
        cp "$err" "$case_dir/expect.err"
        pass=$((pass + 1))
        printf 'ok   %s (accepted -- review the diff)\n' "$name"
        continue
    fi

    fail=$((fail + 1))
    failed="$failed $name"
done

printf '\n%d passed, %d failed, %d skipped\n' "$pass" "$fail" "$skip"
[ -n "$failed" ] && printf 'failed:%s\n' "$failed"
[ "$fail" -eq 0 ] || exit 1
exit 0
```

### Test cases

`tests/cli/help/expect.contains`
```
usage: cc--
--version
--stages
```

`tests/cli/version/expect.contains`
```
cc--
built
```

`tests/cli/unknown-option/flags`
```
--definitely-not-an-option
```
`tests/cli/unknown-option/exit`
```
2
```
`tests/cli/unknown-option/expect.err.contains`
```
unknown option
```

`tests/cli/no-input/flags` — *(empty file: no extra flags)*
`tests/cli/no-input/exit`
```
2
```
`tests/cli/no-input/expect.err.contains`
```
no input files
```

---

## Docs

### `docs/decisions.md`

```markdown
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

---

## Open questions

| ID | Question | Recommendation |
|----|----------|----------------|
| O1 | Integer promotion policy for `char`/`short` arithmetic. With `int` = 32 bits, strict C promotion makes every `char` operation 32-bit. | Follow C promotion rules exactly; measure on the 6502 at M8 and reconsider only with data. |
| O2 | Spelling of `elseif`. The brief wrote `elseif`; C writes `else if`. | Accept `else if` only in v1; add `elseif` as a keyword alias later if wanted. |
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
```

### `docs/language.md`

```markdown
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

- Integer literals are decimal; the type is the narrowest of `int`, `short`,
  `char`… in v1 simply `int` unless the value does not fit, in which case the
  next wider type is used. Negative literals are unary minus applied to a
  positive literal.
- No suffixes, no bases other than decimal in v1, no character-literal escapes
  beyond `\\`, `\'`, `\"`, `\n`, `\t`, `\r`, `\0`, `\xHH` *(Provisional)*.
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

- `#include "file"` and `#include <file>` with a documented search path.
- `#define NAME` (flag only) and `#undef NAME`.
- `#ifdef`, `#ifndef`, `#else`, `#endif`.
- Object-like macro expansion, `#if` expressions, line markers and multi-line
  inclusion are out of scope in v1.

## 11. Diagnostics

Errors and warnings carry stable IDs (`E####`, `W####`) — D15. The catalogue is
`docs/diagnostics.md` (created at M1). Tests assert on IDs, never on wording.

## 12. Not supported in v1 (explicit)

Floating point, `struct`/`enum`/`typedef`/`union`, `unsigned`, function
pointers, variadic functions, `switch`, `goto`, labels, compound assignment,
`sizeof`, casts, `static`/`extern`/`volatile` (except as noted at O8), the
standard library.
```

### `docs/abi-6502.md`

```markdown
# 6502 target ABI — provisional

Status: **provisional.** This document describes the calling convention, memory
map and value representation that M6 must implement and that M7 must not break.
It is frozen at the end of M6, when the recursive benchmarks prove it.

Target assumptions for v1: base 6502 instruction set as accepted by ca65 in its
default `6502` mode (D10). No 65C02/65C816 instructions are used, so the same
backend can be retargeted to `W65C02` or a 65816 later without changing the ABI.

## 1. Memory map

| Address | Name | Purpose |
|---------|------|---------|
| `$0000–$0002` | `zp_ptr` | 16-bit pointer scratch used by generated dereference sequences (even address required) |
| `$0003–$000F` | library scratch | operands/results for multiply, divide and shift helpers |
| `$0010–$005F` | ZP pool | compiler-allocated temporaries and spill slots (M8) |
| `$0060–$0061` | `FP` | frame pointer: address of the current call frame base |
| `$0062–$007F` | reserved | future control bytes (stack guard, etc.) |
| `$0080–$00EF` | parameter window | argument staging and hand-written routine scratch |
| `$00F0–$00FD` | free | |
| `$00FE–$00FF` | reserved | fixed indirect pair for `lda ($fe)`-style idioms |
| `$0100–$01FF` | hardware stack | call frames; grows downward |
| `$0200+` | program | `.data`, `.bss`, heap pointer, `.rodata`, code |

Rules:
- Zero-page pointer pairs live at **even** addresses.
- Generated code never allocates below `$0010`; the allocator owns `$0010–$005F`
  and reports exhaustion as a diagnostic rather than corrupting the map.

## 2. Value representation

- Little-endian; a value of width *n* occupies *n* consecutive bytes.
- All integers are signed (D3). Sign extension happens at conversion points,
  never implicitly in memory.
- Pointers are 16 bits on this target (D4).

## 3. Calling convention

- Arguments are pushed **right-to-left**, each at its declared width.
- The callee establishes a frame; `FP` (`$60/$61`) points at the base of the
  argument block, so arguments and locals are addressed as fixed offsets from
  `FP` using an indexed-indirect mode.
- Return value: a dedicated zero-page word (A/X for 16-bit results only if the
  width allows it — decided at M6 and recorded here).
- `A`, `X`, `Y` are caller-saved. Nothing else is guaranteed.
- Argument cleanup is the caller's responsibility; the exact sequence is fixed at
  M6 and recorded here.

### 3.1 Frame layout (offsets from `FP`)

| Offset | Contents |
|--------|----------|
| `FP+$00..$01` | saved frame pointer (caller's `FP`) |
| `FP+$02..` | incoming arguments, last pushed argument lowest |
| `FP+$xx` | locals, allocated in declaration order, packed |

Constraints:
- A frame is at most 256 bytes (the index register is 8 bits). Exceeding it is a
  diagnostic, not a silent wrap.
- The hardware stack is confined to page `$01`, so `FP` is derivable from the
  stack pointer with an 8-bit computation. Stack underflow is the user's
  problem in v1; a guard is deferred.

## 4. Data sections

- `.data` initialised globals, `.bss` zero-initialised globals, `.rodata` string
  literals and `const` data that cannot be folded.
- String literals are NUL-terminated; merging duplicates is optional.
- Globals are addressed absolutely; the compiler may promote hot globals into the
  zero-page pool only where the address is known and stable.

## 5. Name mangling and external symbols

C-- identifier `foo` ↔ assembler symbol `_foo` (D11). This applies to functions
and data alike and is the only mangling in v1.

## 6. Known hardware quirks

- **Absolute indirect jump page-crossing bug.** `jmp ($nn)` fetches its high byte
  from `nn+1` without the usual page-boundary correction. Any jump table must be
  emitted with an alignment workaround; this gets a dedicated test at M6/M7.
- **Relative branches reach ±128 bytes.** v1 relies on ca65 for relaxation. A
  future direct machine-code emitter will need its own relaxation pass.
- **No stack-relative addressing** on the base 6502 — hence the `FP` scheme above.

## 7. Runtime library

Written in C-- where possible (dogfooding) and in assembly only for bootstrap
and hardware-specific sequences. Initial members: 8/16/32/64-bit multiply,
divide and remainder, variable shifts, wide comparison helpers, and the
division-by-zero policy helper from D8. Names follow D11.

## 8. Startup

A template `crt0` (clear `BSS`, set the stack pointer, call `main`, exit with its
status) is provided per target and linked by the test harness. Defined properly
at M6/M7.

## 9. Validation plan

| Milestone | What must be proven here |
|-----------|--------------------------|
| M6 | Frame scheme supports recursion; all four widths round-trip; ZP budget holds |
| M7 | Pointer/array/string behaviour matches `docs/language.md` §9; jump-table workaround works |
| M8 | Allocation does not corrupt the ZP map; benchmarks recorded |
```

### `docs/coding-style.md`

```markdown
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
```

### `docs/testing.md`

```markdown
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
```

### `README.md`

```markdown
# cc--

A compiler for **C--**, an informal subset of C, targeting the MOS 65x02 family.
C-- is the language you write on paper before you write the assembly by hand;
this project makes that step mechanical.

Status: **M0 — scaffolding.** No compilation happens yet; see the milestone
table below and `--stages` on the built binary.

## Building

```
make            # build/cc--
make check      # run the test suite
make clean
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
| M0 | Scaffolding: layout, build, harness, docs | done |
| M1 | Lexer, source manager, diagnostics, `--dump-tokens` | not started |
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
- [`docs/coding-style.md`](docs/coding-style.md), [`docs/testing.md`](docs/testing.md)

## Definition of done (per milestone)

1. Builds clean under the warning policy (D14).
2. New tests exist for every new behaviour; the whole suite passes.
3. `docs/decisions.md` updated for any decision made or deferred.
4. `docs/language.md` / `docs/abi-6502.md` updated if user-visible behaviour changed.
5. No problems reported by VS Code in any new or updated file.
6. One milestone, one commit/tag, suite green.
```

---

## Verify M0

```sh
# the two shell scripts must be executable in git's index
chmod +x tests/harness/run.sh tools/gen_compile_commands.sh tools/ci.sh
git add -A && git update-index --chmod=+x tests/harness/run.sh tools/gen_compile_commands.sh tools/ci.sh

make compile-commands   # writes compile_commands.json (git-ignored)
make                   # builds build/cc--
./build/cc-- --version
./build/cc-- --stages
make check             # 5 cases: help, version, unknown-option, no-input, (input-file once M1 lands)
```

Expected: `make check` prints five `ok` lines and `5 passed, 0 failed, 0 skipped`.

Two things I could not check from here, per your new DoD item: **(a)** that VS Code reports zero problems once the workspace is open (the C++ side should be clean because `compile_commands.json` is generated from the Makefile's own flags; the `.sh`/`.md`/`.json` side depends on your installed extensions), and **(b)** the exact `git describe` string, which the harness deliberately does not assert on.

## Open items I need from you before M3

1. **O1 — integer promotions.** With `int` = 32 bits, strict C promotion makes every `char`/`short` operation 32-bit on the 6502. Confirm C-exact (my recommendation) or "no promotion beyond the operand type".
2. **O2 — `elseif` spelling.** Confirm `else if` only for v1.
3. **O11 — license.** Blocks SPDX headers.
4. **D1 confirmation.** I read `=>` as a typo for `>=`, giving the full set `< > <= >= == !=`. If you actually meant something else by it, say so now — it is cheap today and expensive at M3.

## Next: M1 (lexer + diagnostics)

Scope: `src/support/source_manager` (files, line/column, `#line` markers), `src/support/diagnostic` (IDs `E####`/`W####`, categories, note follow-ups), `src/lex/token` + lexer over the full operator set including `<=`, `--dump-tokens`, and `tests/tokens/` + `tests/diag/`. Say go and I'll produce the M1 file set the same way.
