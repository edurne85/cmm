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

// Skips leading whitespace in `s`, then consumes an identifier. Returns the
// name and writes the index just past it to `end`.
std::string_view ReadIdentifier(std::string_view s, std::size_t* end) {
  std::size_t i = 0;
  while (i < s.size() && IsWhitespace(s[i])) {
    ++i;
  }
  const std::size_t start = i;
  while (i < s.size() && IsDirectiveNameChar(s[i])) {
    ++i;
  }
  *end = i;
  return s.substr(start, i - start);
}

// True if every byte from `from` onwards is whitespace.
bool AllWhitespace(std::string_view s, std::size_t from) {
  for (std::size_t i = from; i < s.size(); ++i) {
    if (!IsWhitespace(s[i])) {
      return false;
    }
  }
  return true;
}

}  // namespace

Preprocessor::Preprocessor(SourceManager& sources, DiagnosticEngine& diagnostics,
                           std::vector<std::string> include_paths)
    : sources_(sources),
      diagnostics_(diagnostics),
      include_paths_(std::move(include_paths)) {}

std::vector<Token> Preprocessor::ProcessFile(const std::string& path) {
  output_.clear();
  conditionals_.clear();
  taking_ = true;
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

  std::size_t name_end = 0;
  const std::string_view name = ReadIdentifier(line.substr(1), &name_end);
  const std::string_view args = line.substr(1 + name_end);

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
  if (!AllWhitespace(args, close_pos + 1)) {
    Diagnose(kIdMalformedInclude, location, "malformed #include");
    return;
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

void Preprocessor::HandleDefine(std::string_view args, SourceLocation location) {
  std::size_t end = 0;
  const std::string_view name = ReadIdentifier(args, &end);
  if (name.empty()) {
    DiagnoseMalformed("#define", location);
    return;
  }

  // Macro-like #define is out of scope (D36): diagnose and define nothing.
  std::size_t j = end;
  while (j < args.size() && IsWhitespace(args[j])) {
    ++j;
  }
  if (j < args.size() && args[j] == '(') {
    Diagnose(kIdMacroLikeDefine, location,
             "macro-like #define is not supported in v1");
    return;
  }

  // Trailing garbage after a flag name is an error (D38).
  if (!AllWhitespace(args, end)) {
    DiagnoseMalformed("#define", location);
    return;
  }

  const std::string flag(name);
  if (std::find(flags_.begin(), flags_.end(), flag) == flags_.end()) {
    flags_.push_back(flag);
    std::sort(flags_.begin(), flags_.end());
  }
}

void Preprocessor::HandleUndef(std::string_view args, SourceLocation location) {
  std::size_t end = 0;
  const std::string_view name = ReadIdentifier(args, &end);
  if (name.empty() || !AllWhitespace(args, end)) {
    DiagnoseMalformed("#undef", location);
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
      Diagnose(kIdUnbalancedEndif, location,
               "#endif without a matching conditional");
      return;
    }
    taking_ = conditionals_.back().parent_taking;
    conditionals_.pop_back();
    return;
  }

  if (keyword == "else") {
    if (conditionals_.empty()) {
      Diagnose(kIdUnbalancedElse, location,
               "#else without a matching conditional");
      return;
    }
    Conditional& c = conditionals_.back();
    if (c.seen_else) {
      Diagnose(kIdDuplicateElse, location, "duplicate #else");
      return;
    }
    c.seen_else = true;
    taking_ = c.parent_taking && !c.test;
    return;
  }

  // ifdef / ifndef
  std::size_t end = 0;
  const std::string_view name = ReadIdentifier(args, &end);
  if (name.empty() || !AllWhitespace(args, end)) {
    DiagnoseMalformed(keyword, location);
    return;
  }

  const bool test = (keyword == "ifdef") ? IsDefined(name) : !IsDefined(name);

  Conditional c;
  c.open = location;
  c.parent_taking = taking_;
  c.test = test;
  c.seen_else = false;
  conditionals_.push_back(c);
  taking_ = taking_ && test;
}

void Preprocessor::HandleUnknownDirective(std::string_view name,
                                          SourceLocation location) {
  if (Taking()) {
    Diagnose(kIdUnknownDirective, location,
             std::string("unsupported preprocessor directive '#") +
                 std::string(name) + "'");
  }
}

bool Preprocessor::IsDefined(std::string_view name) const {
  return std::find(flags_.begin(), flags_.end(), std::string(name)) !=
         flags_.end();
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

void Preprocessor::Diagnose(const char* id, SourceLocation location,
                            std::string message) {
  Diagnostic diagnostic;
  diagnostic.id = id;
  diagnostic.severity = Severity::kError;
  diagnostic.location = location;
  diagnostic.message = std::move(message);
  diagnostics_.report(diagnostic);
}

void Preprocessor::DiagnoseMalformed(std::string_view what,
                                     SourceLocation location) {
  Diagnose(kIdMalformedDirective, location,
           std::string("malformed ") + std::string(what) + " directive");
}

}  // namespace cc
