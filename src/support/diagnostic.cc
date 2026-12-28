#include "support/diagnostic.hh"

#include <cstdio>
#include <string>

namespace cc {
namespace {

const char* SeverityName(Severity severity) {
  switch (severity) {
    case Severity::kNote:
      return "note";
    case Severity::kWarning:
      return "warning";
    case Severity::kError:
      return "error";
  }
  return "error";
}

}  // namespace

void DiagnosticEngine::report(const Diagnostic& diagnostic) {
  if (muted_) {
    return;
  }
  if (diagnostic.severity == Severity::kError) {
    ++error_count_;
  } else if (diagnostic.severity == Severity::kWarning) {
    ++warning_count_;
  }

  emit(diagnostic);
  for (const Diagnostic& note : diagnostic.notes) {
    emit(note);
  }
}

void DiagnosticEngine::emit(const Diagnostic& diagnostic) const {
  std::string out;
  if (diagnostic.location.file != kNoFile) {
    if (sources_ != nullptr) {
      out += sources_->Path(diagnostic.location.file);
    } else {
      out += "-";
    }
    out += ':';
    out += std::to_string(diagnostic.location.line);
    out += ':';
    out += std::to_string(diagnostic.location.column);
    out += ':';
    out += ' ';
  }

  out += SeverityName(diagnostic.severity);
  if (!diagnostic.id.empty()) {
    out += ' ';
    out += diagnostic.id;
    out += ": ";
  }
  out += diagnostic.message;
  out += '\n';

  std::fputs(out.c_str(), stderr);
}

}  // namespace cc
