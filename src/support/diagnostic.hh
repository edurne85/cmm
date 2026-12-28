// Diagnostics with stable catalogue IDs (docs/diagnostics.md, D15/D27).
#ifndef CC_SUPPORT_DIAGNOSTIC_HH
#define CC_SUPPORT_DIAGNOSTIC_HH

#include <string>
#include <vector>

#include "support/source_manager.hh"

namespace cc {

enum class Severity : int {
  kNote = 0,
  kWarning,
  kError,
};

struct Diagnostic {
  std::string id;                  // "E0001"; empty for notes
  Severity severity = Severity::kError;
  SourceLocation location;          // file == kNoFile => no location prefix
  std::string message;
  std::vector<Diagnostic> notes;   // follow-ups; carry no ID
};

class DiagnosticEngine {
 public:
  // Optional: used to render file paths. Set before the first report.
  void set_source_manager(const SourceManager* sources) { sources_ = sources; }

  void report(const Diagnostic& diagnostic);

  int error_count() const { return error_count_; }
  int warning_count() const { return warning_count_; }
  bool any_errors() const { return error_count_ > 0; }
  void set_muted(bool muted) { muted_ = muted; }

 private:
  bool muted_ = false;
  void emit(const Diagnostic& diagnostic) const;

  const SourceManager* sources_ = nullptr;
  int error_count_ = 0;
  int warning_count_ = 0;
};

}  // namespace cc

#endif  // CC_SUPPORT_DIAGNOSTIC_HH
