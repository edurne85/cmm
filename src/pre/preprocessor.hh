// SPDX-License-Identifier: MIT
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
