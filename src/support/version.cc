#include "support/version.hh"

// Fallbacks so the tree builds outside a git checkout (tarball builds).
#ifndef CC_VERSION_STRING
#define CC_VERSION_STRING "v0.0.0-unknown"
#endif
#ifndef CC_BUILD_STAMP
#define CC_BUILD_STAMP "unknown"
#endif
#ifndef CC_BUILD_HOST
#define CC_BUILD_HOST "unknown"
#endif

namespace cc {

const char* versionString() { return CC_VERSION_STRING; }
const char* buildStamp() { return CC_BUILD_STAMP; }
const char* buildHost() { return CC_BUILD_HOST; }

}  // namespace cc
