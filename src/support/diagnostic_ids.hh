// Catalogue IDs, kept in one place so the code and docs/diagnostics.md cannot
// drift. IDs are never reused or renumbered (D15).
#ifndef CC_SUPPORT_DIAGNOSTIC_IDS_HH
#define CC_SUPPORT_DIAGNOSTIC_IDS_HH

namespace cc {

constexpr const char* const kIdCannotOpenInputFile = "E0001";
constexpr const char* const kIdUnexpectedCharacter = "E0002";
constexpr const char* const kIdEmptyCharacterConstant = "E0003";
constexpr const char* const kIdUnterminatedCharacterConstant = "E0004";
constexpr const char* const kIdUnterminatedStringLiteral = "E0005";
constexpr const char* const kIdUnrecognizedEscapeSequence = "E0006";
constexpr const char* const kIdIntegerLiteralOverflow = "E0007";
constexpr const char* const kIdUnterminatedBlockComment = "E0008";
constexpr const char* const kIdHexIntegerLiteral = "E0009";

}  // namespace cc

#endif  // CC_SUPPORT_DIAGNOSTIC_IDS_HH
