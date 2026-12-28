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
