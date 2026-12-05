"""Wrap docs/wiring-diagram.svg in a phone-friendly HTML page (docs/wiring-diagram.html)."""
import pathlib
d = pathlib.Path(__file__).resolve().parent.parent / "docs"
svg = (d / "wiring-diagram.svg").read_text()
html = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Thermostat wiring diagram</title>
<style>:root{{color-scheme:light dark}}body{{margin:0;background:Canvas}}
.s{{overflow-x:auto;-webkit-overflow-scrolling:touch}}svg{{display:block;min-width:640px;width:100%;max-width:900px;height:auto;margin:0 auto}}</style>
</head><body><div class="s">{svg}</div></body></html>
"""
(d / "wiring-diagram.html").write_text(html)
