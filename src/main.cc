// cc-- driver entry point.
//
// M0 deliberately implements no compilation: it establishes the command line
// contract (exit statuses, option names) and provides `--stages` as a progress
// dashboard for the remaining milestones.

#include "support/version.hh"

#include <cstddef>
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
  const char* milestone;
};

constexpr StageInfo kStages[] = {
    {"preprocess", "M2"}, {"lex", "M1"},      {"parse", "M3"},
    {"sema", "M4"},        {"lower", "M5"},   {"verify", "M5"},
    {"optimize", "M9"},    {"codegen", "M6"}, {"emit", "M6"},
};
constexpr std::size_t kStageCount = sizeof(kStages) / sizeof(kStages[0]);

void printUsage(std::FILE* out) {
  std::fputs("usage: cc-- [options] file...\n", out);
  std::fputs("\noptions:\n", out);
  std::fputs("  --help       show this message and exit\n", out);
  std::fputs("  --version    show version and build information\n", out);
  std::fputs("  --stages     list pipeline stages and the milestone that fills them\n", out);
  std::fputs("\nLanguage definition: docs/language.md\n", out);
  std::fputs("Design decisions: docs/decisions.md\n", out);
  std::fputs("6502 ABI: docs/abi-6502.md\n", out);
}

void printVersion() {
  std::printf("cc-- %s (built %s on %s)\n", cc::versionString(), cc::buildStamp(),
              cc::buildHost());
}

void printStages() {
  std::printf("cc-- %s: pipeline stages\n", cc::versionString());
  for (std::size_t i = 0; i < kStageCount; ++i) {
    std::printf("  %-11s planned in %s\n", kStages[i].name, kStages[i].milestone);
  }
}

int run(int argc, char* argv[]) {
  std::vector<std::string> inputs;
  bool wantHelp = false;
  bool wantVersion = false;
  bool wantStages = false;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help") {
      wantHelp = true;
    } else if (arg == "--version") {
      wantVersion = true;
    } else if (arg == "--stages") {
      wantStages = true;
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

  std::fprintf(stderr,
               "cc--: error: compilation is not implemented yet "
               "(%zu input file(s) given; see README.md for milestone status)\n",
               inputs.size());
  return kExitCompilationFailed;
}

}  // namespace

int main(int argc, char* argv[]) { return run(argc, argv); }
