# Changelog

## 0.1.2 (unreleased)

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
