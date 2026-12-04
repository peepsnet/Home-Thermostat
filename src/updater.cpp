#include "updater.h"

#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>

#include "app.h"
#include "version.h"

#ifndef GH_REPO
#define GH_REPO "peepsnet/Home-Thermostat"
#endif

namespace updater {
namespace {

enum class Want { Nothing, Check, Install };
Want want = Want::Nothing;
uint32_t lastCheck = 0;
bool checked = false;
String latest, assetUrl, status = "Not checked yet";
bool installing = false;

bool fetchLatest() {
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(8000);
  h.setUserAgent("Home-Thermostat/" FW_VERSION);
  if (!h.begin(c, "https://api.github.com/repos/" GH_REPO "/releases/latest")) {
    status = "Could not reach GitHub";
    return false;
  }
  h.addHeader("Accept", "application/vnd.github+json");
  feedLoopWDT();
  const int code = h.GET();
  feedLoopWDT();
  if (code != 200) {
    status = code == 404 ? "No releases published yet" : "GitHub answered " + String(code);
    h.end();
    return false;
  }
  JsonDocument filter;
  filter["tag_name"] = true;
  filter["assets"][0]["name"] = true;
  filter["assets"][0]["browser_download_url"] = true;
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, h.getStream(), DeserializationOption::Filter(filter));
  h.end();
  feedLoopWDT();
  if (err) {
    status = "Bad reply from GitHub";
    return false;
  }
  String tag = doc["tag_name"] | "";
  if (tag.startsWith("v")) tag.remove(0, 1);
  latest = tag;
  assetUrl = "";
  const String suffix = String("-") + FW_VARIANT + "-v" + tag + "-ota.bin";
  for (JsonObject a : doc["assets"].as<JsonArray>()) {
    const String n = a["name"] | "";
    if (n.endsWith(suffix)) assetUrl = a["browser_download_url"] | "";
  }
  checked = true;
  if (compareVersions(latest, FW_VERSION) > 0) {
    status = assetUrl.isEmpty() ? "Version " + latest + " is out, but has no " + FW_VARIANT + " update file"
                                : "Version " + latest + " is available";
  } else {
    status = "Up to date";
  }
  return true;
}

void install() {
  if (!fetchLatest()) return;
  if (compareVersions(latest, FW_VERSION) <= 0 || assetUrl.isEmpty()) return;
  status = "Downloading " + latest + "...";
  installing = true;
  app::enterMaintenance();  // relays off while flashing
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(15000);
  h.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);  // GitHub redirects to its asset CDN
  h.setUserAgent("Home-Thermostat/" FW_VERSION);
  bool ok = false;
  if (h.begin(c, assetUrl)) {
    feedLoopWDT();
    const int code = h.GET();
    const int len = h.getSize();
    if (code == 200 && len > 0 && Update.begin(len, U_FLASH)) {
      WiFiClient* s = h.getStreamPtr();
      uint8_t buf[2048];
      int left = len;
      uint32_t lastData = millis();
      bool first = true;
      while (left > 0 && millis() - lastData < 15000) {
        feedLoopWDT();
        const size_t avail = s->available();
        if (!avail) {
          delay(2);
          continue;
        }
        const int n = s->readBytes(buf, min(avail, sizeof buf));
        if (n <= 0) continue;
        if (first && buf[0] != 0xE9) break;  // not an ESP32 app image
        first = false;
        if (Update.write(buf, n) != (size_t)n) break;
        left -= n;
        lastData = millis();
      }
      ok = left == 0 && Update.end(true);
      if (!ok) {
        status = "Install failed: " + String(Update.errorString());
        Update.abort();
      }
    } else {
      status = "Download failed (" + String(code) + ")";
    }
    h.end();
  }
  installing = false;
  if (ok) {
    status = "Installed " + latest + ", restarting";
    Serial.println("[update] " + status);
    app::requestReboot(1000);
  } else {
    app::exitMaintenance();
  }
}

}  // namespace

int compareVersions(const String& a, const String& b) {
  int pa[3] = {0, 0, 0}, pb[3] = {0, 0, 0};
  sscanf(a.c_str(), "%d.%d.%d", &pa[0], &pa[1], &pa[2]);
  sscanf(b.c_str(), "%d.%d.%d", &pb[0], &pb[1], &pb[2]);
  for (int i = 0; i < 3; i++)
    if (pa[i] != pb[i]) return pa[i] < pb[i] ? -1 : 1;
  return 0;
}

void requestCheck() { want = Want::Check; }
void requestInstall() { want = Want::Install; }

void loop(uint32_t now, bool autoCheck, bool online) {
  if (!online) return;
  if (want == Want::Nothing && autoCheck && (lastCheck == 0 ? now > 60000 : now - lastCheck >= 24UL * 3600UL * 1000UL))
    want = Want::Check;
  if (want == Want::Nothing) return;
  const Want w = want;
  want = Want::Nothing;
  lastCheck = now;
  if (w == Want::Install) install();
  else fetchLatest();
  Serial.println("[update] " + status);
}

void stateJson(JsonObject o) {
  o["current"] = FW_VERSION;
  o["latest"] = latest;
  o["available"] = checked && compareVersions(latest, FW_VERSION) > 0 && !assetUrl.isEmpty();
  o["status"] = status;
  o["busy"] = installing || want != Want::Nothing;
}

}  // namespace updater
