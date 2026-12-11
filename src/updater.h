// "Check for update": looks up the latest GitHub release of this project and,
// when asked, downloads the matching -ota.bin and installs it.
//
// Like the SC01 Plus project, HTTPS certificates are not verified
// (setInsecure), so a hostile network could serve a bad image. Installing is
// always a manual click, and the image must still pass the ESP32 bootloader's
// own checksum checks.
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

namespace updater {

void loop(uint32_t nowMs, bool autoCheck, bool online);

void requestCheck();    // check soon (from the web UI)
void requestInstall();  // download + install the latest release (from the web UI)

void stateJson(JsonObject out);

// For the touchscreen.
bool available();      // a newer release with an update file for us exists
String latestVersion();
String statusText();
int stageNum();        // 0 idle, 1 checking, 2 downloading, 3 installing, 4 restarting, 5 failed
int percent();         // download progress 0-100
uint32_t bytesDone();
uint32_t bytesTotal();
uint32_t bytesPerSec();
String progressText(); // e.g. "Downloading 42%\n512 of 1200 kB, 80 kB/s, about 9s left"
bool isBusy();         // checking or installing

// Semantic version compare: <0 if a<b, 0 if equal, >0 if a>b.
int compareVersions(const String& a, const String& b);

}  // namespace updater
