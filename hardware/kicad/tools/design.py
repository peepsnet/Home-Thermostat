"""Single source of truth for the thermostat carrier board.

Both gen_sch.py (schematic) and gen_pcb.py (board) read this file, so the
netlist cannot drift between them. Edit here, then re-run tools/build.sh.

Pin maps are symbol pin number -> net name. Footprint pad numbers match the
KiCad library symbol/footprint pairs listed below.
"""

PROJECT = "thermostat"

# Net names. "GND", "+5V", "+3V3" become power symbols in the schematic.
POWER_NETS = ("GND", "+5V", "+3V3")

R0603 = "Resistor_SMD:R_0603_1608Metric"
C0603 = "Capacitor_SMD:C_0603_1608Metric"


def comp(ref, sym, value, fp, pins, sch, pcb, mpn="", note="", nc=()):
    return dict(ref=ref, sym=sym, value=value, fp=fp, pins=pins,
                sch=sch, pcb=pcb, mpn=mpn, note=note, nc=nc)


C = []

# ---- 24 VAC input, protection, rectifier --------------------------------
C.append(comp("J1", "Connector:Screw_Terminal_01x05", "HVAC R C Y G W",
              "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-5-5.08_1x05_P5.08mm_Horizontal",
              {"1": "R_IN", "2": "C", "3": "Y_OUT", "4": "G_OUT", "5": "W_OUT"},
              sch=(40, 60), pcb=(30, 69, 0),
              mpn="Phoenix MKDS 1,5/5-5,08 (or any 5.08 mm 5-pos)"))
C.append(comp("F1", "Device:Polyfuse", "1.5A hold 33V", "Fuse:Fuse_1812_4532Metric",
              {"1": "R_IN", "2": "R_F"}, sch=(40, 110), pcb=(10, 9, 90),
              mpn="Littelfuse 1812L150/33DR"))
C.append(comp("D1", "Device:D_TVS", "SMBJ33CA", "Diode_SMD:D_SMB",
              {"1": "R_F", "2": "C"}, sch=(80, 110), pcb=(10, 19, 90),
              mpn="SMBJ33CA bidirectional TVS"))
# Discrete bridge (unambiguous pinout). VBUS = rectified DC+, GND = DC-.
C.append(comp("D2", "Device:D", "S1M", "Diode_SMD:D_SMA",
              {"1": "VBUS", "2": "R_F"}, sch=(130, 100), pcb=(20, 9, 0),
              mpn="S1M (1A 1000V) or M7"))
C.append(comp("D3", "Device:D", "S1M", "Diode_SMD:D_SMA",
              {"1": "VBUS", "2": "C"}, sch=(130, 115), pcb=(20, 14, 0),
              mpn="S1M (1A 1000V) or M7"))
C.append(comp("D4", "Device:D", "S1M", "Diode_SMD:D_SMA",
              {"1": "R_F", "2": "GND"}, sch=(130, 130), pcb=(20, 19, 0),
              mpn="S1M (1A 1000V) or M7"))
C.append(comp("D5", "Device:D", "S1M", "Diode_SMD:D_SMA",
              {"1": "C", "2": "GND"}, sch=(130, 145), pcb=(20, 24, 0),
              mpn="S1M (1A 1000V) or M7"))

# ---- 5 V buck -------------------------------------------------------------
C.append(comp("C1", "Device:C_Polarized", "100uF 63V", "Capacitor_THT:CP_Radial_D8.0mm_P3.50mm",
              {"1": "VBUS", "2": "GND"}, sch=(190, 110), pcb=(31, 9, 0),
              mpn="Panasonic EEU-FR1J101 (100uF 63V, low ESR)"))
C.append(comp("U1", "Regulator_Switching:LM2576HVS-5", "LM2576HVS-5.0",
              "Package_TO_SOT_SMD:TO-263-5_TabPin3",
              {"1": "VBUS", "2": "SW", "3": "GND", "4": "+5V", "5": "GND"},
              sch=(250, 110), pcb=(48, 17, 0), mpn="TI LM2576HVSX-5.0/NOPB"))
C.append(comp("L1", "Device:L", "100uH 1.5A+", "Inductor_THT:L_Radial_D10.0mm_P5.00mm_Fastron_07P",
              {"1": "SW", "2": "+5V"}, sch=(310, 110), pcb=(62, 8, 0),
              mpn="100uH radial, Isat >= 1.5A, 5mm pitch, ~10mm dia (verify rating on the datasheet you pick)"))
C.append(comp("D6", "Device:D_Schottky", "SS36", "Diode_SMD:D_SMC",
              {"1": "SW", "2": "GND"}, sch=(310, 140), pcb=(70, 20, 90),
              mpn="SS36 (3A 60V Schottky)"))
C.append(comp("C2", "Device:C_Polarized", "330uF 16V", "Capacitor_THT:CP_Radial_D8.0mm_P3.50mm",
              {"1": "+5V", "2": "GND"}, sch=(370, 110), pcb=(80, 20, 0),
              mpn="Panasonic EEU-FR1C331 (330uF 16V, low ESR)"))
C.append(comp("C3", "Device:C", "100nF", C0603, {"1": "+5V", "2": "GND"},
              sch=(410, 110), pcb=(88, 13, 0), mpn="100nF X7R 50V"))
C.append(comp("D7", "Device:D_Schottky", "SS14", "Diode_SMD:D_SMA",
              {"1": "+5V_MCU", "2": "+5V"}, sch=(370, 140), pcb=(80, 9, 0),
              mpn="SS14 (blocks USB back-feed into the buck)"))
C.append(comp("LED1", "Device:LED", "green", "LED_SMD:LED_0603_1608Metric",
              {"1": "GND", "2": "LEDA"}, sch=(410, 140), pcb=(77, 30, 0),
              mpn="0603 green LED"))
C.append(comp("R8", "Device:R", "1k", R0603, {"1": "LEDA", "2": "+5V"},
              sch=(440, 140), pcb=(83, 30, 0)))

# ---- relays ----------------------------------------------------------------
RELAYS = [("K1", "Q1", "D8", "R1", "Y", "RLY_Y", "Y_OUT"),
          ("K2", "Q2", "D9", "R2", "G", "RLY_G", "G_OUT"),
          ("K3", "Q3", "D10", "R3", "W", "RLY_W", "W_OUT")]
for i, (k, q, d, r, lab, sig, out) in enumerate(RELAYS):
    x = 6 + 22 * i
    sx = 40 + 90 * i
    C.append(comp(k, "Relay:G5Q-1A", "G5Q-1A4 DC5", "Relay_THT:Relay_SPST_Omron-G5Q-1A",
                  {"1": "COIL%d" % (i + 1), "5": "+5V", "2": "R_F", "3": out},
                  sch=(sx, 200), pcb=(x, 42, 0), mpn="Omron G5Q-1A4 DC5"))
    C.append(comp(q, "Transistor_FET:2N7002", "2N7002", "Package_TO_SOT_SMD:SOT-23",
                  {"1": sig, "2": "GND", "3": "COIL%d" % (i + 1)},
                  sch=(sx, 250), pcb=(x + 3, 52, 0), mpn="2N7002 (SOT-23)"))
    C.append(comp(d, "Diode:1N4148W", "1N4148W", "Diode_SMD:D_SOD-123",
                  {"1": "+5V", "2": "COIL%d" % (i + 1)},
                  sch=(sx + 40, 230), pcb=(x + 11, 52, 90), mpn="1N4148W"))
    C.append(comp(r, "Device:R", "10k", R0603, {"1": sig, "2": "GND"},
                  sch=(sx + 40, 260), pcb=(x + 8, 57, 0)))

# ---- 3.3 V rail (the touchscreen board's EXT IOs header has no 3V3 pin) -----
C.append(comp("U2", "Regulator_Linear:AP2112K-3.3", "AP2112K-3.3", "Package_TO_SOT_SMD:SOT-23-5",
              {"1": "+5V", "2": "GND", "3": "+5V", "5": "+3V3"}, nc=("4",),
              sch=(450, 200), pcb=(82, 40, 0), mpn="Diodes Inc AP2112K-3.3TRG1 (600 mA LDO)"))
C.append(comp("C4", "Device:C", "1uF", C0603, {"1": "+5V", "2": "GND"},
              sch=(490, 200), pcb=(77.5, 40, 90), mpn="1uF X7R 10V+"))
C.append(comp("C5", "Device:C", "10uF", "Capacitor_SMD:C_0805_2012Metric", {"1": "+3V3", "2": "GND"},
              sch=(520, 200), pcb=(87, 40, 90), mpn="10uF X5R 10V+"))

# ---- connectors / sensors --------------------------------------------------
# J2 mates with the 8-pin EXT IOs header on the PanelLan ZX2D80CE02S board
# (order as listed in that board's docs: +5V, GND, IO10, IO11, IO12, IO13, IO14, IO21).
C.append(comp("J2", "Connector_Generic:Conn_01x08", "EXT IOs (touchscreen board)",
              "Connector_PinHeader_2.54mm:PinHeader_1x08_P2.54mm_Vertical",
              {"1": "+5V_MCU", "2": "GND", "3": "ONEWIRE", "4": "RLY_Y", "5": "RLY_G",
               "6": "RLY_W", "7": "SDA", "8": "SCL"},
              sch=(40, 330), pcb=(94, 11, 0)))
C.append(comp("J3", "Connector_Generic:Conn_01x03", "DS18B20 GND/DQ/VDD",
              "Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Vertical",
              {"1": "GND", "2": "ONEWIRE", "3": "+3V3"}, sch=(130, 330), pcb=(94, 40, 0)))
C.append(comp("J4", "Connector_Generic:Conn_01x04", "SHT31 GND/3V3/SDA/SCL",
              "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical",
              {"1": "GND", "2": "+3V3", "3": "SDA", "4": "SCL"}, sch=(210, 330), pcb=(94, 54, 0)))
C.append(comp("R5", "Device:R", "4.7k", R0603, {"1": "ONEWIRE", "2": "+3V3"},
              sch=(300, 330), pcb=(89, 44, 90)))
C.append(comp("R6", "Device:R", "4.7k", R0603, {"1": "SDA", "2": "+3V3"},
              sch=(340, 330), pcb=(89, 58, 90)))
C.append(comp("R7", "Device:R", "4.7k", R0603, {"1": "SCL", "2": "+3V3"},
              sch=(380, 330), pcb=(85.5, 58, 90)))

for n, (x, y) in enumerate([(3.5, 3.5), (96.5, 3.5), (3.5, 74.5), (96.5, 74.5)], 1):
    C.append(comp("H%d" % n, "Mechanical:MountingHole", "M3",
                  "MountingHole:MountingHole_3.2mm_M3", {}, sch=(440, 330 + 20 * n),
                  pcb=(x, y, 0)))

BOARD = (100.0, 78.0)  # mm, origin top-left

# PCB net widths (mm). Everything else uses the default.
WIDTHS = {"R_IN": 0.8, "R_F": 0.8, "C": 0.8, "VBUS": 0.6, "SW": 0.8,
          "+5V": 0.8, "+5V_MCU": 0.6, "GND": 0.6,
          "Y_OUT": 0.8, "G_OUT": 0.8, "W_OUT": 0.8,           "COIL1": 0.4, "COIL2": 0.4, "COIL3": 0.4}
