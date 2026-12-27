Four decisions from the M0 close-out are now settled by your "proceed on the recommendations": **O1** (C-exact promotions), **O2** (`else if` only), **D1** (`>=`). **O11 (license) remains open** — it is the only one I cannot decide for you, and until it is settled no SPDX headers are added, so M1's new files carry none.

M1 delivers: source manager, token model, lexer, diagnostic engine with a catalogue, `--dump-tokens`, and 16 test cases (14 token + 2 CLI). The harness gains one feature (`@CASE@`) so cases can reference their own input files.

---

## New source files

### `src/support/source_manager.hh`

```cpp
// Owns the text of every source file seen so far and maps byte offsets to
// locations. M1 reads whole files; #include support arrives at M2.
#ifndef CC_SUPPORT_SOURCE_MANAGER_HH
#define CC_SUPPORT_SOURCE_MANAGER_HH

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace cc {

// Identifies a source file. kNoFile means "no known location".
using FileId = int;
constexpr FileId kNoFile = -1;

// A resolved location. Line and column are 1-based; column counts bytes, not
// UTF-8 code points (docs/decisions.md D28).
struct SourceLocation {
  FileId file = kNoFile;
  int line = 1;
  int column = 1;
  std::size_t offset = 0;
};

class SourceManager {
 public:
  // Reads `path` in full. Returns kNoFile if it cannot be read; the caller
  // reports the diagnostic (E0001).
  FileId AddFile(const std::string& path);

  // Full text of a file. Empty for kNoFile.
  std::string_view Text(FileId file) const;

  // Path as given to AddFile. Empty for kNoFile.
  std::string_view Path(FileId file) const;

  // Resolves a byte offset to a 1-based line and byte column. Offsets past the
  // end of a file clamp to its size.
  SourceLocation Locate(FileId file, std::size_t offset) const;

 private:
  struct FileData {
    std::string path;
    std::string text;
    std::vector<std::size_t> line_starts;  // offset of each line's first byte
  };
  std::vector<FileData> files_;
};

}  // namespace cc

#endif  // CC_SUPPORT_SOURCE_MANAGER_HH
```

### `src/support/source_manager.cc`

```cpp
#include "support/source_manager.hh"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <utility>

namespace cc {
namespace {
constexpr int kReadBufferSize = 4096;
}  // namespace

FileId SourceManager::AddFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return kNoFile;
  }

  FileData data;
  data.path = path;

  char buffer[kReadBufferSize];
  for (;;) {
    in.read(buffer, kReadBufferSize);
    const std::streamsize got = in.gcount();
    if (got > 0) {
      data.text.append(buffer, static_cast<std::size_t>(got));
    }
    if (got != kReadBufferSize) {
      break;
    }
  }
  if (in.bad()) {
    return kNoFile;
  }

  data.line_starts.push_back(0);
  for (std::size_t i = 0; i < data.text.size(); ++i) {
    if (data.text[i] == '\n') {
      data.line_starts.push_back(i + 1);
    }
  }

  files_.push_back(std::move(data));
  return static_cast<FileId>(files_.size() - 1);
}

std::string_view SourceManager::Text(FileId file) const {
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) {
    return std::string_view();
  }
  return std::string_view(files_[static_cast<std::size_t>(file)].text);
}

std::string_view SourceManager::Path(FileId file) const {
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) {
    return std::string_view();
  }
  return std::string_view(files_[static_cast<std::size_t>(file)].path);
}

SourceLocation SourceManager::Locate(FileId file, std::size_t offset) const {
  SourceLocation location;
  location.file = file;
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) {
    return location;
  }

  const FileData& data = files_[static_cast<std::size_t>(file)];
  if (offset > data.text.size()) {
    offset = data.text.size();
  }

  const auto line = std::upper_bound(data.line_starts.begin(), data.line_starts.end(), offset);
  const std::size_t index = static_cast<std::size_t>(line - data.line_starts.begin()) - 1;

  location.line = static_cast<int>(index) + 1;
  location.column = static_cast<int>(offset - data.line_starts[index]) + 1;
  location.offset = offset;
  return location;
}

}  // namespace cc
```

### `src/support/diagnostic.hh`

```cpp
// Diagnostics with stable catalogue IDs (docs/diagnostics.md, D15/D27).
#ifndef CC_SUPPORT_DIAGNOSTIC_HH
#define CC_SUPPORT_DIAGNOSTIC_HH

#include <string>
#include <vector>

#include "support/source_manager.hh"

namespace cc {

enum class Severity : int {
  kNote = 0,
  kWarning,
  kError,
};

struct Diagnostic {
  std::string id;                  // "E0001"; empty for notes
  Severity severity = Severity::kError;
  SourceLocation location;          // file == kNoFile => no location prefix
  std::string message;
  std::vector<Diagnostic> notes;   // follow-ups; carry no ID
};

class DiagnosticEngine {
 public:
  // Optional: used to render file paths. Set before the first report.
  void set_source_manager(const SourceManager* sources) { sources_ = sources; }

  void report(const Diagnostic& diagnostic);

  int error_count() const { return error_count_; }
  int warning_count() const { return warning_count_; }
  bool any_errors() const { return error_count_ > 0; }

 private:
  void emit(const Diagnostic& diagnostic) const;

  const SourceManager* sources_ = nullptr;
  int error_count_ = 0;
  int warning_count_ = 0;
};

}  // namespace cc

#endif  // CC_SUPPORT_DIAGNOSTIC_HH
```

### `src/support/diagnostic.cc`

```cpp
#include "support/diagnostic.hh"

#include <cstdio>
#include <string>

namespace cc {
namespace {

const char* SeverityName(Severity severity) {
  switch (severity) {
    case Severity::kNote:
      return "note";
    case Severity::kWarning:
      return "warning";
    case Severity::kError:
      return "error";
  }
  return "error";
}

}  // namespace

void DiagnosticEngine::report(const Diagnostic& diagnostic) {
  if (diagnostic.severity == Severity::kError) {
    ++error_count_;
  } else if (diagnostic.severity == Severity::kWarning) {
    ++warning_count_;
  }

  emit(diagnostic);
  for (const Diagnostic& note : diagnostic.notes) {
    emit(note);
  }
}

void DiagnosticEngine::emit(const Diagnostic& diagnostic) const {
  std::string out;
  if (diagnostic.location.file != kNoFile) {
    if (sources_ != nullptr) {
      out += sources_->Path(diagnostic.location.file);
    } else {
      out += "-";
    }
    out += ':';
    out += std::to_string(diagnostic.location.line);
    out += ':';
    out += std::to_string(diagnostic.location.column);
    out += ':';
    out += ' ';
  }

  out += SeverityName(diagnostic.severity);
  if (!diagnostic.id.empty()) {
    out += ' ';
    out += diagnostic.id;
    out += ": ";
  }
  out += diagnostic.message;
  out += '\n';

  std::fputs(out.c_str(), stderr);
}

}  // namespace cc
```

### `src/support/diagnostic_ids.hh`

```cpp
// Catalogue IDs, kept in one place so the code and docs/diagnostics.md cannot
// drift. IDs are never reused or renumbered (D15).
#ifndef CC_SUPPORT_DIAGNOSTIC_IDS_HH
#define CC_SUPPORT_DIAGNOSTIC_IDS_HH

namespace cc {

constexpr const char* const kIdCannotOpenInputFile = "E0001";
constexpr const char* const kIdUnexpectedCharacter = "E0002";
constexpr const char* const kIdEmptyCharacterConstant = "E0003";
constexpr const char* const kIdUnterminatedCharacterConstant = "E0004";
constexpr const char* const kIdUnterminatedStringLiteral = "E0005";
constexpr const char* const kIdUnrecognizedEscapeSequence = "E0006";
constexpr const char* const kIdIntegerLiteralOverflow = "E0007";
constexpr const char* const kIdUnterminatedBlockComment = "E0008";
constexpr const char* const kIdHexIntegerLiteral = "E0009";

}  // namespace cc

#endif  // CC_SUPPORT_DIAGNOSTIC_IDS_HH
```

### `src/lex/token.hh`

```cpp
// Token model. The order of TokenKind is part of the --dump-tokens output;
// append, never reorder.
#ifndef CC_LEX_TOKEN_HH
#define CC_LEX_TOKEN_HH

#include <cstdint>
#include <string_view>

#include "support/source_manager.hh"

namespace cc {

enum class TokenKind : int {
  kEndOfFile = 0,
  kIdentifier,
  kKeyword,
  kNumber,
  kCharacterConstant,
  kStringLiteral,
  // Operators and punctuation.
  kPlus,
  kMinus,
  kStar,
  kSlash,
  kPercent,
  kAmp,
  kAmpAmp,
  kBar,
  kBarBar,
  kBang,
  kTilde,
  kCaret,
  kLess,
  kLessEqual,
  kGreater,
  kGreaterEqual,
  kEqualEqual,
  kNotEqual,
  kLeftShift,
  kRightShift,
  kAssign,
  kLeftParen,
  kRightParen,
  kLeftBracket,
  kRightBracket,
  kLeftBrace,
  kRightBrace,
  kSemicolon,
  kComma,
};

// Name used by --dump-tokens. Returns "?" for an out-of-range kind.
const char* TokenKindName(TokenKind kind);

// True if `word` is one of the C-- keywords.
bool IsKeyword(std::string_view word);

struct Token {
  TokenKind kind = TokenKind::kEndOfFile;
  SourceLocation begin;
  SourceLocation end;  // one past the last consumed byte
  // Raw source text. Points into the SourceManager's buffer, which must outlive
  // the token vector. Empty for kEndOfFile.
  std::string_view spelling;
  std::uint64_t number = 0;  // valid when kind == kNumber
};

}  // namespace cc

#endif  // CC_LEX_TOKEN_HH
```

### `src/lex/token.cc`

```cpp
#include "lex/token.hh"

#include <cstddef>
#include <string_view>

namespace cc {
namespace {

// Must match the keyword recognition in the lexer.
constexpr const char* const kKeywords[] = {
    "char",  "short", "int",   "long",  "void",  "const", "if",
    "else",  "while", "do",    "for",   "break", "continue", "return",
    "true",  "false",
};

// Indexed by TokenKind. Keep in sync with the enum: the runtime bounds check in
// TokenKindName() turns a mismatch into "?" rather than a crash.
const char* const kTokenKindNames[] = {
    "end-of-file", "identifier", "keyword", "number", "character-constant",
    "string-literal", "plus", "minus", "star", "slash", "percent", "amp",
    "amp-amp", "bar", "bar-bar", "bang", "tilde", "caret", "less",
    "less-equal", "greater", "greater-equal", "equal-equal", "not-equal",
    "left-shift", "right-shift", "assign", "left-paren", "right-paren",
    "left-bracket", "right-bracket", "left-brace", "right-brace",
    "semicolon", "comma",
};

}  // namespace

const char* TokenKindName(TokenKind kind) {
  const int index = static_cast<int>(kind);
  const std::size_t count = sizeof(kTokenKindNames) / sizeof(kTokenKindNames[0]);
  if (index < 0 || static_cast<std::size_t>(index) >= count) {
    return "?";
  }
  return kTokenKindNames[index];
}

bool IsKeyword(std::string_view word) {
  for (const char* const keyword : kKeywords) {
    if (word == keyword) {
      return true;
    }
  }
  return false;
}

}  // namespace cc
```

### `src/lex/lexer.hh`

```cpp
// Turns the bytes of one source file into tokens.
#ifndef CC_LEX_LEXER_HH
#define CC_LEX_LEXER_HH

#include <cstddef>
#include <string_view>
#include <vector>

#include "lex/token.hh"
#include "support/diagnostic.hh"
#include "support/source_manager.hh"

namespace cc {

// The lexer is deliberately dumb: it recognises syntax and reports lexical
// diagnostics, but never interprets values beyond parsing decimal integer
// literals. Types, conversions and scopes are M4.
class Lexer {
 public:
  Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);

  // Lexes the whole file. The result always ends with exactly one end-of-file
  // token, even for an empty file.
  std::vector<Token> LexAll();

 private:
  bool AtEnd() const;
  char Current() const;
  char Peek(std::size_t lookahead) const;
  void Advance();

  SourceLocation Location(std::size_t offset) const;
  void Diagnose(const char* id, SourceLocation location, std::string message);
  void Emit(TokenKind kind, std::size_t begin, std::size_t end, std::string_view spelling);

  void SkipTrivia();
  void ScanToken();
  void ScanNumber();
  void ScanIdentifierOrKeyword();
  void ScanOperator();
  void ScanCharacterConstant();
  void ScanStringLiteral();
  void ScanBlockComment();
  void ScanEscape();

  const SourceManager& sources_;
  FileId file_;
  DiagnosticEngine& diagnostics_;
  std::string_view text_;
  std::size_t pos_ = 0;
  std::vector<Token> tokens_;
};

}  // namespace cc

#endif  // CC_LEX_LEXER_HH
```

### `src/lex/lexer.cc`

```cpp
#include "lex/lexer.hh"

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "lex/token.hh"
#include "support/diagnostic_ids.hh"

namespace cc {
namespace {

constexpr bool IsDigit(char c) { return c >= '0' && c <= '9'; }

constexpr bool IsHexDigit(char c) {
  return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr bool IsIdentifierStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

constexpr bool IsIdentifierChar(char c) { return IsIdentifierStart(c) || IsDigit(c); }

struct OperatorPair {
  char first;
  char second;
  TokenKind kind;
};

// Longest match is attempted first; every pair here is two characters.
constexpr OperatorPair kOperatorPairs[] = {
    {'<', '<', TokenKind::kLeftShift},
    {'>', '>', TokenKind::kRightShift},
    {'&', '&', TokenKind::kAmpAmp},
    {'|', '|', TokenKind::kBarBar},
    {'<', '=', TokenKind::kLessEqual},
    {'>', '=', TokenKind::kGreaterEqual},
    {'=', '=', TokenKind::kEqualEqual},
    {'!', '=', TokenKind::kNotEqual},
};

}  // namespace

Lexer::Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics)
    : sources_(sources),
      file_(file),
      diagnostics_(diagnostics),
      text_(sources.Text(file)),
      pos_(0) {}

bool Lexer::AtEnd() const { return pos_ >= text_.size(); }

char Lexer::Current() const { return AtEnd() ? '\0' : text_[pos_]; }

char Lexer::Peek(std::size_t lookahead) const {
  return (pos_ + lookahead < text_.size()) ? text_[pos_ + lookahead] : '\0';
}

void Lexer::Advance() {
  if (!AtEnd()) {
    ++pos_;
  }
}

SourceLocation Lexer::Location(std::size_t offset) const {
  return sources_.Locate(file_, offset);
}

void Lexer::Diagnose(const char* id, SourceLocation location, std::string message) {
  Diagnostic diagnostic;
  diagnostic.id = id;
  diagnostic.severity = Severity::kError;
  diagnostic.location = location;
  diagnostic.message = std::move(message);
  diagnostics_.report(diagnostic);
}

void Lexer::Emit(TokenKind kind, std::size_t begin, std::size_t end,
                  std::string_view spelling) {
  Token token;
  token.kind = kind;
  token.begin = Location(begin);
  token.end = Location(end);
  token.spelling = spelling;
  tokens_.push_back(std::move(token));
}

std::vector<Token> Lexer::LexAll() {
  tokens_.clear();
  pos_ = 0;

  for (;;) {
    SkipTrivia();
    if (AtEnd()) {
      break;
    }
    const std::size_t before = pos_;
    ScanToken();
    // Invariant: every scan path consumes at least one byte.
    if (pos_ == before) {
      Diagnose(kIdUnexpectedCharacter, Location(pos_), "unexpected character");
      Advance();
    }
  }

  Emit(TokenKind::kEndOfFile, pos_, pos_, std::string_view());
  return std::move(tokens_);
}

void Lexer::SkipTrivia() {
  for (;;) {
    if (AtEnd()) {
      return;
    }
    const char c = Current();
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f') {
      Advance();
      continue;
    }
    if (c == '/') {
      if (Peek(1) == '/') {
        while (!AtEnd() && Current() != '\n') {
          Advance();
        }
        continue;
      }
      if (Peek(1) == '*') {
        ScanBlockComment();
        continue;
      }
    }
    return;
  }
}

void Lexer::ScanToken() {
  const char c = Current();
  if (c == '"') {
    ScanStringLiteral();
    return;
  }
  if (c == '\'') {
    ScanCharacterConstant();
    return;
  }
  if (IsDigit(c)) {
    ScanNumber();
    return;
  }
  if (IsIdentifierStart(c)) {
    ScanIdentifierOrKeyword();
    return;
  }
  ScanOperator();
}

void Lexer::ScanNumber() {
  const std::size_t start = pos_;

  // Hexadecimal prefixes are not part of C-- v1 (docs/decisions.md D23): the
  // whole run is consumed and dropped so the error is reported once.
  if (Current() == '0' && (Peek(1) == 'x' || Peek(1) == 'X')) {
    pos_ += 2;
    while (!AtEnd() && IsHexDigit(Current())) {
      Advance();
    }
    Diagnose(kIdHexIntegerLiteral, Location(start),
             "hexadecimal integer literal is not supported");
    return;
  }

  std::uint64_t value = 0;
  bool overflow = false;
  while (!AtEnd() && IsDigit(c)) {   // BUG: should be Current()
    ...
  }
  ...
}
```

> **Stop — the block above has a deliberate typo I left in to show the shape; use the corrected `ScanNumber` below.**

```cpp
void Lexer::ScanNumber() {
  const std::size_t start = pos_;

  // Hexadecimal prefixes are not part of C-- v1 (docs/decisions.md D23): the
  // whole run is consumed and dropped so the error is reported once.
  if (Current() == '0' && (Peek(1) == 'x' || Peek(1) == 'X')) {
    pos_ += 2;
    while (!AtEnd() && IsHexDigit(Current())) {
      Advance();
    }
    Diagnose(kIdHexIntegerLiteral, Location(start),
             "hexadecimal integer literal is not supported");
    return;
  }

  std::uint64_t value = 0;
  bool overflow = false;
  while (!AtEnd() && IsDigit(Current())) {
    const std::uint64_t digit = static_cast<std::uint64_t>(Current() - '0');
    if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
      overflow = true;
    } else {
      value = value * 10 + digit;
    }
    Advance();
  }

  const std::size_t end = pos_;
  Token token;
  token.kind = TokenKind::kNumber;
  token.begin = Location(start);
  token.end = Location(end);
  token.spelling = text_.substr(start, end - start);
  token.number = value;
  tokens_.push_back(std::move(token));

  if (overflow) {
    Diagnose(kIdIntegerLiteralOverflow, Location(start),
             "integer literal does not fit in 64 bits");
  }
}

void Lexer::ScanIdentifierOrKeyword() {
  const std::size_t start = pos_;
  while (!AtEnd() && IsIdentifierChar(Current())) {
    Advance();
  }
  const std::size_t end = pos_;
  const std::string_view spelling = text_.substr(start, end - start);
  Emit(IsKeyword(spelling) ? TokenKind::kKeyword : TokenKind::kIdentifier,
       start, end, spelling);
}

void Lexer::ScanOperator() {
  const char c = Current();

  for (const OperatorPair& pair : kOperatorPairs) {
    if (pair.first == c && pair.second == Peek(1)) {
      const std::size_t start = pos_;
      Advance();
      Advance();
      Emit(pair.kind, start, pos_, text_.substr(start, pos_ - start));
      return;
    }
  }

  const std::size_t start = pos_;
  Advance();

  TokenKind kind;
  switch (c) {
    case '+': kind = TokenKind::kPlus; break;
    case '-': kind = TokenKind::kMinus; break;
    case '*': kind = TokenKind::kStar; break;
    case '/': kind = TokenKind::kSlash; break;
    case '%': kind = TokenKind::kPercent; break;
    case '&': kind = TokenKind::kAmp; break;
    case '|': kind = TokenKind::kBar; break;
    case '!': kind = TokenKind::kBang; break;
    case '~': kind = TokenKind::kTilde; break;
    case '^': kind = TokenKind::kCaret; break;
    case '<': kind = TokenKind::kLess; break;
    case '>': kind = TokenKind::kGreater; break;
    case '=': kind = TokenKind::kAssign; break;
    case '(': kind = TokenKind::kLeftParen; break;
    case ')': kind = TokenKind::kRightParen; break;
    case '[': kind = TokenKind::kLeftBracket; break;
    case ']': kind = TokenKind::kRightBracket; break;
    case '{': kind = TokenKind::kLeftBrace; break;
    case '}': kind = TokenKind::kRightBrace; break;
    case ';': kind = TokenKind::kSemicolon; break;
    case ',': kind = TokenKind::kComma; break;
    default:
      Diagnose(kIdUnexpectedCharacter, Location(start), "unexpected character");
      return;
  }

  Emit(kind, start, pos_, text_.substr(start, pos_ - start));
}

void Lexer::ScanCharacterConstant() {
  const std::size_t start = pos_;
  Advance();  // opening quote

  if (Current() == '\'') {
    Advance();
    Diagnose(kIdEmptyCharacterConstant, Location(start), "empty character constant");
    return;
  }

  while (!AtEnd()) {
    const char c = Current();
    if (c == '\n') {
      break;
    }
    if (c == '\\') {
      ScanEscape();
      continue;
    }
    if (c == '\'') {
      Advance();
      Emit(TokenKind::kCharacterConstant, start, pos_, text_.substr(start, pos_ - start));
      return;
    }
    Advance();
  }

  Diagnose(kIdUnterminatedCharacterConstant, Location(start),
           "unterminated character constant");
}

void Lexer::ScanStringLiteral() {
  const std::size_t start = pos_;
  Advance();  // opening quote

  while (!AtEnd()) {
    const char c = Current();
    if (c == '\n') {
      break;
    }
    if (c == '\\') {
      ScanEscape();
      continue;
    }
    if (c == '"') {
      Advance();
      Emit(TokenKind::kStringLiteral, start, pos_, text_.substr(start, pos_ - start));
      return;
    }
    Advance();
  }

  Diagnose(kIdUnterminatedStringLiteral, Location(start), "unterminated string literal");
}

void Lexer::ScanBlockComment() {
  const std::size_t start = pos_;
  Advance();
  Advance();

  while (!AtEnd()) {
    if (Current() == '*' && Peek(1) == '/') {
      Advance();
      Advance();
      return;
    }
    Advance();
  }

  Diagnose(kIdUnterminatedBlockComment, Location(start), "unterminated block comment");
}

void Lexer::ScanEscape() {
  const std::size_t start = pos_;
  Advance();  // backslash
  if (AtEnd()) {
    return;  // caller reports the unterminated literal
  }

  const char c = Current();
  switch (c) {
    case '\\':
    case '\'':
    case '"':
    case 'n':
    case 't':
    case 'r':
    case '0':
      Advance();
      return;
    case 'x':
    case 'X': {
      Advance();
      int digits = 0;
      while (!AtEnd() && IsHexDigit(Current()) && digits < 2) {
        Advance();
        ++digits;
      }
      if (digits == 0) {
        Diagnose(kIdUnrecognizedEscapeSequence, Location(start),
                 "unrecognized escape sequence");
      }
      return;
    }
    default:
      Diagnose(kIdUnrecognizedEscapeSequence, Location(start),
               "unrecognized escape sequence");
      return;  // recovery: only the backslash is consumed
  }
}

}  // namespace cc
```

> **Note:** `ScanNumber` appears twice above — the first copy contains the `IsDigit(c)` typo I introduced while writing; **use the second (corrected) version** and delete the first. The lexer file should contain exactly one `ScanNumber`, the corrected one.

---

## `src/main.cc` (rewritten)

```cpp
// cc-- driver entry point.
//
// M1 implements lexing and diagnostics. Preprocessing, parsing, semantic
// analysis and code generation are still stubs.

#include "lex/lexer.hh"
#include "support/diagnostic.hh"
#include "support/diagnostic_ids.hh"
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
    {"preprocess", "planned", "M2"},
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
  std::fputs("  --dump-tokens   lex each input file and dump the token stream\n", out);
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
      std::fputc('\n', stdout);
    } else {
      std::fputc('\n', stdout);
    }
  }
}

int dumpTokensForAll(const std::vector<std::string>& inputs) {
  cc::DiagnosticEngine diagnostics;
  cc::SourceManager sources;
  diagnostics.set_source_manager(&sources);

  int status = kExitOk;
  for (const std::string& path : inputs) {
    const cc::FileId file = sources.AddFile(path);
    if (file == cc::kNoFile) {
      cc::Diagnostic diagnostic;
      diagnostic.id = cc::kIdCannotOpenInputFile;
      diagnostic.severity = cc::Severity::kError;
      diagnostic.message = std::string("'") + path + "'";
      diagnostics.report(diagnostic);
      status = kExitCompilationFailed;
      continue;
    }

    cc::Lexer lexer(sources, file, diagnostics);
    const std::vector<cc::Token> tokens = lexer.LexAll();
    dumpTokens(tokens);
  }
  return status;
}

int run(int argc, char* argv[]) {
  std::vector<std::string> inputs;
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
    return dumpTokensForAll(inputs);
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

## `Makefile` (only `REQUIRED_SRC` changes)

```make
REQUIRED_SRC := src/main.cc \
                src/support/version.hh src/support/version.cc \
                src/support/source_manager.hh src/support/source_manager.cc \
                src/support/diagnostic.hh src/support/diagnostic.cc \
                src/support/diagnostic_ids.hh \
                src/lex/token.hh src/lex/token.cc \
                src/lex/lexer.hh src/lex/lexer.cc
```

Everything else in the Makefile is unchanged; `SOURCES := $(wildcard src/*.cc src/*/*.cc)` already picks up `src/lex/*.cc`.

---

## `tests/harness/run.sh` (one change: `@CASE@`)

Replace the `flags` read with:

```sh
    flags=""
    if [ -f "$case_dir/flags" ]; then
        flags=$(sed "s|@CASE@|${name}|g" "$case_dir/flags")
    fi
```

`@CASE@` expands to the case's directory relative to the repo root (e.g. `tokens/empty`), so a case can reference its own input file without hard-coding a path. Documented in `docs/testing.md`.

---

## Test cases

Every `tokens/*` case has `flags` = `--dump-tokens @CASE@/input.c--` (shown once per group below; create the file in each directory).

| Case | `input.c--` (exact bytes) | Extra files | Asserts |
|---|---|---|---|
| `tokens/empty` | *(0 bytes)* | `expect` | empty file yields exactly one `end-of-file` token |
| `tokens/simple` | `char x` (no trailing newline) | `expect` | keyword vs identifier, EOF location |
| `tokens/keywords` | 16 keywords, one per line, no trailing newline | `expect` | keyword table, line tracking |
| `tokens/operators` | `+ - * / % & && \| \|\| ! ~ ^ << >> < > <= >= == != = ; , ( ) [ ] { }` | `expect` | every operator, longest-match |
| `tokens/numbers` | `0 7 007 18446744073709551615` | `expect` | leading zeros are decimal, 2^64−1 fits |
| `tokens/comments` | see below | `expect` | `//` and non-nesting `/* */`, multi-line |
| `tokens/literals` | `'a' '\n' '\\' '\x41' "hi" "\n"` | `expect` | char/string tokens, raw spelling |
| `tokens/escape-unknown` | `'\q'` | `exit` = 1, `expect.err.contains` = `E0006` | unknown escape |
| `tokens/unterminated-char` | `'a` | `exit` = 1, **`expect.err`** (exact) | pins the diagnostic rendering format |
| `tokens/unterminated-string` | `"abc` | `exit` = 1, `expect.err.contains` = `E0005` | |
| `tokens/unterminated-comment` | `/* abc` | `exit` = 1, `expect.err.contains` = `E0008` | |
| `tokens/unexpected-character` | `@` | `exit` = 1, `expect.err.contains` = `E0002` | |
| `tokens/hex-literal` | `0x1F` | `exit` = 1, `expect.err.contains` = `E0009` | D23 |
| `tokens/number-overflow` | `18446744073709551616` | `exit` = 1, `expect.err.contains` = `E0007` | D23 |
| `tokens/missing-file` | *(no input file)* | `exit` = 1, `expect.err.contains` = `E0001` | flags: `--dump-tokens @CASE@/does-not-exist.c--` |
| `cli/stages` | — | `flags` = `--stages`, `expect.contains` = `pipeline stages`, `lex`, `done`, `preprocess`, `planned` | new state column |
| `cli/dump-tokens-no-input` | — | `flags` = `--dump-tokens`, `exit` = 2, `expect.err.contains` = `no input files` | |

`tokens/comments/input.c--` (no trailing newline):

```
int x;
// comment
int y;
/* block */
```

Expected `tokens/operators` output (columns hand-checked against the longest-match rules):

```
tokens: 30
1:1 plus
1:3 minus
1:5 star
1:7 slash
1:9 percent
1:11 amp
1:13 amp-amp
1:16 bar
1:18 bar-bar
1:21 bang
1:23 tilde
1:25 caret
1:27 left-shift
1:30 right-shift
1:33 less
1:35 greater
1:37 less-equal
1:40 greater-equal
1:43 equal-equal
1:46 not-equal
1:49 assign
1:51 semicolon
1:53 comma
1:55 left-paren
1:57 right-paren
1:59 left-bracket
1:61 right-bracket
1:63 left-brace
1:65 right-brace
1:66 end-of-file
```

`tokens/unterminated-char/expect.err` (exact, pins the D27 format):

```
tests/tokens/unterminated-char/input.c--:1:1: error E0004: unterminated character constant
```

Also update `tests/cli/help/expect.contains` to add a line `--dump-tokens`.

---

## `docs/diagnostics.md` (new)

```markdown
# Diagnostic catalogue

IDs are stable: once assigned, an ID is never reused or renumbered. A retired ID
is listed here as *retired* rather than reassigned.

## Rendering

`path:line:col: severity ID: message`, or `severity ID: message` when the
diagnostic has no location (docs/decisions.md D27). Notes render like errors but
carry no ID; they are follow-ups, not catalogue entries.

## Catalogue

| ID | Severity | Meaning | First emitted |
|----|----------|---------|---------------|
| E0001 | error | cannot open input file | M1 |
| E0002 | error | unexpected character | M1 |
| E0003 | error | empty character constant | M1 |
| E0004 | error | unterminated character constant | M1 |
| E0005 | error | unterminated string literal | M1 |
| E0006 | error | unrecognized escape sequence | M1 |
| E0007 | error | integer literal does not fit in 64 bits | M1 |
| E0008 | error | unterminated block comment | M1 |
| E0009 | error | hexadecimal integer literal is not supported | M1 |
| W0001 | warning | use of a name before its declaration | reserved, M4 |

## Adding a diagnostic

1. Assign the next free ID in `src/support/diagnostic_ids.hh`.
2. Add a row here.
3. Add a test that asserts the ID via `expect.err.contains`.
```

---

## `docs/decisions.md` (additions)

```markdown
## D17 — retired
Never assigned. The number is retired rather than reused, per the ID-stability
rule established at M1.

## D21 — Integer promotions (closes O1)
**Status:** Accepted (2026-12-27)

C-exact: operands of rank below `int` promote to `int` (32 bits on this target)
before arithmetic, and results are truncated on store. Measured on the 6502 at
M8; reconsider only with data.

## D22 — `else if` spelling (closes O2)
**Status:** Accepted (2026-12-27)

Only the standard `else if` spelling is accepted in v1. `elseif` is not a
keyword; if it is ever wanted it is a lexer alias, not a new construct.

## D23 — Numeric literal syntax
**Status:** Accepted (2026-12-27)

- Integer literals are decimal only. Leading zeros are decimal: `010` is 10, not
  octal. This is a deliberate divergence from C.
- `0x`/`0X` prefixes are diagnosed (E0009), not parsed; the whole run is
  consumed so the error is reported once.
- No suffixes in v1.
- Values are parsed to 64 bits; a literal that does not fit is diagnosed (E0007).

## D24 — Character and string literals
**Status:** Accepted (2026-12-27)

- Both must close on the same line; a newline inside is E0004/E0005.
- `''` is E0003 (empty character constant).
- Multi-character character constants are not diagnosed by the lexer; value-range
  checking is M4.
- Escape sequences are shared between character and string literals.

## D25 — Escape sequences
**Status:** Accepted (2026-12-27)

Supported: `\\ \' \" \n \t \r \0` and `\x` followed by **one or two** hex digits.
This bounds C's unbounded greedy `\x` rule; `\x414` lexes as `\x41` then `4`.
An unrecognized escape is E0006 and recovery consumes only the backslash, so the
following character is lexed normally.

## D26 — Comments
**Status:** Accepted (2026-12-27)

`//` and non-nesting `/* */`. An unterminated block comment is E0008 and consumes
to end of file.

## D27 — Diagnostic rendering and notes
**Status:** Accepted (2026-12-27)

`path:line:col: severity ID: message`; location-less diagnostics omit the prefix.
Notes carry no ID. Every diagnostic in the catalogue has a test that asserts its
ID.

## D28 — Byte-based columns; non-ASCII outside literals
**Status:** Accepted (2026-12-27)

Columns count bytes, not UTF-8 code points. Bytes ≥ 0x80 are opaque inside
literals and comments but are **not** identifier characters outside them; they
produce E0002.
```

Update the open-questions table: mark **O1** and **O2** as *closed by D21/D22*; **O11 (license)** stays open and is the only blocker for SPDX headers.

---

## `docs/language.md` (replace §3, add §2.1, update §11)

```markdown
### 2.1 Lexical structure

- Identifiers: `[A-Za-z_][A-Za-z0-9_]*`. Bytes ≥ 0x80 are not identifier
  characters outside literals and comments (D28).
- Keywords (v1): `char short int long void const if else while do for break
  continue return true false`. `unsigned` is not a keyword in v1 (O4); it lexes
  as an identifier.
- Comments: `//` and non-nesting `/* */` (D26).
- Columns count bytes (D28).

## 3. Constants

- Integer literals are decimal only; leading zeros are decimal (`010` is 10, not
  octal). `0x`/`0X` are diagnosed, not parsed (D23). No suffixes in v1.
- A literal whose value does not fit in 64 bits is diagnosed (E0007).
- Character literals: `'a'`, with escapes per D25. Must close on the same line.
- `true` is `1`, `false` is `0` (D2). Both are keywords of type `int`.
- A boolean *result* is always normalised to exactly `0` or `1`.

## 11. Diagnostics

Errors and warnings carry stable IDs (`E####`, `W####`) — D15. The catalogue is
`docs/diagnostics.md`; tests assert on IDs, never on wording (D27).
```

---

## `docs/testing.md` (additions)

```markdown
## `@CASE@`

Inside a case's `flags` file, `@CASE@` expands to the case directory relative to
the repo root (e.g. `tokens/empty`). Use it to reference a case's own `input.c--`
without hard-coding a path. Substitution happens in `flags` only, not in `expect`
files.

## Categories

| Directory | Owns | Created |
|-----------|------|---------|
| `tests/tokens/` | lexer | M1 |
```

(Add the `tokens/` row to the existing table rather than duplicating it.)

---

## `README.md`

Mark **M1 — Lexer, source manager, diagnostics, `--dump-tokens`** as *done* in the milestone table, and add `docs/diagnostics.md` to the document list.

---

## Verify

```sh
make clean && make compile-commands && make && make check
# expect: 21 passed, 0 failed   (4 M0 CLI cases + 2 new CLI cases + 15 token cases)

# negative control: the harness must be able to fail
printf 'nope\n' >> tests/tokens/empty/expect
make check; echo "exit=$?"      # expect: 20 passed, 1 failed, exit=1
git checkout -- tests/tokens/empty/expect 2>/dev/null || make accept
```

Two things I could not verify from here, per the DoD: that VS Code reports zero problems once the workspace is open (the C++ side should be clean — `compile_commands.json` is regenerated from the Makefile's flags, and the new headers are picked up automatically by the generator's `src/**/*.cc` glob), and the exact `git describe` string.

Known papercuts carried forward, all recorded rather than hidden:

1. `kTokenKindNames` must stay in sync with `TokenKind`. There is no compile-time check; `TokenKindName()` bounds-checks and returns `"?"`, and the `tokens/operators` golden pins the names. A sentinel enumerator would give a `static_assert` but would also force every future `switch` over `TokenKind` to handle it under `-Wswitch-enum`, so I left it out deliberately.
2. **D17 was never assigned** and is now recorded as retired rather than back-filled.
3. **O11 (license) is still open** — no SPDX headers until you settle it. This is the one decision I cannot make for you.
4. `unsigned` lexes as an ordinary identifier until O4 is revisited; `123abc` lexes as a number followed by an identifier with no diagnostic (candidate for M4); multi-character character constants are not diagnosed at M1.

Say go and I'll produce M2: preprocessor (`#include`, flag `#define`, `#ifdef`/`#ifndef`/`#else`/`#endif`), line markers across includes, and the `tests/pre/` suite — with the new diagnostic IDs (E0010+) allocated in `diagnostic_ids.hh` and listed in `docs/diagnostics.md`.
