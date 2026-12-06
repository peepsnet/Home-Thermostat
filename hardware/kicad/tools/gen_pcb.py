#!/usr/bin/env python3
"""Place parts for thermostat.kicad_pcb from design.py using KiCad's pcbnew.

Run with the system python (python3-pcbnew): /usr/bin/python3 gen_pcb.py out.kicad_pcb
Routing is a separate step (route.sh: Specctra DSN -> freerouting -> SES).
"""
import sys
from pathlib import Path

import pcbnew
from pcbnew import FromMM as mm

sys.path.insert(0, str(Path(__file__).parent))
from design import C, BOARD, WIDTHS, POWER_NETS  # noqa: E402


def nn(n):
    return n if n in POWER_NETS else '/' + n


FPDIR = "/usr/share/kicad/footprints/"
OUT = sys.argv[1]
b = pcbnew.BOARD()
ds = b.GetDesignSettings()
ds.SetCopperLayerCount(2)
ds.m_TrackMinWidth = mm(0.2)
ds.m_MinClearance = mm(0.2)
ds.m_ViasMinSize = mm(0.6)
ds.m_ViasMinAnnulus = mm(0.15)
ds.m_MinThroughDrill = mm(0.3)
ds.m_CopperEdgeClearance = mm(0.3)

nets = {}


def net(name):
    if name not in nets:
        n = pcbnew.NETINFO_ITEM(b, name, len(nets) + 1)
        b.Add(n)
        nets[name] = n
    return nets[name]


# net classes by trace width
classes = {}
nsettings = ds.m_NetSettings
default = nsettings.m_DefaultNetClass
default.SetTrackWidth(mm(0.3))
default.SetClearance(mm(0.2))
default.SetViaDiameter(mm(0.8))
default.SetViaDrill(mm(0.4))
for w in sorted(set(WIDTHS.values())):
    nc = pcbnew.NETCLASS("W%.1f" % w)
    nc.SetTrackWidth(mm(w))
    nc.SetClearance(mm(0.25))
    nc.SetViaDiameter(mm(0.8))
    nc.SetViaDrill(mm(0.4))
    nsettings.m_NetClasses["W%.1f" % w] = nc
    classes[w] = nc

for c in C:
    lib, name = c["fp"].split(":")
    fp = pcbnew.FootprintLoad(FPDIR + lib + ".pretty", name)
    if fp is None:
        raise SystemExit("missing footprint " + c["fp"])
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    if c["mpn"]:
        try:
            fp.SetProperty("MPN", c["mpn"])
        except Exception:
            pass
    fp.SetReference(c["ref"])
    fp.SetValue(c["value"])
    x, y, rot = c["pcb"]
    fp.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    fp.SetOrientationDegrees(rot)
    for pad in fp.Pads():
        n = pad.GetNumber()
        if n in c["pins"]:
            pad.SetNet(net(nn(c["pins"][n])))
        elif n in c["nc"]:
            pad.SetNet(net("unconnected-(%s-NC-Pad%s)" % (c["ref"], n)))
        elif c["pins"]:
            raise SystemExit("unmapped pad %s.%s" % (c["ref"], n))
    # hide fab/ref clutter: keep reference on silkscreen, value off
    fp.Value().SetVisible(False)
    fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.9), mm(0.9)))
    fp.Reference().SetTextThickness(mm(0.15))
    b.Add(fp)


# board outline
W, H = BOARD
edge = pcbnew.Edge_Cuts
pts = [(0, 0), (W, 0), (W, H), (0, H)]
for i in range(4):
    s = pcbnew.PCB_SHAPE(b)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetLayer(edge)
    s.SetStart(pcbnew.VECTOR2I(mm(pts[i][0]), mm(pts[i][1])))
    s.SetEnd(pcbnew.VECTOR2I(mm(pts[(i + 1) % 4][0]), mm(pts[(i + 1) % 4][1])))
    s.SetWidth(mm(0.1))
    b.Add(s)


def silk(text, x, y, size=1.2, layer=pcbnew.F_SilkS):
    t = pcbnew.PCB_TEXT(b)
    t.SetText(text)
    t.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    t.SetLayer(layer)
    t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
    t.SetTextThickness(mm(0.18))
    b.Add(t)


# terminal block labels (pins 1..6 along x from x0)
j1 = [c for c in C if c["ref"] == "J1"][0]
for i, lab in enumerate(["R", "C", "Y", "G", "W"]):
    silk(lab, j1["pcb"][0] + 5.08 * i, j1["pcb"][1] + 6.6, 1.4)
for i, lab in enumerate(["Y", "G", "W", "O/B"]):
    pass
silk("THERMOSTAT CARRIER rev B", 68, 75.5, 1.0)
j2 = [c for c in C if c["ref"] == "J2"][0]
for i, lab in enumerate(["5V", "GND", "1W", "Y", "G", "W", "SDA", "SCL"]):
    s = pcbnew.PCB_TEXT(b)
    s.SetText(lab)
    s.SetPosition(pcbnew.VECTOR2I(mm(j2["pcb"][0] - 1.8), mm(j2["pcb"][1] + 2.54 * i)))
    s.SetLayer(pcbnew.F_SilkS)
    s.SetTextSize(pcbnew.VECTOR2I(mm(0.9), mm(0.9)))
    s.SetTextThickness(mm(0.15))
    s.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_RIGHT)
    b.Add(s)
silk("R IN 24VAC", 28, 62.2, 0.9)

b.Save(OUT)
print("placed", len(C), "parts, nets:", len(nets))
