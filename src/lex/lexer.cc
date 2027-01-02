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
    if (pos_ == before) {
      Diagnose(kIdUnexpectedCharacter, Location(pos_), "unexpected character");
      Advance();
      continue;
    }

    if (tokens_.size() == count) { continue; }
    *out = std::move(tokens_.back());
    tokens_.pop_back();
    return true;
  }
}

void Lexer::SkipLine() {
  while (!AtEnd() && Current() != '\n') {
    Advance();
  }
  if (!AtEnd()) {
    Advance();  // consume the newline
  }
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
    case '#': kind = TokenKind::kPound; break;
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
