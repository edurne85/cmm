// Version and build information, stamped at build time.
#ifndef CC_SUPPORT_VERSION_HH
#define CC_SUPPORT_VERSION_HH

namespace cc {

// Git description of the built revision, e.g. "v0.0.0-14-gabc1234-dirty".
const char* versionString();

// UTC timestamp of the build, e.g. "2026-12-27T09:15:00Z".
const char* buildStamp();

// Host description, e.g. "Linux-x86_64".
const char* buildHost();

}  // namespace cc

#endif  // CC_SUPPORT_VERSION_HH
