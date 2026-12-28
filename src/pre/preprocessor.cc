// SPDX-License-Identifier: MIT
#include "pre/preprocessor.hh"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

#include "support/diagnostic_ids.hh"

namespace cc {
namespace {

bool IsWhitespace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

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
    Diagnose(kIdMalformedInclude, location, "malformed #include");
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

  ProcessUnit(sources_.AddFile(resolved), /*is_top_level=*/false);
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
