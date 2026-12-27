// Owns the text of every source file seen so far and maps byte offsets to
// locations. M1 reads whole files; #include support arrives at M2.
#ifndef CC_SUPPORT_SOURCE_MANAGER_HH
#define CC_SUPPORT_SOURCE_MANAGER_HH

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace cc {

// Identifies a source file. kNoFile means "no known location".
using FileId = int;
constexpr FileId kNoFile = -1;

// A resolved location. Line and column are 1-based; column counts bytes, not
// UTF-8 code points (docs/decisions.md D28).
struct SourceLocation {
  FileId file = kNoFile;
  int line = 1;
  int column = 1;
  std::size_t offset = 0;
};

class SourceManager {
 public:
  // Reads `path` in full. Returns kNoFile if it cannot be read; the caller
  // reports the diagnostic (E0001).
  FileId AddFile(const std::string& path);

  // Full text of a file. Empty for kNoFile.
  std::string_view Text(FileId file) const;

  // Path as given to AddFile. Empty for kNoFile.
  std::string_view Path(FileId file) const;

  // Resolves a byte offset to a 1-based line and byte column. Offsets past the
  // end of a file clamp to its size.
  SourceLocation Locate(FileId file, std::size_t offset) const;

 private:
  struct FileData {
    std::string path;
    std::string text;
    std::vector<std::size_t> line_starts;  // offset of each line's first byte
  };
  std::vector<FileData> files_;
};

}  // namespace cc

#endif  // CC_SUPPORT_SOURCE_MANAGER_HH
