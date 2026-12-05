#!/usr/bin/env python3
"""Write bom.csv (grouped by value/footprint) from design.py."""
import csv, sys
from collections import OrderedDict
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from design import C
g = OrderedDict()
for c in C:
    if c["ref"].startswith("H"):
        continue
    k = (c["value"], c["fp"].split(":")[1], c["mpn"])
    g.setdefault(k, []).append(c["ref"])
with open(sys.argv[1], "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Qty", "Refs", "Value", "Footprint", "Suggested part"])
    for (v, fp, mpn), refs in g.items():
        w.writerow([len(refs), " ".join(refs), v, fp, mpn])
print("bom", sum(len(r) for r in g.values()), "parts")
