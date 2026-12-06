# Carrier PCB (KiCad)

A 100 x 78 mm two-layer board that holds everything on the 24 VAC side of the
thermostat. The touchscreen board is **not** on the PCB; it connects through the 8-pin
header J2.

Open `kicad/thermostat.kicad_pro` in KiCad 7 or newer (written with 7.0, KiCad 10 upgrades it on open).

![Board preview](pcb-preview.png)

## What is on the board

| Block | Parts |
|---|---|
| Field terminals J1 | R, C, Y, G, W (5-pos 5.08 mm screw terminal) |
| Input protection | F1 1.5 A resettable fuse on R, D1 SMBJ33CA bidirectional TVS across R-C |
| Rectifier | D2-D5 (S1M), full bridge across R-C, C1 100 uF 63 V |
| 5 V buck | U1 LM2576HVS-5.0 (60 V rated), L1 100 uH, D6 SS36, C2 330 uF |
| MCU feed | D7 SS14 isolates the buck from USB back-feed; LED1 shows 5 V |
| 3.3 V | U2 AP2112K-3.3 LDO, C4 1 uF in, C5 10 uF out |
| Relays | K1 Y, K2 G, K3 W. Omron G5Q-1A4 DC5, NO contacts. Q1-Q3 2N7002 drivers, R1-R3 10 k pull-downs, D8-D10 flyback |
| Sensors | J3 DS18B20 (GND, DQ, VDD) with R5 4.7 k pull-up, J4 SHT31 (GND, 3V3, SDA, SCL) with R6/R7 pull-ups |

## Relay part number (read this before ordering)

Buy **Omron G5Q-1A4 DC5** ([Digi-Key](https://www.digikey.com/en/products/detail/omron-electronics-inc-emc-div/G5Q-1A4-DC5/1815721)).
In Omron's naming "DC5" is the **coil**: 5 VDC, 40 mA, 125 ohm. The relay's
contacts are separate and switch AC or DC. Per the datasheet (SPST-NO, resistive
load): 10 A at 125 VAC, 3 A at 250 VAC, 5 A at 30 VDC, so a 24 VAC contactor or
heat-strip sequencer is well within rating. The datasheet gives no explicit
24 VAC figure, but 24 V is below every listed AC rating.
**Do not buy a DC24 (24 VDC coil) version**, e.g. G5Q-1A4 DC24: its coil needs
24 V and will not pull in from this board's 5 V rail. Only the DC5 type works.
(The G5Q-1A4-EU DC5 variant is also fine.)

## J2: plugs into the touchscreen board's EXT IOs header

J2 is an 8-pin 2.54 mm header in the same order as the PanelLan ZX2D80CE02S
board's 8-pin **EXT IOs** header. Use a straight 8-wire ribbon or jumper set.
Check pin 1 against the silkscreen on your board before powering up.

| J2 pin | Signal | GPIO on the touchscreen board |
|---|---|---|
| 1 | +5V out (through D7, about 4.7 V) | |
| 2 | GND | |
| 3 | ONEWIRE (DS18B20 data) | IO10 |
| 4 | RLY_Y | IO11 |
| 5 | RLY_G | IO12 |
| 6 | RLY_W | IO13 |
| 7 | SDA (SHT31) | IO14 |
| 8 | SCL (SHT31) | IO21 |

The EXT IOs header has no 3.3 V pin, so U2 (AP2112K-3.3 LDO, fed from the 5 V
rail) makes the 3.3 V for the DS18B20, SHT31 and the 4.7 k pull-ups.

There are three relays (Y, G, W). The firmware no longer uses O/B, so the spare
fourth relay and its terminal were removed in rev B. The board has not been
ordered yet, so a respin to add one back is cheap if you ever want a heat pump.

**Firmware setting:** the relay drivers are active-high (a 10 k pull-down holds
them off while the GPIO floats at reset). Set **Settings > Equipment > Relay type** to "Transistor driver / carrier PCB" on the web page (or build with `-DRELAY_ACTIVE_LOW=0` to make it the default).

## Notes and limits

* The buck is not isolated. That is normal for a thermostat: C is just the
  transformer's return. Do not connect C or R to anything else.
* Power the touchscreen board from J2 pin 1. USB can stay connected for flashing; D7
  stops USB power flowing back into the buck.
* Pick L1 and the resettable fuse from the BOM suggestions, but check the
  datasheet ratings (inductor saturation current, PTC voltage rating) before ordering.
* Relay contacts only switch R to Y/G/W/O. The HVAC board's own fuse still
  protects the 24 V transformer.
* The board was routed with an autorouter. Review it in KiCad before ordering.
  Run DRC (Inspect > Design Rules Checker) and check the clearances.

## Regenerating

`kicad/tools/design.py` is the single source for parts, nets and placement.
`kicad/build.sh place` rewrites the schematic, BOM and an unrouted board.
`kicad/build.sh route freerouting.jar` also autoroutes (needs KiCad 7's
`python3-pcbnew`, `kiutils`, Java and `xvfb`). If you edit the board by hand in
KiCad, do not re-run the generator, or your changes are overwritten.
`kicad/bom.csv` is the parts list.
