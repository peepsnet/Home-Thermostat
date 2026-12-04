#!/usr/bin/env python3
"""Write ESP Web Tools manifests and version.json for the web flasher.

Usage: make_manifest.py <version> <firmware dir> <out dir>
Finds HomeThermostat-<variant>-v<version>-full.bin in <firmware dir> and writes
<out dir>/manifest-<variant>.json for each, plus <out dir>/version.json.
"""
import datetime
import glob
import json
import os
import re
import sys

version, fw_dir, out_dir = sys.argv[1:4]
variants = []
for path in sorted(glob.glob(os.path.join(fw_dir, "*-full.bin"))):
    name = os.path.basename(path)
    m = re.match(r"HomeThermostat-(\w+)-v.*-full\.bin$", name)
    if not m:
        continue
    variant = m.group(1)
    variants.append(variant)
    manifest = {
        "name": "Home Thermostat (%s)" % variant,
        "version": version,
        "new_install_prompt_erase": True,
        "builds": [{"chipFamily": "ESP32-S3", "improv": True, "parts": [{"path": "firmware/" + name, "offset": 0}]}],
    }
    with open(os.path.join(out_dir, "manifest-%s.json" % variant), "w") as f:
        json.dump(manifest, f, indent=2)

if not variants:
    sys.exit("no HomeThermostat-*-full.bin files found in " + fw_dir)

with open(os.path.join(out_dir, "version.json"), "w") as f:
    json.dump({
        "version": version,
        "variants": variants,
        "built": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M UTC"),
    }, f, indent=2)
print("manifests:", ", ".join(variants))
