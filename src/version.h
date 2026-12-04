// Version strings are injected at build time by scripts/version.py from the
// VERSION file at the repository root. Bump VERSION to release.
#pragma once

#ifndef FW_VERSION
#define FW_VERSION "0.0.0-dev"
#endif
#ifndef FW_COMMIT
#define FW_COMMIT "unknown"
#endif

#if USE_GUI
#define FW_VARIANT "touch28"  // Matter + touchscreen
#elif USE_MATTER
#define FW_VARIANT "matter"
#else
#define FW_VARIANT "standalone"
#endif
