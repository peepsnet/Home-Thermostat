# PlatformIO pre-build script: stamps the firmware with the version from the
# VERSION file (single source of truth) and the short git commit.
import os
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO)

root = env.subst("$PROJECT_DIR")  # noqa: F821
with open(os.path.join(root, "VERSION")) as f:
    version = f.read().strip()

try:
    commit = subprocess.check_output(
        ["git", "rev-parse", "--short", "HEAD"], cwd=root, stderr=subprocess.DEVNULL
    ).decode().strip()
except Exception:
    commit = "local"

env.Append(  # noqa: F821
    CPPDEFINES=[
        ("FW_VERSION", env.StringifyMacro(version)),  # noqa: F821
        ("FW_COMMIT", env.StringifyMacro(commit)),  # noqa: F821
    ]
)
print(f"Firmware version {version} ({commit})")
