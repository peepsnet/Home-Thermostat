# Changelog

## 0.1.2 (unreleased)

- Web History: the 24 h graph tooltip is now a formatted table (time header, temperature, humidity, setpoints, and A/C / Heat / Fan badges).

- Web History: new Monthly usage calendar showing cool/heat/fan hours per day, a total per week and per month (total = cool + heat), with arrows to go back up to a year. Daily totals are now kept for 400 days instead of 14 (older saved history is carried over).

- Web History: the 24 h graph is taller, with clock-time gridlines, an optional humidity line (right axis) and hover/touch detail: a crosshair and tooltip show the time, temperature, humidity, setpoints and whether A/C, heat or fan was on.
- Web History: the 24 h graph now shows the swing as a light blue band around the cool setpoint and a light orange band around the heat setpoint.
- Fix: run-time history (daily totals, monthly total, filter hours and the 24 h
  graph) could be lost on an update. It was kept in the 20 KB NVS partition
  shared with Matter, which fills up, and a save that no longer fits was
  dropped silently. It now lives in a file on the flash filesystem
  (/stats.bin, written safely via a temp file), the old NVS copy is moved over
  once at boot, and the file format is tagged so later versions keep reading
  what earlier ones saved.
- New setting: screensaver brightness (1-100 %, default 8 %, the old fixed value). Web Display > Screen card and touch Display screen (tap to step through presets).
- History > Last 24 hours now survives restarts and OTA updates: the samples
  (including A/C, fan and heat state) are saved to flash every 30 minutes and
  before a planned restart, and restored at boot. Time the thermostat was off
  shows as a gap, and samples older than 24 h are dropped.

- History > Last 24 hours: separate labelled strips for A/C, heat and fan
  show when each was on (the fan strip no longer hides behind cooling).

- Fix the boot warning "Bus already started in Master Mode": the touch driver
  no longer calls Wire.begin() again after the board probe has started it.

- Boot screen: a photo (assets/boot_*.rgb565, 240x320 portrait and 320x240
  landscape, picked by the screen rotation) shows for about 2.5 s at power-up,
  drawn right after the relays are initialised. Swap it with
  `python3 scripts/make_boot_image.py photo.jpg`; remove it by deleting
  `-DBOOT_SPLASH` and `board_build.embed_files` in platformio.ini.

- Screensaver shows the local time above the temperature (12 h in °F, 24 h in °C,
  like the Home screen). It floats with the rest; blank until the clock is set.

- Auto-brightness: the light sensor reading is averaged over a few seconds, mapped
  through a gamma curve between a minimum and maximum brightness, held with a
  small hysteresis band and faded slowly so it doesn't flicker. New settings:
  maximum brightness and a sensitivity slider (web Screen card and touchscreen
  Display screen); the old "brightness above room light" offset is gone. With
  auto off, day/night brightness applies as before; the screensaver cap still wins.

- Fix Wi-Fi never connecting with Matter on (endless NO_AP_FOUND / "sta is connecting"):
  Matter's Wi-Fi manager and the thermostat's both tried to connect. The
  thermostat now owns the station unless Matter's commissioned Wi-Fi is the only
  connection. Logs free heap right after Matter starts.

- Settings > Security (web) and Settings > Wireless & security (touchscreen):
  individual switches for Wi-Fi, setup hotspot, Bluetooth, Matter, web page,
  MQTT, mDNS, update check, clock sync and serial setup, plus "Require web
  password". Serial `radios on` turns everything back on.
- The setup hotspot stops after 10 minutes without a client (restart it from
  Settings > Wi-Fi networks or by rebooting). The status icon is a router with
  a Wi-Fi signal while the hotspot is up.

- Fix crash after Matter starts (`esp_netif_create_default_wifi_ap` assert,
  "duplicate key"): Wi-Fi is now initialised in STA mode before Matter, as the
  Arduino Matter examples do, and the setup hotspot starts only after Matter.

## 0.1.1 (unreleased)

- Fix boot loop on the Matter build: start Matter before Wi-Fi, so the setup
  hotspot starting can no longer trigger `Failed to post event 49152` and abort().
- Fix `IO 4/5/6/7 is not set as GPIO` errors at boot: relay pins are now set
  to their off level and configured as outputs in the right order.
  (IO 7 is the reserved reversing-valve output, driven off; no hardware needed.)

## 0.0.1 (unreleased)

- Web UI, Wi-Fi manager with setup hotspot, settings, OTA upload, backup/restore.
- MQTT with Home Assistant discovery (optional), screen brightness schedule.
- Schedules with hold and away, freeze protection, long-run alert, filter
  reminder, run-time history, SHT31 humidity, check-for-update from GitHub,
  Improv Wi-Fi setup in the web flasher.

- First version: DS18B20 sensor, Y/G/W relays, hysteresis, 5 min compressor
  off / 3 min on lockouts, fan overrun, sensor-fault shutoff, Matter thermostat.
- Configured for single-stage A/C with electric heat.
- Version stamping, CI builds, GitHub releases and a web flasher.
