You're right, and the root cause is mine: my M2 instructions for `main.cc` were fragments (`#include` line, usage line, one `else if` branch, one dispatch line) and I never restated the local declarations `run()` needs. `include_paths` was never declared. The five errors are all that one omission — three "not declared", and `-Werror=unused-function` fires on `dumpTokensForAll` because its only caller failed to compile.

Worse: `make` stopped at `build/main.o` (it is first in `OBJECTS`), so **`preprocessor.cc`, `lexer.cc`, `token.cc` and the rest have not been compiled yet.** Auditing those by inspection found six more defects, two of which are latent crashes or wrong semantics rather than build errors. Complete files below rather than more fragments.

| # | File | Defect | What you would have hit next |
|---|------|--------|------------------------------|
| 1 | `main.cc` | `include_paths` undeclared in `run()` | the five errors you saw |
| 2 | `preprocessor.hh/.cc` | `ResolveInclude` declared `const` but calls non-const `SourceManager::AddFile` | hard compile error in `preprocessor.cc` |
| 3 | `preprocessor.cc` | include depth measured with `conditionals_.size()` | a self-including file recurses until the stack dies instead of reporting E0018 |
| 4 | `preprocessor.cc` | engine left muted when `ProcessUnit` ends inside a skipped block | E0013 suppressed → `pre/unterminated-conditional` fails |
| 5 | `preprocessor.cc` | `#include`/`#define` inside a skipped block still processed | wrong C semantics; a skipped `#include "missing"` still raises E0015 |
| 6 | `lexer.cc` | `Next()` assumed `ScanToken()` always pushes a token | UB (`tokens_.back()` on an empty vector) for `@` and `0x1F` |

Also: `Lexer::SetMuted` is dead API — muting belongs on the `DiagnosticEngine` alone (one point, and it is where M4 will hook in). Remove it from the lexer for consistency with the dead-`mismatch` cleanup last round.

---

## `src/main.cc` (complete)

```cpp
// cc-- driver entry point.
//
// M2 implements lexing, diagnostics and the preprocessor. Parsing, semantic
// analysis and code generation are still stubs.

#include "lex/token.hh"
#include "pre/preprocessor.hh"
#include "support/diagnostic.hh"
#include "support/source_manager.hh"
#include "support/version.hh"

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
  const char* state;
  const char* milestone;
};

constexpr StageInfo kStages[] = {
    {"preprocess", "done", "M2"},
    {"lex", "done", "M1"},
    {"parse", "planned", "M3"},
    {"sema", "planned", "M4"},
    {"lower", "planned", "M5"},
    {"verify", "planned", "M5"},
    {"optimize", "planned", "M9"},
    {"codegen", "planned", "M6"},
    {"emit", "planned", "M6"},
};

void printUsage(std::FILE* out) {
  std::fputs("usage: cc-- [options] file...\n", out);
  std::fputs("\noptions:\n", out);
  std::fputs("  --help          show this message and exit\n", out);
  std::fputs("  --version       show version and build information\n", out);
  std::fputs("  --stages        list pipeline stages and their status\n", out);
  std::fputs("  --dump-tokens   run the preprocessor and dump the token stream\n", out);
  std::fputs("  -I dir          add dir to the #include search path\n", out);
  std::fputs("\nLanguage definition: docs/language.md\n", out);
  std::fputs("Design decisions: docs/decisions.md\n", out);
  std::fputs("Diagnostic catalogue: docs/diagnostics.md\n", out);
  std::fputs("6502 ABI: docs/abi-6502.md\n", out);
}

void printVersion() {
  std::printf("cc-- %s (built %s on %s)\n", cc::versionString(), cc::buildStamp(),
              cc::buildHost());
}

void printStages() {
  std::printf("cc-- %s: pipeline stages\n", cc::versionString());
  for (const StageInfo& stage : kStages) {
    std::printf("  %-11s %-8s %s\n", stage.name, stage.state, stage.milestone);
  }
}

void dumpTokens(const std::vector<cc::Token>& tokens) {
  std::printf("tokens: %zu\n", tokens.size());
  for (const cc::Token& token : tokens) {
    std::printf("%d:%d %s", token.begin.line, token.begin.column,
                cc::TokenKindName(token.kind));
    if (!token.spelling.empty()) {
      std::fputc(' ', stdout);
      std::fwrite(token.spelling.data(), 1, token.spelling.size(), stdout);
    }
    std::fputc('\n', stdout);
  }
}

int dumpTokensForAll(const std::vector<std::string>& inputs,
                     const std::vector<std::string>& include_paths) {
  cc::DiagnosticEngine diagnostics;
  cc::SourceManager sources;
  diagnostics.set_source_manager(&sources);

  // One Preprocessor per translation unit: flags and conditional state must not
  // leak between inputs.
  for (const std::string& path : inputs) {
    cc::Preprocessor pre(sources, diagnostics, include_paths);
    const std::vector<cc::Token> tokens = pre.ProcessFile(path);
    dumpTokens(tokens);
  }

  // D16: exit 1 whenever any error was reported.
  return diagnostics.any_errors() ? kExitCompilationFailed : kExitOk;
}

int run(int argc, char* argv[]) {
  std::vector<std::string> inputs;
  std::vector<std::string> include_paths;
  bool wantHelp = false;
  bool wantVersion = false;
  bool wantStages = false;
  bool wantDumpTokens = false;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help") {
      wantHelp = true;
    } else if (arg == "--version") {
      wantVersion = true;
    } else if (arg == "--stages") {
      wantStages = true;
    } else if (arg == "--dump-tokens") {
      wantDumpTokens = true;
    } else if (arg.rfind("-I", 0) == 0) {
      if (arg.size() > 2) {
        include_paths.push_back(arg.substr(2));
      } else if (++i < argc) {
        include_paths.push_back(argv[i]);
      } else {
        std::fprintf(stderr, "cc--: error: missing argument for -I\n");
        return kExitUsage;
      }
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
  if (wantDumpTokens) {
    return dumpTokensForAll(inputs, include_paths);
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

Note `support/diagnostic_ids.hh` and `lex/lexer.hh` are no longer included: E0001 now originates in `Preprocessor::ProcessFile`, and nothing in the driver touches `Lexer` directly. `lex/token.hh` is included explicitly rather than relying on `preprocessor.hh` to pull it in transitively.

---

## `src/lex/lexer.hh` — public section

```cpp
class Lexer {
 public:
  Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);

  // Pull interface. Returns false once the end-of-file token has been delivered;
  // the final token is always exactly one kEndOfFile.
  bool Next(Token* out);

  // Advances past the end of the current line. Used after a '#' so the lexer
  // never tokenises a directive body (e.g. the '.' in <stdio.h>).
  void SkipLine();

 private:
  bool done_ = false;
  // ... remaining private members unchanged, and muted_ is removed ...
};
```

## `src/lex/lexer.cc` — `Next` and `Diagnose`

```cpp
bool Lexer::Next(Token* out) {
  if (done_) {
    return false;
  }

  for (;;) {
    SkipTrivia();
    if (AtEnd()) {
      done_ = true;
      Token token;
      token.kind = TokenKind::kEndOfFile;
      token.begin = Location(pos_);
      token.end = token.begin;
      token.spelling = std::string_view();
      *out = std::move(token);
      return true;
    }

    const std::size_t before = pos_;
    const std::size_t count = tokens_.size();
    ScanToken();

    // Defensive: a scan path that consumes nothing would spin forever.
    if (pos_ == before) {
      Diagnose(kIdUnexpectedCharacter, Location(pos_), "unexpected character");
      Advance();
      continue;
    }

    // ScanToken always consumes at least one byte, but it produces *no* token
    // on its error paths (unexpected character, unsupported hexadecimal
    // literal). Keep pulling rather than reading tokens_.back() blindly.
    if (tokens_.size() == count) {
      continue;
    }

    *out = std::move(tokens_.back());
    tokens_.pop_back();
    return true;
  }
}

void Lexer::Diagnose(const char* id, SourceLocation location, std::string message) {
  Diagnostic diagnostic;
  diagnostic.id = id;
  diagnostic.severity = Severity::kError;
  diagnostic.location = location;
  diagnostic.message = std::move(message);
  diagnostics_.report(diagnostic);
}
```

Delete `Lexer::SetMuted`, the `muted_` member, and the `if (muted_) return;` guard. `SkipLine` and the `case '#':` addition in `ScanOperator` stand as given in M2.

---

## `src/pre/preprocessor.hh` (complete)

```cpp
// SPDX-License-Identifier: MIT
//
// Preprocessor for the C-- v1 subset: #include, flag #define/#undef, and
// #ifdef/#ifndef/#else/#endif. No macro expansion (D30).
#ifndef CC_PRE_PREPROCESSOR_HH
#define CC_PRE_PREPROCESSOR_HH

#include <string>
#include <string_view>
#include <vector>

#include "lex/lexer.hh"
#include "lex/token.hh"
#include "support/diagnostic.hh"
#include "support/source_manager.hh"

namespace cc {

// #include nesting limit. GCC's default is 200; we match it (D33). Exceeding it
// is diagnosed once, not per level.
constexpr int kMaxIncludeDepth = 200;

class Preprocessor {
 public:
  Preprocessor(const SourceManager& sources, DiagnosticEngine& diagnostics,
               std::vector<std::string> include_paths);

  // Processes one translation unit rooted at `path`. The returned stream ends
  // with exactly one end-of-file token.
  std::vector<Token> ProcessFile(const std::string& path);

 private:
  struct Conditional {
    SourceLocation open;  // location of the #ifdef/#ifndef that opened it
    bool taking;          // is the current branch being compiled?
    bool seen_else;       // has an #else been consumed for this conditional?
  };

  void ProcessUnit(FileId file, bool is_top_level);

  // Handles a '#' token. `at_line_start` implements the directive rule (D31).
  void HandlePound(Lexer& lexer, const Token& pound, bool at_line_start);

  void HandleInclude(std::string_view args, SourceLocation location);
  void HandleDefine(std::string_view args, SourceLocation location);
  void HandleUndef(std::string_view args, SourceLocation location);
  void HandleConditional(std::string_view keyword, std::string_view args,
                         SourceLocation location);
  void HandleUnknownDirective(std::string_view name, SourceLocation location);
  void DiagnoseMalformed(std::string_view what, SourceLocation location);

  bool IsDefined(std::string_view name) const;
  bool Taking() const {
    return conditionals_.empty() || conditionals_.back().taking;
  }

  static std::string DirectoryOf(std::string_view path);
  static std::string JoinPath(std::string_view dir, std::string_view name);
  // Not const: resolving an include registers the file with the SourceManager.
  FileId ResolveInclude(std::string_view name, bool quoted,
                        SourceLocation location);

  void Diagnose(const char* id, SourceLocation location, std::string message);

  const SourceManager& sources_;
  DiagnosticEngine& diagnostics_;
  std::vector<std::string> include_paths_;
  std::vector<std::string> flags_;  // defined flag names, kept sorted
  std::vector<Conditional> conditionals_;
  std::vector<Token> output_;
  int include_depth_ = 0;
};

}  // namespace cc

#endif  // CC_PRE_PREPROCESSOR_HH
```

`any_taking` is gone: with no `#elif` in v1 it was write-only state.

---

## `src/pre/preprocessor.cc` — corrected functions

Add to the anonymous namespace (this replaces the unused `kWhitespace` line flagged last round):

```cpp
bool IsWhitespace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}
```

### `ProcessFile`

```cpp
std::vector<Token> Preprocessor::ProcessFile(const std::string& path) {
  output_.clear();
  conditionals_.clear();
  include_depth_ = 0;
  diagnostics_.set_muted(false);

  const FileId file = sources_.AddFile(path);
  if (file == kNoFile) {
    Diagnose(kIdCannotOpenInputFile, SourceLocation(),
             std::string("cannot open input file '") + path + "'");
    return output_;
  }

  ProcessUnit(file, /*is_top_level=*/true);

  // ProcessUnit may have ended inside a skipped block, leaving the engine
  // muted. Unterminated conditionals must still be reported (D34).
  diagnostics_.set_muted(false);
  for (const Conditional& c : conditionals_) {
    Diagnose(kIdUnterminatedConditional, c.open, "unterminated conditional block");
  }
  conditionals_.clear();

  return output_;
}
```

### `ProcessUnit`

```cpp
void Preprocessor::ProcessUnit(FileId file, bool is_top_level) {
  Lexer lexer(sources_, file, diagnostics_);
  int last_line = 0;

  for (;;) {
    // Diagnostics inside a conditionally-compiled-out block are suppressed (D34).
    diagnostics_.set_muted(!Taking());

    Token token;
    if (!lexer.Next(&token)) {
      break;
    }

    // Every end-of-file token is dropped here; exactly one is synthesised per
    // translation unit below, so the parser never sees a mid-stream EOF.
    if (token.kind == TokenKind::kEndOfFile) {
      continue;
    }

    const bool at_line_start = (token.begin.line != last_line);
    last_line = token.begin.line;

    if (token.kind == TokenKind::kPound) {
      HandlePound(lexer, token, at_line_start);
      continue;
    }

    if (Taking()) {
      output_.push_back(std::move(token));
    }
  }

  if (is_top_level) {
    Token eof;
    eof.kind = TokenKind::kEndOfFile;
    eof.begin = sources_.Locate(file, sources_.Text(file).size());
    eof.end = eof.begin;
    output_.push_back(std::move(eof));
  }
}
```

Without the `kEndOfFile` filter, a top-level file yielded **two** EOF tokens (`tokens/empty` would report `tokens: 2` instead of `1`).

### `HandlePound`

```cpp
void Preprocessor::HandlePound(Lexer& lexer, const Token& pound,
                               bool at_line_start) {
  if (!at_line_start) {
    if (Taking()) {
      Diagnose(kIdStrayPound, pound.begin,
               "'#' is only valid at the start of a line");
    }
    return;
  }

  // Read the whole directive line as text so the lexer never tokenises it.
  const std::string_view text = sources_.Text(pound.begin.file);
  std::size_t end = pound.begin.offset;
  while (end < text.size() && text[end] != '\n') {
    ++end;
  }
  const std::string_view line =
      text.substr(pound.begin.offset, end - pound.begin.offset);

  lexer.SkipLine();

  std::size_t i = 1;  // skip '#'
  while (i < line.size() && IsWhitespace(line[i])) {
    ++i;
  }
  const std::size_t name_start = i;
  while (i < line.size() && IsDirectiveNameChar(line[i])) {
    ++i;
  }
  const std::string_view name = line.substr(name_start, i - name_start);
  const std::string_view args = line.substr(i);

  if (name.empty()) {
    return;  // null directive (D35)
  }

  // Inside a skipped block only the conditional directives affect state; #include,
  // #define and #undef are not processed (D34).
  if (!Taking()) {
    if (name == "ifdef" || name == "ifndef" || name == "else" || name == "endif") {
      HandleConditional(name, args, pound.begin);
    }
    return;
  }

  if (name == "include") {
    HandleInclude(args, pound.begin);
  } else if (name == "define") {
    HandleDefine(args, pound.begin);
  } else if (name == "undef") {
    HandleUndef(args, pound.begin);
  } else if (name == "ifdef" || name == "ifndef" || name == "else" ||
             name == "endif") {
    HandleConditional(name, args, pound.begin);
  } else {
    HandleUnknownDirective(name, pound.begin);
  }
}
```

### `HandleInclude`

```cpp
void Preprocessor::HandleInclude(std::string_view args, SourceLocation location) {
  std::size_t i = 0;
  while (i < args.size() && IsWhitespace(args[i])) {
    ++i;
  }
  if (i >= args.size()) {
    Diagnose(kIdMalformedInclude, location, "malformed #include");
    return;
  }

  const char open = args[i];
  char close = '\0';
  if (open == '"') {
    close = '"';
  } else if (open == '<') {
    close = '>';
  }
  if (close == '\0') {
    Diagnose(kIdMalformedInclude, location, "malformed #include");
    return;
  }

  const std::size_t close_pos = args.find(close, i + 1);
  if (close_pos == std::string_view::npos) {
    Diagnose(kIdMalformedInclude, location, "malformed #include");
    return;
  }

  const std::string_view name = args.substr(i + 1, close_pos - i - 1);
  for (std::size_t j = close_pos + 1; j < args.size(); ++j) {
    if (!IsWhitespace(args[j])) {
      Diagnose(kIdMalformedInclude, location, "malformed #include");
      return;
    }
  }

  // Nesting limit (D33), checked before opening the file so that it is reported
  // exactly once rather than at every level.
  if (include_depth_ >= kMaxIncludeDepth) {
    Diagnose(kIdMaxIncludeDepth, location, "maximum #include depth exceeded");
    return;
  }

  const FileId file = ResolveInclude(name, open == '"', location);
  if (file == kNoFile) {
    return;  // ResolveInclude diagnosed E0015
  }

  ++include_depth_;
  ProcessUnit(file, /*is_top_level=*/false);
  --include_depth_;
}
```

### `ResolveInclude` — returns a `FileId`, not a path

```cpp
FileId Preprocessor::ResolveInclude(std::string_view name, bool quoted,
                                    SourceLocation location) {
  // Quoted: directory of the including file first, then -I paths.
  // Angle:  -I paths only (D32).
  std::vector<std::string> candidates;
  if (quoted) {
    const std::string dir = DirectoryOf(sources_.Path(location.file));
    if (!dir.empty()) {
      candidates.push_back(JoinPath(dir, name));
    }
  }
  for (const std::string& dir : include_paths_) {
    candidates.push_back(JoinPath(dir, name));
  }

  for (const std::string& candidate : candidates) {
    const FileId file = sources_.AddFile(candidate);
    if (file != kNoFile) {
      return file;
    }
  }

  Diagnose(kIdCannotOpenIncludeFile, location,
           std::string("cannot open include file '") + std::string(name) + "'");
  return kNoFile;
}
```

Returning a `FileId` also removes the redundant second `AddFile` call the path-returning version needed.

### `HandleDefine` / `HandleUndef` / `HandleConditional`

These compile as given in M2 except that every malformed-argument diagnostic should use **E0020** rather than `kIdUnknownDirective`. See the decision below; if you reject E0020, leave them on E0010 and skip the catalogue row.

```cpp
void Preprocessor::DiagnoseMalformed(std::string_view what,
                                     SourceLocation location) {
  Diagnose(kIdMalformedDirective, location,
           std::string("malformed ") + std::string(what) + " directive");
}
```

Use it for: `#define` with no name, `#define FOO bar` (trailing garbage), `#undef` with no name or with trailing garbage, and `#ifdef`/`#ifndef` with no name.

---

## `src/support/diagnostic_ids.hh` — append

```cpp
constexpr const char* const kIdMalformedDirective = "E0020";
```

`E0010` currently means "unsupported preprocessor directive", but `HandleDefine`/`HandleUndef`/`HandleConditional` were reusing it for *malformed* directives. That muddies the catalogue: an ID should map to one meaning. E0020 separates them. Confirm or reject — if rejected, the three handlers keep E0010 and no catalogue row is added.

### `docs/diagnostics.md`

```markdown
| E0020 | error | malformed preprocessor directive | M2 |
```

---

## Docs notes

- **D34 rationale needs a small correction.** It currently says M4 will need the muted hook for semantic diagnostics. With the preprocessor filtering tokens, the parser never sees skipped-block code at all, so the hook is lexer-only in practice. Worth fixing while you are in the file.
- **New decision D38 — Malformed directive arguments:** malformed `#define`/`#undef`/`#ifdef` argument lists are diagnosed as E0020, distinct from E0010 (unsupported directive). Pending your confirmation.
- **`docs/language.md` §10**, add: "Directives inside a conditionally-compiled-out block are not processed, except the conditional directives themselves, which must balance."
- Your message refers to `docs/decissions.md`. If that is a typo in the message, ignore this; if it is a real second file, delete it — the README and every D-reference point at `docs/decisions.md`.
- SPDX: confirmed, `MIT` from here on. Please make sure the two `src/pre/` files say `// SPDX-License-Identifier: MIT` rather than `MIT-Modern-Variant`.

---

## Verify

```sh
make clean && make compile-commands && make && make check
```

Expected: **39 passed, 0 failed** (21 from M1 + 18 `pre/*`). If the count differs, the first thing to check is whether the three inline-flagged typos from the M2 message (`kIdMalformed include`, `resolved_file_id`, missing `IsWhitespace`) were applied — the complete files above supersede them, so a clean tree should not need them separately.

One thing I still cannot check from here: whether VS Code reports zero problems. Once `make` is green, run `make compile-commands` again, since the include set in `main.cc` changed.

Once the suite is green, say go and I'll produce M3 (parser, `--dump-ast`, `tests/parse/`) — and this time I will deliver `main.cc` and every other touched file complete rather than as fragments, which is what caused this round.
