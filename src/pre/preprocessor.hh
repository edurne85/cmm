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
  // Non-const: registering an #include target mutates the SourceManager (D37).
  Preprocessor(SourceManager& sources, DiagnosticEngine& diagnostics,
               std::vector<std::string> include_paths);

  // Processes one translation unit rooted at `path`. The returned stream ends
  // with exactly one end-of-file token.
  std::vector<Token> ProcessFile(const std::string& path);

 private:
  struct Conditional {
    SourceLocation open;   // location of the #ifdef/#ifndef that opened it
    bool parent_taking;    // value of taking_ when this group was opened
    bool test;             // this group's own condition, before #else
    bool seen_else;        // has an #else been consumed?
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
  bool Taking() const { return taking_; }

  static std::string DirectoryOf(std::string_view path);
  static std::string JoinPath(std::string_view dir, std::string_view name);
  FileId ResolveInclude(std::string_view name, bool quoted,
                        SourceLocation location);

  void Diagnose(const char* id, SourceLocation location, std::string message);

  SourceManager& sources_;
  DiagnosticEngine& diagnostics_;
  std::vector<std::string> include_paths_;
  std::vector<std::string> flags_;  // defined flag names, kept sorted
  std::vector<Conditional> conditionals_;
  std::vector<Token> output_;
  bool taking_ = true;  // AND of all enclosing groups
  int include_depth_ = 0;
};

}  // namespace cc

#endif  // CC_PRE_PREPROCESSOR_HH
