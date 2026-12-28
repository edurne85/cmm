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
  kPound,   // '#' — consumed by the preprocessor, never reaches the parser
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
