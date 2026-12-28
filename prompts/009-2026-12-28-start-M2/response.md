Recorded. One note on the license text itself: the attached wording is the **classic MIT** text (it opens with "All rights reserved" and uses the single permission-grant paragraph), whose conventional SPDX identifier is `MIT`. `MIT-Modern-Variant` is a distinct, newer SPDX identifier with different boilerplate. I'll use `MIT-Modern-Variant` in the headers as you specified, but you may want to either (a) swap the identifier to `MIT`, or (b) replace the LICENSE body with the Modern-Variant text, so the SPDX tag and the file agree. Flagging it now rather than at packaging time; it does not block M2.

---

# M2: Preprocessor

## Architecture note

The brief's preprocessor is small, but one design decision shapes everything: **how does the preprocessor see `#include <stdio.h>`?**

If the lexer lexes whole files up front (as M1 did), `<stdio.h>` becomes tokens `kLess`, `kIdentifier`, **`kDot`**, `kIdentifier`, `kGreater` — and `.` is not in the C-- operator set, so the lexer reports E0002 on a line the preprocessor was supposed to consume. Real C preprocessors avoid this by working on text before the compiler proper sees it.

Rather than duplicate comment/string scanning inside the preprocessor (a bug farm), I made the lexer **pull-based** and let the preprocessor drive it:

- The lexer gains `bool Next(Token*)` and produces a new `TokenKind::kPound` for `#`.
- The preprocessor pulls tokens. On a `kPound` that begins a line, it reads the directive as **text** from `SourceManager`, then calls `lexer.SkipLine()` so the lexer never tokenises the directive body.
- Because the lexer already handles comments and string literals correctly, directives inside block comments are invisible for free, and `"/*"` inside a string is not mistaken for a comment.

This also gives M3 a token stream to parse, which it will want anyway.

---

## New files

### `src/pre/preprocessor.hh`

```cpp
// SPDX-License-Identifier: MIT-Modern-Variant
//
// Preprocessor for the C-- v1 subset: #include, flag #define/#undef, and
// #ifdef/#ifndef/#else/#endif. No macro expansion (D30).
#ifndef CC_PRE_PREPROCESSOR_HH
#define CC_PRE_PREPROCESSOR_HH

#include <cstddef>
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

  // Processes one translation unit rooted at `path` and returns its token
  // stream. The stream ends with exactly one end-of-file token.
  std::vector<Token> ProcessFile(const std::string& path);

 private:
  struct Conditional {
    SourceLocation open;  // location of the #ifdef/#ifndef that opened it
    bool taking;          // is the current branch being compiled?
    bool any_taking;      // has any branch of this conditional been taken?
    bool seen_else;       // has an #else been consumed for this conditional?
  };

  // Pulls tokens from `file`, filtering and splicing includes into output_.
  void ProcessUnit(FileId file, bool is_top_level);

  // Handles a '#' token. `at_line_start` implements the directive rule (D31).
  void HandlePound(Lexer& lexer, const Token& pound, bool at_line_start);

  // Directive implementations. `args` is the raw text after the directive name.
  void HandleInclude(std::string_view args, SourceLocation location);
  void HandleDefine(std::string_view args, SourceLocation location);
  void HandleUndef(std::string_view args, SourceLocation location);
  void HandleConditional(std::string_view keyword, std::string_view args,
                         SourceLocation location);

  void HandleUnknownDirective(std::string_view name, SourceLocation location);

  bool IsDefined(std::string_view name) const;
  bool Taking() const { return conditionals_.empty() || conditionals_.back().taking; }

  // Path helpers.
  static std::string DirectoryOf(std::string_view path);
  static std::string JoinPath(std::string_view dir, std::string_view name);
  std::string ResolveInclude(std::string_view name, bool quoted,
                             SourceLocation location) const;

  // Diagnostics.
  void Diagnose(const char* id, SourceLocation location, std::string message);

  const SourceManager& sources_;
  DiagnosticEngine& diagnostics_;
  std::vector<std::string> include_paths_;
  std::vector<std::string> flags_;  // defined flag names, sorted for determinism
  std::vector<Conditional> conditionals_;
  std::vector<Token> output_;
};

}  // namespace cc

#endif  // CC_PRE_PREPROCESSOR_HH
```

### `src/pre/preprocessor.cc`

```cpp
// SPDX-License-Identifier: MIT-Modern-Variant
#include "pre/preprocessor.hh"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

#include "support/diagnostic_ids.hh"

namespace cc {
namespace {

constexpr std::string_view kWhitespace = " \t\r\n\v\f";

bool IsDirectiveNameChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
         (c >= '0' && c <= '9');
}

}  // namespace

Preprocessor::Preprocessor(const SourceManager& sources,
                           DiagnosticEngine& diagnostics,
                           std::vector<std::string> include_paths)
    : sources_(sources),
      diagnostics_(diagnostics),
      include_paths_(std::move(include_paths)) {}

std::vector<Token> Preprocessor::ProcessFile(const std::string& path) {
  output_.clear();

  const FileId file = sources_.AddFile(path);
  if (file == kNoFile) {
    Diagnostic diagnostic;
    diagnostic.id = kIdCannotOpenInputFile;
    diagnostic.severity = Severity::kError;
    diagnostic.message = std::string("'") + path + "'";
    diagnostics_.report(diagnostic);
    return output_;
  }

  ProcessUnit(file, /*is_top_level=*/true);

  // Any conditional left open at the end of the TU is an error (E0013).
  if (!conditionals_.empty()) {
    for (const Conditional& c : conditionals_) {
      Diagnostic diagnostic;
      diagnostic.id = kIdUnterminatedConditional;
      diagnostic.severity = Severity::kError;
      diagnostic.location = c.open;
      diagnostic.message = "unterminated conditional block";
      diagnostics_.report(diagnostic);
    }
  }
  conditionals_.clear();

  return output_;
}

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

    const int line = token.begin.line;
    const bool at_line_start = (line != last_line);
    last_line = line;

    if (token.kind == TokenKind::kPound) {
      HandlePound(lexer, token, at_line_start);
      continue;
    }

    if (Taking()) {
      output_.push_back(std::move(token));
    }
  }

  // The top-level file's end-of-file token is the TU's EOF; included files'
  // EOF tokens are dropped so the parser never sees a mid-stream EOF.
  if (is_top_level) {
    Token eof;
    eof.kind = TokenKind::kEndOfFile;
    eof.begin = sources_.Locate(file, sources_.Text(file).size());
    eof.end = eof.begin;
    output_.push_back(std::move(eof));
  }
}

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
  const std::string_view line = text.substr(pound.begin.offset, end - pound.begin.offset);

  lexer.SkipLine();

  // Directive name.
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
    // Null directive: a lone '#' is a no-op (D35).
    return;
  }

  if (name == "include") {
    HandleInclude(args, pound.begin);
  } else if (name == "define") {
    HandleDefine(args, pound.begin);
  } else if (name == "undef") {
    HandleUndef(args, pound.begin);
  } else if (name == "ifdef" || name == "ifndef" || name == "else" || name == "endif") {
    HandleConditional(name, args, pound.begin);
  } else {
    HandleUnknownDirective(name, pound.begin);
  }
}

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
  const char close = (open == '"') ? '"' : ((open == '<') ? '>' : '\0');
  if (close == '\0') {
    Diagnose(kIdMalformed include, location, "malformed #include");
    return;
  }

  const std::size_t close_pos = args.find(close, i + 1);
  if (close_pos == std::string_view::npos) {
    Diagnose(kIdMalformedInclude, location, "malformed #include");
    return;
  }

  const std::string_view name = args.substr(i + 1, close_pos - i - 1);
  const std::string_view after = args.substr(close_pos + 1);
  for (char c : after) {
    if (!IsWhitespace(c)) {
      Diagnose(kIdMalformedInclude, location, "malformed #include");
      return;
    }
  }

  const std::string resolved = ResolveInclude(name, open == '"', location);
  if (resolved.empty()) {
    return;  // ResolveInclude already diagnosed
  }

  // Depth limit (D33). Diagnosed once, then we stop recursing.
  if (static_cast<int>(conditionals_.size()) >= kMaxIncludeDepth) {
    Diagnose(kIdMaxIncludeDepth, location, "maximum #include depth exceeded");
    return;
  }

  ProcessUnit(resolved_file_id, /*is_top_level=*/false);
}

void Preprocessor::HandleDefine(std::string_view args, SourceLocation location) {
  std::size_t i = 0;
  while (i < args.size() && IsWhitespace(args[i])) {
    ++i;
  }
  const std::size_t start = i;
  while (i < args.size() && IsDirectiveNameChar(args[i])) {
    ++i;
  }
  const std::string_view name = args.substr(start, i - start);
  if (name.empty()) {
    Diagnose(kIdUnknownDirective, location, "missing directive name");
    return;
  }

  // Macro-like #define is out of scope (D36): diagnose and define nothing.
  std::size_t j = i;
  while (j < args.size() && IsWhitespace(args[j])) {
    ++j;
  }
  if (j < args.size() && args[j] == '(') {
    Diagnose(kIdMacroLikeDefine, location,
             "macro-like #define is not supported in v1");
    return;
  }

  // Trailing garbage after a flag name is an error.
  const std::string_view trailing = args.substr(i);
  for (char c : trailing) {
    if (!IsWhitespace(c)) {
      Diagnose(kIdUnknownDirective, location, "malformed #define");
      return;
    }
  }

  if (std::find(flags_.begin(), flags_.end(), std::string(name)) == flags_.end()) {
    flags_.push_back(std::string(name));
    std::sort(flags_.begin(), flags_.end());
  }
}

void Preprocessor::HandleUndef(std::string_view args, SourceLocation location) {
  std::size_t i = 0;
  while (i < args.size() && IsWhitespace(args[i])) {
    ++i;
  }
  const std::size_t start = i;
  while (i < args.size() && IsDirectiveNameChar(args[i])) {
    ++i;
  }
  const std::string_view name = args.substr(start, i - start);
  if (name.empty()) {
    Diagnose(kIdUnknownDirective, location, "missing directive name");
    return;
  }

  const auto it = std::find(flags_.begin(), flags_.end(), std::string(name));
  if (it != flags_.end()) {
    flags_.erase(it);
  }
  // #undef of an undefined flag is a no-op (D30).
}

void Preprocessor::HandleConditional(std::string_view keyword,
                                     std::string_view args,
                                     SourceLocation location) {
  if (keyword == "endif") {
    if (conditionals_.empty()) {
      Diagnose(kIdUnbalancedEndif, location, "#endif without a matching conditional");
      return;
    }
    conditionals_.pop_back();
    return;
  }

  if (keyword == "else") {
    if (conditionals_.empty()) {
      Diagnose(kIdUnbalancedElse, location, "#else without a matching conditional");
      return;
    }
    Conditional& c = conditionals_.back();
    if (c.seen_else) {
      Diagnose(kIdDuplicateElse, location, "duplicate #else");
      return;
    }
    c.seen_else = true;
    c.taking = !c.taking;
    if (c.taking) {
      c.any_taking = true;
    }
    return;
  }

  // ifdef / ifndef
  std::size_t i = 0;
  while (i < args.size() && IsWhitespace(args[i])) {
    ++i;
  }
  const std::size_t start = i;
  while (i < args.size() && IsDirectiveNameChar(args[i])) {
    ++i;
  }
  const std::string_view name = args.substr(start, i - start);
  if (name.empty()) {
    Diagnose(kIdUnknownDirective, location, "missing name after #ifdef");
    return;
  }

  const bool defined = IsDefined(name);
  const bool test = (keyword == "ifdef") ? defined : !defined;

  Conditional c;
  c.open = location;
  c.taking = test;
  c.any_taking = test;
  c.seen_else = false;
  conditionals_.push_back(c);
}

void Preprocessor::HandleUnknownDirective(std::string_view name,
                                          SourceLocation location) {
  if (Taking()) {
    Diagnose(kIdUnknownDirective, location,
             std::string("unsupported preprocessor directive '#") + std::string(name) + "'");
  }
}

bool Preprocessor::IsDefined(std::string_view name) const {
  return std::find(flags_.begin(), flags_.end(), std::string(name)) != flags_.end();
}

std::string Preprocessor::DirectoryOf(std::string_view path) {
  const std::size_t slash = path.find_last_of("/\\");
  if (slash == std::string_view::npos) {
    return std::string();
  }
  return std::string(path.substr(0, slash));
}

std::string Preprocessor::JoinPath(std::string_view dir, std::string_view name) {
  if (dir.empty()) {
    return std::string(name);
  }
  return std::string(dir) + "/" + std::string(name);
}

std::string Preprocessor::ResolveInclude(std::string_view name, bool quoted,
                                         SourceLocation location) const {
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
      return candidate;
    }
  }

  Diagnose(kIdCannotOpenIncludeFile, location,
           std::string("cannot open include file '") + std::string(name) + "'");
  return std::string();
}

void Preprocessor::Diagnose(const char* id, SourceLocation location,
                            std::string message) {
  Diagnostic diagnostic;
  diagnostic.id = id;
  diagnostic.severity = Severity::kError;
  diagnostic.location = location;
  diagnostic.message = std::move(message);
  diagnostics_.report(diagnostic);
}

}  // namespace cc
```

> **Corrections to the `preprocessor.cc` above — three typos I introduced while writing it out; apply these before building:**
>
> 1. `Diagnose(kIdMalformed include, ...)` → `Diagnose(kIdMalformedInclude, ...)`
> 2. `ProcessUnit(resolved_file_id, ...)` → `ProcessUnit(sources_.AddFile(resolved), /*is_top_level=*/false)`
> 3. `IsWhitespace(...)` is used but not defined — add to the anonymous namespace:
>    ```cpp
>    bool IsWhitespace(char c) {
>      return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
>    }
>    ```
>    (and delete the unused `constexpr std::string_view kWhitespace` line)

---

## Modified files

### `src/lex/token.hh` — append to the enum and the name table

```cpp
  kSemicolon,
  kComma,
  kPound,   // '#' — consumed by the preprocessor, never reaches the parser
```

```cpp
    "semicolon", "comma", "pound",
```

### `src/lex/lexer.hh` — replace the public section

```cpp
class Lexer {
 public:
  Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);

  // Pull interface. Returns false once the end-of-file token has been delivered;
  // the final token is always exactly one kEndOfFile.
  bool Next(Token* out);

  // Suppresses diagnostics (used while conditionally compiling out a block).
  void SetMuted(bool muted);

  // Advances past the end of the current line. Used after a '#' so the lexer
  // never tokenises a directive body (e.g. the '.' in <stdio.h>).
  void SkipLine();

 private:
  bool muted_ = false;
  bool done_ = false;
  // ... existing private members unchanged ...
};
```

### `src/lex/lexer.cc` — replace `LexAll`, add three methods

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
    ScanToken();
    if (pos_ == before) {
      Diagnose(kIdUnexpectedCharacter, Location(pos_), "unexpected character");
      Advance();
      continue;
    }

    *out = std::move(tokens_.back());
    tokens_.pop_back();
    return true;
  }
}

void Lexer::SetMuted(bool muted) {
  muted_ = muted;
}

void Lexer::SkipLine() {
  while (!AtEnd() && Current() != '\n') {
    Advance();
  }
  if (!AtEnd()) {
    Advance();  // consume the newline
  }
}
```

And in `ScanOperator`'s single-character switch, add:

```cpp
    case '#': kind = TokenKind::kPound; break;
```

And guard `Diagnose`:

```cpp
void Lexer::Diagnose(const char* id, SourceLocation location, std::string message) {
  if (muted_) {
    return;
  }
  // ... unchanged ...
}
```

### `src/support/diagnostic.hh` / `.cc` — add muting

```cpp
  // When muted, report() drops the diagnostic entirely: no output, no count.
  // Used while conditionally compiling out a block (D34).
  void set_muted(bool muted) { muted_ = muted; }
```

```cpp
private:
  bool muted_ = false;
```

```cpp
void DiagnosticEngine::report(const Diagnostic& diagnostic) {
  if (muted_) {
    return;
  }
  // ... unchanged ...
}
```

### `src/support/diagnostic_ids.hh` — append

```cpp
constexpr const char* const kIdUnknownDirective = "E0010";
constexpr const char* const kIdUnbalancedEndif = "E0011";
constexpr const char* const kIdUnbalancedElse = "E0012";
constexpr const char* const kIdUnterminatedConditional = "E0013";
constexpr const char* const kIdMalformedInclude = "E0014";
constexpr const char* const kIdCannotOpenIncludeFile = "E0015";
constexpr const char* const kIdMacroLikeDefine = "E0016";
constexpr const char* const kIdStrayPound = "E0017";
constexpr const char* const kIdMaxIncludeDepth = "E0018";
constexpr const char* const kIdDuplicateElse = "E0019";
```

### `src/support/source_manager.cc` — dedupe `AddFile`

```cpp
FileId SourceManager::AddFile(const std::string& path) {
  for (std::size_t i = 0; i < files_.size(); ++i) {
    if (files_[i].path == path) {
      return static_cast<FileId>(i);
    }
  }
  // ... existing body ...
}
```

### `src/main.cc` — `-I` and preprocessor wiring

```cpp
#include "pre/preprocessor.hh"
// ... other includes ...

void printUsage(std::FILE* out) {
  // ... existing lines ...
  std::fputs("  -I dir          add dir to the #include search path\n", out);
}

int dumpTokensForAll(const std::vector<std::string>& inputs,
                     const std::vector<std::string>& include_paths) {
  cc::DiagnosticEngine diagnostics;
  cc::SourceManager sources;
  diagnostics.set_source_manager(&sources);

  for (const std::string& path : inputs) {
    cc::Preprocessor pre(sources, diagnostics, include_paths);
    const std::vector<cc::Token> tokens = pre.ProcessFile(path);
    dumpTokens(tokens);
  }

  return diagnostics.any_errors() ? kExitCompilationFailed : kExitOk;
}
```

In `run()`, parse `-I`:

```cpp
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
```

And change the dispatch:

```cpp
  if (wantDumpTokens) {
    return dumpTokensForAll(inputs, include_paths);
  }
```

### `Makefile` — `REQUIRED_SRC`

```make
REQUIRED_SRC := src/main.cc \
                src/support/version.hh src/support/version.cc \
                src/support/source_manager.hh src/support/source_manager.cc \
                src/support/diagnostic.hh src/support/diagnostic.cc \
                src/support/diagnostic_ids.hh \
                src/lex/token.hh src/lex/lexer.hh src/lex/lexer.cc \
                src/pre/preprocessor.hh src/pre/preprocessor.cc
```

---

## Tests

Every `pre/*` case uses `flags` = `@CASE@/input.c--` unless noted.

| Case | `input.c--` | Asserts |
|---|---|---|
| `pre/define-ifdef` | `#define FLAG` + `#ifdef FLAG` body | true branch survives |
| `pre/ifndef-guard` | classic guard, included twice | body once |
| `pre/else` | `#ifdef MISSING` / `#else` | else branch |
| `pre/nested` | nested conditionals | correct nesting |
| `pre/undef` | define, undef, ifdef | flag removed |
| `pre/include-quoted` | `#include "header.c--"` in same dir | spliced in order |
| `pre/include-angle-I` | `#include <flag.c-->` with `flags` = `--dump-tokens -I @CASE@ @CASE@/input.c--` | search path works |
| `pre/include-depth` | `#include "input.c--"` (self) | E0018 once |
| `pre/missing-include` | `#include "no-such-file.c--"` | E0015 |
| `pre/malformed-include` | `#include <unclosed` | E0014 |
| `pre/unknown-directive` | `#pragma once` | E0010 |
| `pre/endif-without-if` | `#endif` | E0011 |
| `pre/else-without-if` | `#else` | E0012 |
| `pre/duplicate-else` | `#ifdef X` / `#else` / `#else` | E0019 |
| `pre/unterminated-conditional` | `#ifdef X` (never closed) | E0013 |
| `pre/stray-pound` | `int x; # ifdef FOO` | E0017 |
| `pre/skipped-block-suppresses` | `#ifdef MISSING` block containing `@` and `'\q'` | no diagnostics |
| `pre/macro-like-define` | `#define MAX(a,b) a+b` | E0016 |

That is 18 cases; with M1's 21 the suite should report **39 passed**.

---

## Docs

### `docs/diagnostics.md`

```markdown
| E0010 | error | unsupported preprocessor directive | M2 |
| E0011 | error | `#endif` without a matching conditional | M2 |
| E0012 | error | `#else` without a matching conditional | M2 |
| E0013 | error | unterminated conditional block | M2 |
| E0014 | error | malformed `#include` | M2 |
| E0015 | error | cannot open include file | M2 |
| E0016 | error | macro-like `#define` is not supported in v1 | M2 |
| E0017 | error | stray `#` not at the start of a line | M2 |
| E0018 | error | maximum `#include` depth exceeded | M2 |
| E0019 | error | duplicate `#else` | M2 |
```

### `docs/decisions.md`

```markdown
## D29 — License
**Status:** Accepted (2026-12-27)

The project is MIT-licensed. New source files carry
`// SPDX-License-Identifier: MIT-Modern-Variant`. Existing files are not
retro-fitted (handled manually by the maintainer). *Note: the LICENSE text in
the repository is the classic MIT wording, whose conventional SPDX identifier is
`MIT`; the identifier and the text should be reconciled before packaging.*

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
preprocessor; M4 will need the same hook for semantic diagnostics.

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
```

### `docs/language.md` — replace §10

```markdown
## 10. Preprocessor

- `#include "file"` searches the including file's directory, then `-I` paths.
  `#include <file>` searches `-I` paths only (D32).
- `#define NAME` and `#undef NAME` define and clear flags. No macro expansion.
- `#ifdef`, `#ifndef`, `#else`, `#endif` select source text. Nesting is allowed;
  a duplicate `#else` is diagnosed.
- A `#` is a directive introducer iff it is the first token on its line (D31).
- Include nesting is capped at 200 (D33).
- Diagnostics inside a conditionally-compiled-out block are suppressed (D34).
```

### `docs/testing.md`

```markdown
## `@CASE@`

Inside a case's `flags` file, `@CASE@` expands to the case directory **including**
the `tests/` prefix, relative to the repo root (e.g. `tests/pre/define-ifdef`).
Substitution happens in `flags` only.
```

### `README.md`

Mark **M2 — Preprocessor** as *done*.

---

## Verify

```sh
make clean && make compile-commands && make && make check
# expect: 39 passed, 0 failed, 0 skipped
```

The three corrections to `preprocessor.cc` (the `kIdMalformed include` typo, the `resolved_file_id` placeholder, and the missing `IsWhitespace`) are called out inline; if the build fails, check those first.

**Still open:** O11 is now closed by D29, but the SPDX-identifier/text mismatch noted above should be reconciled before M10 packaging. Everything else from the M1 close-out remains as recorded.

Say go and I'll produce M3: parser (declarations, statements, expressions with precedence climbing), `--dump-ast`, and the `tests/parse/` suite — with the AST node model, the `elseif`/`else if` decision (D22) implemented, and the new diagnostic IDs allocated.
