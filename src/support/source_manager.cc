#include "support/source_manager.hh"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <utility>

namespace cc {
namespace {
constexpr int kReadBufferSize = 4096;
}  // namespace

FileId SourceManager::AddFile(const std::string& path) {
  for (std::size_t i = 0; i < files_.size(); ++i) {
    if (files_[i].path == path) {
      return static_cast<FileId>(i);
    }
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return kNoFile;
  }

  FileData data;
  data.path = path;

  char buffer[kReadBufferSize];
  for (;;) {
    in.read(buffer, kReadBufferSize);
    const std::streamsize got = in.gcount();
    if (got > 0) {
      data.text.append(buffer, static_cast<std::size_t>(got));
    }
    if (got != kReadBufferSize) {
      break;
    }
  }
  if (in.bad()) {
    return kNoFile;
  }

  data.line_starts.push_back(0);
  for (std::size_t i = 0; i < data.text.size(); ++i) {
    if (data.text[i] == '\n') {
      data.line_starts.push_back(i + 1);
    }
  }

  files_.push_back(std::move(data));
  return static_cast<FileId>(files_.size() - 1);
}

std::string_view SourceManager::Text(FileId file) const {
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) {
    return std::string_view();
  }
  return std::string_view(files_[static_cast<std::size_t>(file)].text);
}

std::string_view SourceManager::Path(FileId file) const {
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) {
    return std::string_view();
  }
  return std::string_view(files_[static_cast<std::size_t>(file)].path);
}

SourceLocation SourceManager::Locate(FileId file, std::size_t offset) const {
  SourceLocation location;
  location.file = file;
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) {
    return location;
  }

  const FileData& data = files_[static_cast<std::size_t>(file)];
  if (offset > data.text.size()) {
    offset = data.text.size();
  }

  const auto line = std::upper_bound(data.line_starts.begin(), data.line_starts.end(), offset);
  const std::size_t index = static_cast<std::size_t>(line - data.line_starts.begin()) - 1;

  location.line = static_cast<int>(index) + 1;
  location.column = static_cast<int>(offset - data.line_starts[index]) + 1;
  location.offset = offset;
  return location;
}

}  // namespace cc
