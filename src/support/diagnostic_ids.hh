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
constexpr const char* const kIdUnknownDirective = "E0010";
constexpr const char* const kIdUnbalancedEndif = "E0011";
constexpr const char* const kIdUnbalancedElse = "E0012";
constexpr const char* const kIdUnterminatedConditional = "E0013";
constexpr const char* const kIdMalformedInclude = "E0014";
constexpr const char* const kIdCannotOpenIncludeFile = "E0015";
constexpr const char* const kIdMacroLikeDefine = "E0016";
constexpr const char* const kIdStrayPound = "E0017";
constexpr const char* const kIdMaxIncludeDepth = "E0018";
constexpr const char* const kIdDuplicateElse = "E0019";
constexpr const char* const kIdMalformedDirective = "E0020";

}  // namespace cc

#endif  // CC_SUPPORT_DIAGNOSTIC_IDS_HH
