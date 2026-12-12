# Home Thermostat

ESP32-S3 Matter thermostat. Version: see [VERSION](VERSION) · [Web flasher](https://peepsnet.github.io/Home-Thermostat/) · [Releases](https://github.com/peepsnet/Home-Thermostat/releases)

PlatformIO firmware that turns an ESP32-S3 dev board into a 24 VAC wall
thermostat: reads a DS18B20 temperature sensor, drives relays for **Y** (cool),
**G** (fan) and optionally **W** (heat), and shows up as a **Matter thermostat**
over Wi-Fi so Apple Home, Google Home, Alexa or Home Assistant can control it.

Wiring, parts list and safety notes: [docs/WIRING.md](docs/WIRING.md), with a [wiring diagram](docs/wiring-diagram.svg). Update the diagram in the same PR whenever pins or hardware change.

## Layout

```
platformio.ini              build environments
src/config.h                pins and relay polarity (build time)
src/settings.*              user settings (web UI / touchscreen), stored in NVS
src/main.cpp                relays, Matter glue, serial console, app:: API
src/net.*                   Wi-Fi manager, setup hotspot, NTP
src/web.*, src/web_ui.h     web UI + JSON API + OTA upload
src/mqtt.*                  optional MQTT with Home Assistant discovery
src/backlight.*             screen brightness schedule / light sensor
src/sensor.*                non-blocking DS18B20 reader
lib/ThermoCore/             control logic (no Arduino code; unit tested)
site/                       web flasher page (GitHub Pages)
```

## First setup

1. Flash it with the web flasher (below).
2. On first boot with no saved Wi-Fi, the thermostat opens a hotspot named
   **Thermostat-XXXX** (password `thermostat`). Join it from a phone; the
   setup page opens (or browse to `http://192.168.4.1`).
3. Under **Settings > Wi-Fi**, scan, pick your network and save. It joins your
   network and the hotspot turns off. Find its new address in your router,
   on the serial console (`ip`) (thermostat.local is not offered while Matter runs its own mDNS).
4. On **Settings → Access**, set a web page password.

Up to 5 networks can be saved; they are tried in order, and the hotspot comes
back if none can be reached.

## Web UI

Home (mode, fan, setpoints), Settings (Wi-Fi saved networks and scan, equipment,
comfort gap, protection timers, brightness, clock with manual set, MQTT, device name and access) and System
(version, Matter pairing, firmware update, backup/restore, restart). The JSON
API behind it is in `src/web.cpp` (`/api/state`, `/api/control`,
`/api/settings`, `/api/wifi`, `/api/update`, ...).

## Schedules, away and hold

Settings → Schedule: four periods (wake, leave, return, sleep) for weekdays and
for weekends, each with heat and cool setpoints. Changing a setpoint by hand
holds it until the next period; **Hold** keeps it until you choose **Follow
schedule**. **Away** switches to the away setpoints until you come back. The
schedule runs on the thermostat itself; it only needs Wi-Fi once to set the
clock.

## Alerts and history

* **Freeze protection**: with heat installed, it heats below 45 °F (adjustable)
  in any mode, even Off.
* **Long-run alert**: warns (without shutting down) when one cooling or heating
  call runs over 2 hours without reaching the setpoint.
* **Filter reminder**: counts fan hours; reminds you after 300 h (adjustable).
* **History** tab: last 24 h of temperature and setpoints, and cooling, heating
  and fan time per day for the last 14 days.

## Humidity (optional)

Wire an SHT31 to I2C (SDA GPIO 8, SCL GPIO 9, 3V3, GND). Humidity shows on the
web page, in Matter (as a humidity sensor) and MQTT. Settings → Temperature
sensor can also use the SHT31 instead of the DS18B20.

## Updates

* **System → Check for update** looks up the newest GitHub release and installs
  the matching `-ota.bin` with one click (also checked once a day). As in the
  SC01 Plus project, the HTTPS certificate is not verified.
* Or upload an `-ota.bin` file on the same page.
* The web flasher asks for your Wi-Fi network right after flashing (Improv).

## Home Assistant

* **Matter** (Matter build): add the thermostat in HA's Matter integration (or
  Apple/Google Home) with the pairing code on the System tab.
* **MQTT** (both builds, optional): enable it on Settings → Home Assistant. The
  thermostat publishes HA discovery for a climate entity (off/cool/heat/auto/
  fan-only, fan auto/on, heat and cool setpoints, current action) and a
  sensor-fault binary sensor.

## Install with the web flasher

Open <https://peepsnet.github.io/Home-Thermostat/> in Chrome or Edge, plug the
board in over USB and click Install. No toolchain needed.

## Versioning and releases

The version lives in the [VERSION](VERSION) file (semantic versioning,
starting at 0.0.1). `scripts/version.py` stamps it and the git commit into the
firmware; it shows in the web UI (System tab), the serial `version` command,
and the web flasher.

To check a branch: **Actions → build → Run workflow**, pick the branch, leave
*Publish a release* on `none`. It runs the tests and compiles the firmware.

To release: run **build** on `main` and pick `patch`, `minor` or `major` for
*Publish a release*. It bumps VERSION, runs the tests and builds, then calls
`release.yml`, which commits and tags `vX.Y.Z` and publishes a GitHub release
with the `-full.bin` (first install) and `-ota.bin` (web UI update) files, and
finally starts the **pages** workflow to update the web flasher.

**release** can also be run on its own (on `main`). It publishes the firmware
from the latest successful **build** run on main (or a run id you give) without
rebuilding, and stops if that build isn't main's current commit or its version
is already released. Use it to retry a release whose publish step failed.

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
   pio run -e esp32s3 -t upload
   pio device monitor
   ```
   The same firmware runs on the PanelLan 2.8" touchscreen and a plain DevKitC-1; the board is detected at boot.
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

Also: `ip`, `fan auto|on`, `wifi <ssid> <password>` (adds a network).

```
status              current state
mode cool           off | cool | heat | auto | fan
cool 76             cooling setpoint in °F (or "cool 24.5c")
heat 68             heating setpoint
pair                Matter pairing status and code
reboot              restart the thermostat
```

Temperatures are always whole or half degrees (68, 68.5 °F; 20, 20.5 °C) in
the chosen display unit. Anything else typed in the web page, the console,
MQTT or Matter is rounded to the nearest half degree.

### Test mode

For bench testing without waiting for the room to change temperature:

```
test on [minutes]   start test mode, 1-30 min (default 30)
test temp 80        fake the room temperature (°F, or "test temp 26.5c")
test temp off       back to the real sensor, still in test mode
test lockout        skip the 5-minute compressor rest once (test mode only)
test status         time left and fake temperature
test off            end test mode
```

Test mode is never saved: a restart ends it, and it ends by itself after 30
minutes at most (running `test on` again restarts the clock, still capped at
30 minutes). While it is on the touchscreen shows "TEST m:ss" and the web page
a banner.

## Status

* The control logic has 22 host unit tests (hysteresis, lockouts, fan overrun,
  sensor faults, Y/W interlock, millis() wrap).
* One firmware (`esp32s3`: Matter + web page + touchscreen GUI) for both
  boards; tested on the PanelLan 2.8" touchscreen (2026-12-06).
* On Windows, build from PowerShell or cmd, not Git Bash: the pioarduino
  installer refuses MSys/Mingw shells.
* Configured for: single-stage A/C, electric heat (W), C wire.
* Not supported: heat pumps (O/B reversing valve), two-stage equipment,
  humidity, schedules (use your Matter app's automations).
* A sensor fault turns heat off too. In a cold climate, put the sensor on a
  short, solid cable and watch for the magenta fault LED.
