// Built-in web interface and JSON API on port 80: live status and control,
// Wi-Fi networks, all settings, OTA firmware upload, backup/restore.
#pragma once

#include <Arduino.h>

namespace web {

void begin();
void loop();

}  // namespace web
