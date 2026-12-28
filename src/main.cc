// cc-- driver entry point.
//
// M2 implements lexing, diagnostics and the preprocessor. Parsing, semantic
// analysis and code generation are still stubs.

#include "lex/token.hh"
#include "pre/preprocessor.hh"
#include "support/diagnostic.hh"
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
    {"preprocess", "done", "M2"},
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
  std::fputs("  --dump-tokens   run the preprocessor and dump the token stream\n", out);
  std::fputs("  -I dir          add dir to the #include search path\n", out);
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
    }
    std::fputc('\n', stdout);
  }
}

int dumpTokensForAll(const std::vector<std::string>& inputs,
                     const std::vector<std::string>& include_paths) {
  cc::DiagnosticEngine diagnostics;
  cc::SourceManager sources;
  diagnostics.set_source_manager(&sources);

  // One Preprocessor per translation unit: flags and conditional state must not
  // leak between inputs.
  for (const std::string& path : inputs) {
    cc::Preprocessor pre(sources, diagnostics, include_paths);
    const std::vector<cc::Token> tokens = pre.ProcessFile(path);
    dumpTokens(tokens);
  }

  // D16: exit 1 whenever any error was reported.
  return diagnostics.any_errors() ? kExitCompilationFailed : kExitOk;
}

int run(int argc, char* argv[]) {
  std::vector<std::string> inputs;
  std::vector<std::string> include_paths;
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
    } else if (arg.rfind("-I", 0) == 0) {
      if (arg.size() > 2) {
        include_paths.push_back(arg.substr(2));
      } else if (++i < argc) {
        include_paths.push_back(argv[i]);
      } else {
        std::fprintf(stderr, "cc--: error: missing argument for -I\n");
        return kExitUsage;
      }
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
    return dumpTokensForAll(inputs, include_paths);
  }

  std::fprintf(stderr,
               "cc--: error: compilation is not implemented yet "
               "(%zu input file(s) given; see README.md for milestone status)\n",
               inputs.size());
  return kExitCompilationFailed;
}

}  // namespace

int main(int argc, char* argv[]) { return run(argc, argv); }
