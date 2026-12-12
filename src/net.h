// Wi-Fi manager: tries saved networks in order, falls back to a setup
// hotspot ("Thermostat-XXXX") with a captive portal, keeps retrying, and
// sets the clock from NTP. Never blocks loop() for more than a few ms.
#pragma once

#include <Arduino.h>

#include "settings.h"

namespace net {

// Call before Matter.begin(): initialises Wi-Fi in STA mode, no hotspot.
void prepare();
// Hold: do not connect or start the hotspot (Matter owns Wi-Fi while pairing).
void hold(bool on);
void begin(const AppConfig& cfg);
void loop(uint32_t nowMs);

// Saved networks or hostname changed: start over with the new list.
void reconfigure(const AppConfig& cfg);

// When Matter owns the Wi-Fi connection (commissioned, no saved networks),
// the manager only watches and never starts the hotspot.
void setExternallyManaged(bool on);

bool connected();
bool apActive();
int apClients();  // stations joined to the setup hotspot
bool apExpiredNow();     // the hotspot timed out (restartAp() or a reboot brings it back)
bool wifiSwitchedOff();  // Wi-Fi is off in Settings > Security
void restartAp();
String apSsid();
String ip();
String ssid();
int rssi();
bool timeValid();

// Set the clock by hand (local time in the configured zone). NTP still
// overrides it on its next sync. Returns false for an out-of-range date.
bool setManualTime(int year, int month, int day, int hour, int minute);

// Async scan for the web UI. Returns true when results are ready, filling
// `json` with [{ssid,rssi,secure}], else starts/continues a scan.
bool scanResults(String& json);

}  // namespace net
