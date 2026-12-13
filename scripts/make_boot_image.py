#!/usr/bin/env python3
"""Regenerate the boot screen images from a photo.

    python3 scripts/make_boot_image.py path/to/photo.jpg

Writes assets/boot_portrait.rgb565 (240x320) and assets/boot_landscape.rgb565
(320x240), raw little-endian RGB565, embedded in the firmware (see
platformio.ini, board_build.embed_files). The photo is cover-cropped to fit;
the landscape crop is taken at LANDSCAPE_FOCUS (0 = top, 1 = bottom of photo).
Needs Pillow and numpy. Also writes assets/boot_preview.png.
"""
import os, sys
import numpy as np
from PIL import Image, ImageOps

LANDSCAPE_FOCUS = 0.55
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")

def to565(img):
    a = np.asarray(img.convert("RGB"), dtype=np.float32)
    h, w, _ = a.shape
    # 4x4 ordered dither before truncating to 5/6/5 bits (hides banding in sky)
    b = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32) / 16 - 0.5
    d = np.tile(b, (h // 4 + 1, w // 4 + 1))[:h, :w, None]
    r = np.clip(a[..., 0] + d[..., 0] * 8, 0, 255) / 255 * 31
    g = np.clip(a[..., 1] + d[..., 0] * 4, 0, 255) / 255 * 63
    bl = np.clip(a[..., 2] + d[..., 0] * 8, 0, 255) / 255 * 31
    v = (np.rint(r).astype(np.uint16) << 11) | (np.rint(g).astype(np.uint16) << 5) | np.rint(bl).astype(np.uint16)
    return v.astype("<u2")

def preview(v):
    r = ((v >> 11) & 31) * 255 // 31; g = ((v >> 5) & 63) * 255 // 63; b = (v & 31) * 255 // 31
    return Image.fromarray(np.dstack([r, g, b]).astype(np.uint8))

img = ImageOps.exif_transpose(Image.open(sys.argv[1])).convert("RGB")
p = to565(ImageOps.fit(img, (240, 320), Image.LANCZOS, centering=(0.5, 0.5)))
l = to565(ImageOps.fit(img, (320, 240), Image.LANCZOS, centering=(0.5, LANDSCAPE_FOCUS)))
p.tofile(os.path.join(out, "boot_portrait.rgb565"))
l.tofile(os.path.join(out, "boot_landscape.rgb565"))
pi, li = preview(p), preview(l)
sheet = Image.new("RGB", (240 + 320 + 10, 320), "black")
sheet.paste(pi, (0, 0)); sheet.paste(li, (250, 0))
sheet.save(os.path.join(out, "boot_preview.png"))
print("ok")
