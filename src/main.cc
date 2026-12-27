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

  for (const std::string& path : inputs) {
    const cc::FileId file = sources.AddFile(path);
    if (file == cc::kNoFile) {
      cc::Diagnostic diagnostic;
      diagnostic.id = cc::kIdCannotOpenInputFile;
      diagnostic.severity = cc::Severity::kError;
      diagnostic.message = std::string("cannot open input file '") + path + "'";
      diagnostics.report(diagnostic);
      continue;
    }

    cc::Lexer lexer(sources, file, diagnostics);
    const std::vector<cc::Token> tokens = lexer.LexAll();
    dumpTokens(tokens);
  }

  // D16: exit 1 whenever any error was reported, regardless of which stage
  // produced it or how many files were involved. Warnings never change the
  // status.
  return diagnostics.any_errors() ? kExitCompilationFailed : kExitOk;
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
