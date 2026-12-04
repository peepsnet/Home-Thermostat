// Improv Wi-Fi serial provisioning (https://www.improv-wifi.com/serial/),
// used by ESP Web Tools so the Wi-Fi network can be chosen in the browser
// right after flashing. Shares the USB serial port with the text console:
// bytes that are not part of an Improv packet are handed back.
#pragma once

#include <Arduino.h>

namespace improv {

void begin();
// Feed one received byte. Appends any bytes that turned out not to be Improv
// to `console` so the text console still sees them.
void feed(uint8_t b, String& console);
void loop(uint32_t nowMs);  // finishes a pending "connect to Wi-Fi" request

}  // namespace improv
