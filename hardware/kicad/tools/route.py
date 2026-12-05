#!/usr/bin/env python3
"""Autoroute a placed board with freerouting, then add GND pours.

usage: /usr/bin/python3 route.py in.kicad_pcb out.kicad_pcb freerouting.jar
"""
import subprocess, sys, tempfile, os
import pcbnew
from pcbnew import FromMM as mm

src, dst, jar = sys.argv[1:4]
tmp = tempfile.mkdtemp()
dsn, ses = os.path.join(tmp, "b.dsn"), os.path.join(tmp, "b.ses")
b = pcbnew.LoadBoard(src)
if not pcbnew.ExportSpecctraDSN(b, dsn):
    raise SystemExit("DSN export failed")
# Put nets into their width classes (KiCad 7's python API doesn't assign them in the DSN).
import re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from design import WIDTHS  # noqa: E402
txt = open(dsn).read()
m = re.search(r'\(class kicad_default "" (.*?)\s*\n\s*\(circuit', txt, re.S)
default_nets = m.group(1)
# the net list ends before the first "(circuit"; nets may be quoted
names = re.findall(r'"[^"]*"|[^\s()]+', default_nets)
by_w = {}
rest = []
for n in names:
    key = n.strip('"')
    if key.lstrip('/') in WIDTHS and WIDTHS[key.lstrip('/')] != 0.3:
        by_w.setdefault(WIDTHS[key.lstrip('/')], []).append(n)
    else:
        rest.append(n)
txt = txt.replace(default_nets, " ".join(rest), 1)
for w, ns in by_w.items():
    txt = txt.replace("(class W%.1f\n" % w, "(class W%.1f %s\n" % (w, " ".join(ns)), 1)
open(dsn, "w").write(txt)
subprocess.run(["xvfb-run", "-a", "java", "-jar", jar, "-de", dsn, "-do", ses, "-mp", "40"], check=True,
               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=900)
ses_txt = open(ses).read()
net_sec = ses_txt[ses_txt.index("(network_out"):]
res = 100  # nm per SES unit ("um 10")
def pt(x, y):
    return pcbnew.VECTOR2I(int(x) * res, -int(y) * res)
layers = {"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu}
for nm in re.finditer(r'\(net (\S+)\s(.*?)(?=\n      \(net |\Z)', net_sec, re.S):
    netname = nm.group(1).strip('"')
    ni = b.FindNet(netname)
    for w in re.finditer(r'\(path (\S+) (\d+)\s+([-\d\s]+)\)', nm.group(2)):
        nums = [int(v) for v in w.group(3).split()]
        pts = list(zip(nums[0::2], nums[1::2]))
        for p, q in zip(pts, pts[1:]):
            tr = pcbnew.PCB_TRACK(b)
            tr.SetStart(pt(*p)); tr.SetEnd(pt(*q))
            tr.SetWidth(int(w.group(2)) * res)
            tr.SetLayer(layers[w.group(1)])
            tr.SetNet(ni)
            b.Add(tr)
    for v in re.finditer(r'\(via \S+ ([-\d]+) ([-\d]+)', nm.group(2)):
        via = pcbnew.PCB_VIA(b)
        via.SetPosition(pt(v.group(1), v.group(2)))
        via.SetWidth(mm(0.8)); via.SetDrill(mm(0.4))
        via.SetViaType(pcbnew.VIATYPE_THROUGH)
        via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
        via.SetNet(ni)
        b.Add(via)

gnd = b.FindNet("GND")
bb = b.GetBoardEdgesBoundingBox()
for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
    z = pcbnew.ZONE(b)
    z.SetLayer(layer)
    z.SetNet(gnd)
    z.SetMinThickness(mm(0.25))
    z.SetLocalClearance(mm(0.3))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
    ol = z.Outline()
    ol.NewOutline()
    inset = mm(0.5)
    for x, y in ((bb.GetLeft(), bb.GetTop()), (bb.GetRight(), bb.GetTop()),
                 (bb.GetRight(), bb.GetBottom()), (bb.GetLeft(), bb.GetBottom())):
        ol.Append(x + (inset if x == bb.GetLeft() else -inset), y + (inset if y == bb.GetTop() else -inset))
    b.Add(z)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
b.Save(dst)
tr = sum(1 for t in b.GetTracks() if t.GetClass() == "PCB_TRACK")
vi = sum(1 for t in b.GetTracks() if t.GetClass() == "PCB_VIA")
print("tracks", tr, "vias", vi)
