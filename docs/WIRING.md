# Wiring, parts and safety

> **Before you touch the thermostat wires:** turn off power to the furnace/air
> handler at its service switch or breaker. Shorting R to C (or to Y/G/W
> through a wrong connection) can blow the 3-5 A fuse on the HVAC control board
> or damage the 24 VAC transformer.

## How a 24 VAC thermostat works

A conventional thermostat is just a set of switches. The HVAC control board
supplies 24 VAC on **R**. Connecting R to another terminal turns that function on:

| Terminal | Typical colour | Closes R to... | Function |
|---|---|---|---|
| R (Rc/Rh) | red | (source) | 24 VAC hot from the transformer |
| C | blue/black | (return) | 24 VAC common. Needed to power the ESP32 |
| Y (Y1) | yellow | R→Y | Compressor / outdoor condenser (cooling) |
| G | green | R→G | Indoor blower fan |
| W (W1) | white | R→W | Heat (furnace or heat strips) |
| O/B | orange/blue | R→O/B | Heat pump reversing valve (not supported yet) |

The firmware never connects anything to C, and never puts the ESP32's own
supply on any HVAC terminal. The relays act as **dry contacts**: one side of
each relay contact goes to R, the other to Y, G or W.

## Your system

Single-stage A/C (condenser on Y) and electric heat strips in the air handler
(W), with a C wire. That is the classic 5-wire setup: **R, C, Y, G, W**. The
firmware is configured for it in `src/config.h` (`HEAT_ENABLED = true`,
`FAN_WITH_HEAT = true`).

* Cooling call: R→Y and R→G.
* Heat call: R→W and R→G. Most electric air handlers start their own blower on
  W through a sequencer, but also calling G guarantees airflow over the strips,
  which is what Honeywell does in its "electric heat" setting.
* After either call the blower runs 60 s more.

Label each wire as you take it off the old thermostat's sub-base (R, C, Y, G,
W). If you find a wire on a terminal not in that list (O/B, W2, Y2, Aux, E),
stop and tell me before wiring, since this firmware doesn't drive those.

## Wiring diagram

![Wiring diagram](wiring-diagram.svg)

**Keep `docs/wiring-diagram.svg` in sync with this file, `src/config.h` and the pin flags in `platformio.ini`.** Whenever a pin, relay or part changes (for example when the touchscreen board arrives and its real pins replace the placeholders), update the SVG in the same PR, then run `python3 scripts/wiring_page.py` to refresh the HTML page.

## Block diagram

```
HVAC board R ──┬──► 24VAC→5V converter "AC in"
               ├──► relay K1 COM      K1 NO ──► HVAC board Y   (coil driven by GPIO4)
               ├──► relay K2 COM      K2 NO ──► HVAC board G   (coil driven by GPIO5)
               └──► relay K3 COM      K3 NO ──► HVAC board W   (GPIO6, electric heat)
HVAC board C ─────► 24VAC→5V converter "AC in" (other terminal)

Converter 5V+ ──► ESP32 5V/VIN pin and relay module VCC/JD-VCC
Converter 5V- ──► ESP32 GND and relay module GND
DS18B20: VDD ─ 3V3, GND ─ GND, DQ ─ GPIO15, 4.7 kΩ from DQ to 3V3
```

Use the relays' **NO** (normally open) contacts, never NC, so a dead or
unpowered controller leaves the HVAC off.

## Pin map (ESP32-S3-DevKitC-1)

| Function | GPIO | Notes |
|---|---|---|
| Relay Y (cool) | 4 | |
| Relay G (fan) | 5 | |
| Relay W (electric heat) | 6 | Energised together with G |
| Relay O/B | 7 | Reserved, driven off |
| DS18B20 data | 15 | 4.7 kΩ pull-up to 3V3 |
| Button | 0 | On-board BOOT. Hold 5 s to clear Matter pairing |
| Status LED | 48 | On-board RGB (38 on some board revisions) |

Avoided on purpose: strapping pins 0/3/45/46 for outputs, USB 19/20, and
26-37 (flash/PSRAM on N8R8 and N16R8 modules).

## Carrier PCB

`hardware/` holds a KiCad carrier board that replaces the off-the-shelf 5 V
converter and relay module in the bill of materials below: it has the
24 VAC-to-5 V buck, three G5Q relays and the DS18B20/SHT31 headers. See
`hardware/README.md`. With that board the relay drivers are active-high, so build
with `-DRELAY_ACTIVE_LOW=0`.

## Bill of materials

| Qty | Part | Notes |
|---|---|---|
| 1 | ESP32-S3 dev board (the one you bought) | Check flash size printed on the module (N8R2, N16R8...) and adjust `platformio.ini` |
| 1 | 24 VAC → 5 VDC converter, ≥ 500 mA, **isolated** | Wi-Fi peaks ~350 mA plus relays. Search "24VAC to 5V DC buck module" or a small 24 VAC→5 V isolated AC-DC module. A bridge rectifier + cap + 5 V buck works too, but is not isolated. |
| 1 | 3-4 channel relay module, 3.3 V-logic compatible, **optocoupled** | Or Omron G3MB/AQH-style SSRs rated for 24 **VAC** (DC-only SSRs will not switch AC). See below. |
| 1-2 | DS18B20 (TO-92 or waterproof probe) | One is enough; firmware uses the first found |
| 1 | 4.7 kΩ resistor | 1-Wire pull-up |
| 1 | Small enclosure + 5-terminal block (R, C, Y, G, W) | Mount the sensor away from the ESP32/regulator heat; they will read 1-3 °F high otherwise |
| - | 18 AWG thermostat wire, ferrules | |

### Relay module cautions

* **Logic level.** Many "5 V relay modules" want 5 V on IN and will not switch
  reliably from a 3.3 V GPIO, or will switch on when the GPIO floats. Pick a
  module that states 3.3 V trigger, or one with a separate JD-VCC jumper and an
  optocoupler. Set `RELAY_ACTIVE_LOW` in `src/config.h` to match.
* **Boot/flash behaviour.** During reset and flashing the GPIOs float. Check
  with a meter that your relays stay **off** while you press the board's RESET
  button and while you upload. Active-low opto modules usually do (their input
  is pulled up); for active-high drivers add a 10 kΩ pull-down from each IN to
  GND.
* **Isolation.** Keep the 24 VAC wiring on one side of the board and the ESP32
  on the other. The relay contacts are rated far above 24 VAC; the concern is
  stray wires touching the 3.3 V logic. Never tie ESP32 GND to HVAC C unless the
  5 V supply is designed for it (non-isolated supplies already do this, which is
  fine but means the ESP32 is referenced to C).
* **Coil power.** Feed relay coils from the 5 V rail, not 3V3. With a JD-VCC
  module, remove the jumper and supply JD-VCC from 5 V for real isolation.
* **C wire.** You have one, which is what powers the 5 V converter. Measure
  about 24-28 VAC between R and C before connecting the converter.

## First power-up checklist

1. Flash the board over USB **before** connecting it to the HVAC.
2. On the bench, with only USB power, open the serial monitor and confirm the
   temperature reading and that `mode cool` with the room above setpoint clicks
   relay Y on only after the 5-minute boot lockout.
3. Unplug USB, connect R/C to the 5 V converter, verify 5 V with a meter, then
   connect the board.
4. Connect Y, G and W. Restore HVAC power. Test `mode fan` first, then
   `mode cool` (wait out the 5-minute lockout), then `mode heat` with the
   heat setpoint above room temperature (`heat 80`) and check that warm air
   comes out within a minute or two.
5. Keep the old thermostat; it is the fastest way back if anything is off.

## PanelLan ZX2D80CE02S touchscreen (detected automatically)

The 2.8" PanelLan board (also sold as SC05_X / WT32S3-28S PRO) wires its
screen and touch internally. The thermostat connects to its 8-pin
**EXT IOs** header:

| EXT IOs pin | Connect to |
|---|---|
| +5V | 5 V supply in (from the 24 VAC to 5 V converter) |
| GND | Ground (relay module, sensors) |
| IO10 | TEMT6000 light sensor signal (S pin, ADC1) |
| IO11 | Relay Y (cooling) |
| IO12 | Relay G (fan) |
| IO13 | Relay W (heat) |
| IO14 | SHT3x SDA |
| IO21 | SHT3x SCL |

Notes:

- The header has no 3.3 V pin. The ESP32-S3 pins are not 5 V tolerant, so
  before connecting the SHT3x to 5 V, power it up and measure SDA and SCL
  to GND: they must idle at 3.3 V or less. If its pull-ups go to VIN and
  read about 5 V, the sensor needs a 3.3 V supply instead.
- The TEMT6000 output follows its supply voltage. On 5 V, put a 10 kOhm /
  20 kOhm divider between S and GND (middle point to IO10) so the pin never
  sees more than 3.3 V.
- GPIO 4/5/6 are taken by the on-board RS485 chip, so the relay pins
  differ from the plain DevKitC build.
- IO10 is the only header pin on ADC1 (ADC2 stops working while Wi-Fi is
  on), so it carries the TEMT6000 and there is no DS18B20 on this board.
  Room temperature always comes from the SHT3x. Tick "Use the light sensor
  instead" in Settings to dim the screen from the room light.
- GPIO 4/5/6 are taken by the on-board RS485 chip, so the relay pins
  differ from the plain DevKitC build.
- Set **Settings > Equipment > Relay type** on the web page before wiring
  the HVAC: "Relay module" for the usual active-low 5 V modules (default),
  "Transistor driver / carrier PCB" for the board in `hardware/`. Until
  it is set the relays stay off at boot either way.
