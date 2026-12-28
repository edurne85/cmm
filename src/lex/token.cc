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
    "semicolon", "comma", "pound",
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
