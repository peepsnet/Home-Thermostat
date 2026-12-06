# PlatformIO post-script: after the app image is built, put release files in dist/:
#   HomeThermostat-thermostat-v<ver>-full.bin  bootloader + partitions + boot_app0 + app, flash at 0x0 (first install)
#   HomeThermostat-thermostat-v<ver>-ota.bin   app only (web UI firmware update)
# Flashing the app-only image at 0x0 leaves the board in a boot loop, so never do that.
#
# The pioarduino platform already merges a firmware.factory.bin with exactly the flash mode/frequency/size that
# `pio run -t upload` uses, so the full image is a copy of that rather than a second esptool call.
Import("env")  # noqa: F821
import os
import shutil


def make_release_files(source, target, env):
    build = env.subst("$BUILD_DIR")
    root = env["PROJECT_DIR"]
    version = open(os.path.join(root, "VERSION")).read().strip()
    variant = "thermostat"  # one firmware for every board (src/board.h)
    base = "HomeThermostat-%s-v%s" % (variant, version)
    dist = os.path.join(root, "dist")
    os.makedirs(dist, exist_ok=True)
    factory = os.path.join(build, "firmware.factory.bin")
    if not os.path.isfile(factory):
        raise SystemExit("firmware.factory.bin was not created; cannot make the -full.bin release file")
    shutil.copyfile(os.path.join(build, "firmware.bin"), os.path.join(dist, base + "-ota.bin"))
    shutil.copyfile(factory, os.path.join(dist, base + "-full.bin"))
    print("Release files:", base + "-full.bin,", base + "-ota.bin")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", make_release_files)  # noqa: F821
