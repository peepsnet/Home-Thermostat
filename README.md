# Home Thermostat

ESP32-S3 Matter thermostat. Version: see [VERSION](VERSION) · [Web flasher](https://peepsnet.github.io/Home-Thermostat/) · [Releases](https://github.com/peepsnet/Home-Thermostat/releases)

PlatformIO firmware that turns an ESP32-S3 dev board into a 24 VAC wall
thermostat: reads a DS18B20 temperature sensor, drives relays for **Y** (cool),
**G** (fan) and optionally **W** (heat), and shows up as a **Matter thermostat**
over Wi-Fi so Apple Home, Google Home, Alexa or Home Assistant can control it.

Wiring, parts list and safety notes: [docs/WIRING.md](docs/WIRING.md).

## Layout

```
platformio.ini              build environments
src/config.h                pins, relay polarity, setpoints, timings  <- edit this
src/main.cpp                relays, Matter glue, serial console, LED, button
src/sensor.*                non-blocking DS18B20 reader
lib/ThermoCore/             control logic (no Arduino code; unit tested)
test/test_core/             unit tests for the control logic
```

## Install with the web flasher

Open <https://peepsnet.github.io/Home-Thermostat/> in Chrome or Edge, plug the
board in over USB and click Install. No toolchain needed.

## Versioning and releases

The version lives in the [VERSION](VERSION) file (semantic versioning,
starting at 0.0.1). `scripts/version.py` stamps it and the git commit into the
firmware; it shows in the web UI (System tab), the serial `version` command,
and the web flasher.

To release: **Actions → release → Run workflow** and pick `patch`, `minor` or
`major` (`none` releases the current VERSION as is, for the first 0.0.1). The
workflow bumps VERSION, runs the tests, builds both variants, commits and tags
`vX.Y.Z`, publishes a GitHub release with `-full.bin` (first install) and
`-ota.bin` (web UI update) files for each variant, and then runs the **pages**
workflow to update the web flasher.

One-time setup: in the repo's **Settings → Pages**, set **Source** to
**GitHub Actions**.

## Build and flash from source

1. Install VS Code + the PlatformIO extension (or `pip install platformio`).
2. Open this folder. The first build downloads the pioarduino ESP32 platform
   (Arduino-ESP32 core 3.3.9), which is needed for Matter.
3. Check `src/config.h` (relay polarity). It is set up for a single-stage A/C
   plus electric heat strips, with a C wire.
4. Build/upload:
   ```
   pio run -e esp32s3-matter -t upload
   pio device monitor
   ```
   For a first bench test without Matter: `-e esp32s3-standalone`.
5. Run the control-logic tests on your PC: `pio test -e native`.

If your board is a 16 MB "N16R8", uncomment the three lines in
`platformio.ini` under the board setting.

## Pairing with Matter

On first boot the serial monitor prints a manual pairing code and a QR-code
URL. In your Matter app choose "Add device" and enter the code. Commissioning
uses Bluetooth to hand the board your Wi-Fi credentials, so there is no Wi-Fi
password in the code. Hold the BOOT button 5 s to clear pairing.

The board uses Espressif's **test** pairing code and vendor ID. That is fine
for home use (apps will warn it is an "uncertified device"), but it is not a
product you could sell.

## Behaviour

| Feature | Default |
|---|---|
| Modes | off, cool, heat, auto, fan |
| Switching band | ±0.5 °C (±0.9 °F) around setpoint |
| Minimum compressor off time | 5 min, **including after every boot/power loss** |
| Minimum compressor run time | 3 min (overridden by mode off or a fault) |
| Fan with heat | blower (G) runs with every heat call, for electric strips |
| Fan overrun | 60 s after cooling or heat |
| Sensor fault | no good reading for 30 s, or outside -5…50 °C → all outputs off |
| Boot state | all relays off; last mode/setpoints restored from flash |
| Network loss | keeps controlling with the last settings |
| Hang | loop watchdog resets the chip, relays drop |

LED: blue = cooling, red = heating, cyan = fan, dim green = idle,
blinking magenta = sensor fault.

## Serial console (115200 baud)

```
status              current state
mode cool           off | cool | heat | auto | fan
cool 76             cooling setpoint in °F (or "cool 24.5c")
heat 68             heating setpoint
pair                Matter pairing status and code
```

## Status

* The control logic has 15 host unit tests (hysteresis, lockouts, fan overrun,
  sensor faults, Y/W interlock, millis() wrap).
* Both firmware builds compile cleanly with pioarduino 55.03.39 (2026-12-04):
  standalone uses 47% flash / 24% RAM, Matter uses 56% flash / 28% RAM.
  Not yet run on hardware.
* On Windows, build from PowerShell or cmd, not Git Bash: the pioarduino
  installer refuses MSys/Mingw shells.
* Configured for: single-stage A/C, electric heat (W), C wire.
* Not supported: heat pumps (O/B reversing valve), two-stage equipment,
  humidity, schedules (use your Matter app's automations).
* A sensor fault turns heat off too. In a cold climate, put the sensor on a
  short, solid cable and watch for the magenta fault LED.
