#!/usr/bin/env python3
"""Generate thermostat.kicad_sch from design.py (KiCad 7+ file format).

Every pin gets a short wire stub that ends in a net label (or a power
symbol), so connectivity is explicit and the sheet stays readable without
hand-drawn wires.
"""
import re
import sys
import uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from design import C, PROJECT, POWER_NETS  # noqa: E402
from kiutils.symbol import SymbolLib  # noqa: E402

SYMDIR = Path("/usr/share/kicad/symbols")
OUT = Path(sys.argv[1] if len(sys.argv) > 1 else "thermostat.kicad_sch")
ROOT = str(uuid.UUID(int=0x7E57_0000_0000_4000_8000_000000000001))
_ctr = [0]


def uid():
    _ctr[0] += 1
    return str(uuid.UUID(int=0x7E57_0000_0000_4000_8000_000000000000 + _ctr[0] + 100))


def snap(v):
    return round(v / 2.54) * 2.54


def block(text, start):
    """Return the balanced (...) block that begins at index start."""
    depth, i = 0, start
    while True:
        ch = text[i]
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        elif ch == '"':
            i += 1
            while text[i] != '"':
                i += 2 if text[i] == "\\" else 1
        i += 1


_libcache = {}


def lib_text(lib):
    if lib not in _libcache:
        _libcache[lib] = (SYMDIR / (lib + ".kicad_sym")).read_text()
    return _libcache[lib]


def symbol_block(lib, name):
    t = lib_text(lib)
    m = re.search(r'\n  \(symbol "%s"' % re.escape(name), t)
    return block(t, m.start() + 3)


def flat_symbol(lib, name):
    """Embedded lib symbol text with `extends` flattened, named lib:name."""
    b = symbol_block(lib, name)
    m = re.search(r'\(extends "([^"]+)"\)', b)
    if m:
        parent = m.group(1)
        pb = symbol_block(lib, parent)
        # take parent's graphics/pins sub-symbols, child's properties
        child_props = re.findall(r'\n    \(property .*?\n    \)', b, re.S)
        pb_body = pb
        pb_body = pb_body.replace('(symbol "%s"' % parent, '(symbol "%s"' % name, 1)
        pb_body = re.sub(r'\(symbol "%s_(\d+_\d+)"' % re.escape(parent),
                         lambda mm: '(symbol "%s_%s"' % (name, mm.group(1)), pb_body)
        # simpler: strip all properties from parent then insert child's
        out, i = [], 0
        while True:
            j = pb_body.find('\n    (property', i)
            if j == -1:
                out.append(pb_body[i:])
                break
            out.append(pb_body[i:j])
            k = j + 5
            blk = block(pb_body, k)
            i = k + len(blk)
        pb_body = "".join(out)
        ins = pb_body.index('\n    (symbol "%s_' % name)
        pb_body = pb_body[:ins] + "".join(child_props) + pb_body[ins:]
        b = pb_body
    b = b.replace('(symbol "%s"' % name, '(symbol "%s:%s"' % (lib, name), 1)
    return b


def pins_of(lib, name):
    L = SymbolLib.from_file(str(SYMDIR / (lib + ".kicad_sym")))
    d = {s.entryName: s for s in L.symbols}
    s = d[name]
    if s.extends:
        s = d[s.extends]
    return {p.number: (p.position.X, p.position.Y, p.position.angle)
            for u in s.units for p in u.pins}


OUTV = {0: (-1, 0), 180: (1, 0), 90: (0, 1), 270: (0, -1)}


def esc(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')


def main():
    libsyms = {}
    body = []
    need = set()
    for c in C:
        lib, name = c["sym"].split(":")
        libsyms[c["sym"]] = flat_symbol(lib, name)
    # power symbols
    libsyms["power:GND"] = flat_symbol("power", "GND")
    libsyms["power:+5V"] = flat_symbol("power", "+5V")
    libsyms["power:+3V3"] = flat_symbol("power", "+3V3")
    libsyms["power:PWR_FLAG"] = flat_symbol("power", "PWR_FLAG")

    pwr_n = [0]
    flagged = set()

    def power_sym(net, x, y):
        pwr_n[0] += 1
        ref = "#PWR%02d" % pwr_n[0]
        body.append(
            '  (symbol (lib_id "power:%s") (at %.2f %.2f 0) (unit 1)\n'
            '    (in_bom yes) (on_board yes) (dnp no) (uuid %s)\n'
            '    (property "Reference" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            '    (property "Value" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27))))\n'
            '    (property "Footprint" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            '    (property "Datasheet" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            '    (pin "1" (uuid %s))\n'
            '    (instances (project "%s" (path "/%s" (reference "%s") (unit 1))))\n  )'
            % (net, x, y, uid(), ref, x, y + 2, net, x, y - 2, x, y, x, y, uid(), PROJECT, ROOT, ref))

    def wire(x1, y1, x2, y2):
        body.append('  (wire (pts (xy %.2f %.2f) (xy %.2f %.2f)) (stroke (width 0) (type default)) (uuid %s))'
                    % (x1, y1, x2, y2, uid()))

    def label(net, x, y, ang):
        j = "left bottom" if ang in (0, 90) else "right bottom"
        body.append('  (label "%s" (at %.2f %.2f %d) (effects (font (size 1.27 1.27)) (justify %s)) (uuid %s))'
                    % (esc(net), x, y, ang, j, uid()))

    for c in C:
        lib, name = c["sym"].split(":")
        cx, cy = snap(c["sch"][0]), snap(c["sch"][1])
        ref = c["ref"]
        props = (
            '    (property "Reference" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (justify left)))\n'
            '    (property "Value" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (justify left)))\n'
            '    (property "Footprint" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            '    (property "Datasheet" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            % (ref, cx + 3, cy - 6.35, esc(c["value"]), cx + 3, cy - 3.81, esc(c["fp"]), cx, cy, cx, cy))
        if c["mpn"]:
            props += '    (property "MPN" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n' % (
                esc(c["mpn"]), cx, cy)
        pin_uuids = "".join('    (pin "%s" (uuid %s))\n' % (p, uid()) for p in pins_of(lib, name))
        body.append(
            '  (symbol (lib_id "%s") (at %.2f %.2f 0) (unit 1)\n'
            '    (in_bom %s) (on_board yes) (dnp no) (uuid %s)\n%s%s'
            '    (instances (project "%s" (path "/%s" (reference "%s") (unit 1))))\n  )'
            % (c["sym"], cx, cy, "no" if ref.startswith("H") else "yes", uid(), props, pin_uuids, PROJECT, ROOT, ref))
        pins = pins_of(lib, name)
        for pn, net in c["pins"].items():
            px, py, ang = pins[pn]
            ex, ey = cx + px, cy - py
            ox, oy = OUTV[int(ang)]
            L = 5.08
            sx, sy = ex + ox * L, ey + oy * L
            wire(ex, ey, sx, sy)
            if net in POWER_NETS:
                # power symbol hangs off the stub end
                power_sym(net, sx, sy)
            else:
                lang = {(-1, 0): 180, (1, 0): 0, (0, 1): 270, (0, -1): 90}[(ox, oy)]
                label(net, sx, sy, lang)

    for c in C:
        lib, name = c["sym"].split(":")
        cx, cy = snap(c["sch"][0]), snap(c["sch"][1])
        for pn in c.get("nc", ()):
            px, py, ang = pins_of(lib, name)[pn]
            body.append('  (no_connect (at %.2f %.2f) (uuid %s))' % (cx + px, cy - py, uid()))

    # PWR_FLAGs on nets that are only driven through passive pins
    fl = {"VBUS": None, "GND": None, "+5V": None, "+3V3": None, "+5V_MCU": None, "R_F": None, "C": None}
    # GND/+5V/+3V3 flags use the power symbol net; others use label
    fx, fy = 20, 400
    for i, net in enumerate(["GND", "+5V", "VBUS", "+5V_MCU", "R_F", "C"]):
        x, y = snap(fx + i * 25), snap(fy)
        pwr_n[0] += 1
        ref = "#FLG%02d" % pwr_n[0]
        body.append(
            '  (symbol (lib_id "power:PWR_FLAG") (at %.2f %.2f 0) (unit 1)\n'
            '    (in_bom yes) (on_board yes) (dnp no) (uuid %s)\n'
            '    (property "Reference" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            '    (property "Value" "PWR_FLAG" (at %.2f %.2f 0) (effects (font (size 1.27 1.27))))\n'
            '    (property "Footprint" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            '    (property "Datasheet" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) hide))\n'
            '    (pin "1" (uuid %s))\n'
            '    (instances (project "%s" (path "/%s" (reference "%s") (unit 1))))\n  )'
            % (x, y, uid(), ref, x, y + 2, x, y - 3, x, y, x, y, uid(), PROJECT, ROOT, ref))
        if net in POWER_NETS:
            power_sym(net, x, y)
        else:
            label(net, x, y, 0)

    # section captions
    def text(s, x, y, size=2.5):
        body.append('  (text "%s" (at %.2f %.2f 0) (effects (font (size %.1f %.1f)) (justify left bottom)) (uuid %s))'
                    % (esc(s), x, y, size, size, uid()))

    text("Thermostat carrier board: 24 VAC in, 5 V buck, 3.3 V LDO, 3x relay, sensor headers", 20, 20, 4)
    text("Field wiring + input protection", 30, 45)
    text("Bridge rectifier (R-C to VBUS/GND)", 110, 90)
    text("LM2576HV 5 V buck", 180, 90)
    text("5 V rail, MCU feed (D7 blocks USB back-feed), power LED", 360, 90)
    text("Relays (dry contacts, NO) and low-side drivers; all outputs off when GPIO floats", 20, 180)
    text("MCU board header and sensors", 30, 310)

    sch = (
        '(kicad_sch (version 20230121) (generator thermostat_gen)\n\n'
        '  (uuid %s)\n\n  (paper "A1")\n\n'
        '  (title_block (title "Thermostat carrier board") (date "2026-12-05") (rev "A")\n'
        '    (comment 1 "24 VAC to 5 V, 3 relays, DS18B20 + SHT31 headers"))\n\n'
        '  (lib_symbols\n%s\n  )\n\n%s\n\n'
        '  (sheet_instances (path "/" (page "1")))\n)\n'
        % (ROOT, "\n".join(libsyms.values()), "\n".join(body)))
    OUT.write_text(sch)
    print("wrote", OUT, len(body), "items")


if __name__ == "__main__":
    main()
