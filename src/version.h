// Version strings are injected at build time by scripts/version.py from the
// VERSION file at the repository root. Bump VERSION to release.
#pragma once

#ifndef FW_VERSION
#define FW_VERSION "0.0.0-dev"
#endif
#ifndef FW_COMMIT
#define FW_COMMIT "unknown"
#endif

// One firmware for every supported board (see board.h). Release files are
// HomeThermostat-thermostat-v<ver>-*.bin.
#define FW_VARIANT "thermostat"
