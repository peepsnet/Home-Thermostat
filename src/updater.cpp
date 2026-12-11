#include "updater.h"

#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/idf_additions.h>

#include "app.h"
#include "version.h"

#ifndef GH_REPO
#define GH_REPO "peepsnet/Home-Thermostat"
#endif

namespace updater {
namespace {

enum class Want { Nothing, Check, Install };
volatile Want want = Want::Nothing;
uint32_t lastCheck = 0;
uint32_t retryMs = 0;  // after a failed automatic check
bool checked = false;
String latest, assetUrl, status = "Not checked yet";
volatile bool installing = false;
volatile bool busy = false;     // the worker task is running
volatile bool installOk = false;
volatile bool installDone = false;
// Progress of an install, read by the touchscreen and web page.
volatile uint8_t stage = 0;  // 0 idle, 1 checking, 2 downloading, 3 installing, 4 restarting, 5 failed
volatile uint32_t dlDone = 0, dlTotal = 0, dlStartMs = 0;
SemaphoreHandle_t mtx = nullptr;
TaskHandle_t workerHandle = nullptr;
bool workerCaps = false;

// The HTTPS work runs in its own task so a slow or stuck GitHub connection
// can never hold up loop() (relays, screen, web page) or trip its watchdog.
struct Lock {
  Lock() { xSemaphoreTake(mtx, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mtx); }
};
void setStatus(const String& s) {
  Lock l;
  status = s;
}

// TLS needs about 40 kB in one piece: from PSRAM when the board has it (see
// main.cpp), otherwise internal RAM. Don't even try below that.
bool enoughMemory() {
  if (heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) > 65536)
    return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) > 6000;  // socket + stack bits
  return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) > 40000;
}

bool fetchLatest() {
  stage = 1;
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(8000);
  h.setUserAgent("Home-Thermostat/" FW_VERSION);
  if (!h.begin(c, "https://api.github.com/repos/" GH_REPO "/releases/latest")) {
    setStatus("Could not reach GitHub");
    return false;
  }
  h.useHTTP10(true);  // plain body, no chunked encoding, so the JSON parser can read the stream
  h.addHeader("Accept", "application/vnd.github+json");
  const int code = h.GET();
  if (code != 200) {
    setStatus(code == 404 ? "No releases published yet" : "Could not reach GitHub (" + String(code) + ")");
    h.end();
    return false;
  }
  JsonDocument filter;
  filter["tag_name"] = true;
  filter["assets"][0]["name"] = true;
  filter["assets"][0]["browser_download_url"] = true;
  // Read the whole reply first (it lands in PSRAM): parsing straight off the
  // TLS stream gave up whenever GitHub paused mid-reply.
  const String body = h.getString();
  h.end();
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
  if (err) {
    setStatus(String("Bad reply from GitHub (") + err.c_str() + ", " + body.length() + " bytes)");
    return false;
  }
  String tag = doc["tag_name"] | "";
  if (tag.startsWith("v")) tag.remove(0, 1);
  String url;
  const String suffix = String("-") + FW_VARIANT + "-v" + tag + "-ota.bin";
  for (JsonObject a : doc["assets"].as<JsonArray>()) {
    const String n = a["name"] | "";
    if (n.endsWith(suffix)) url = a["browser_download_url"] | "";
  }
  Lock l;
  latest = tag;
  assetUrl = url;
  checked = true;
  if (compareVersions(latest, FW_VERSION) > 0) {
    status = assetUrl.isEmpty() ? "Version " + latest + " is out, but has no " + FW_VARIANT + " update file"
                                : "Version " + latest + " is available";
  } else {
    status = "Up to date";
  }
  return true;
}

bool install() {
  if (!fetchLatest()) return false;
  String url, ver;
  {
    Lock l;
    if (compareVersions(latest, FW_VERSION) <= 0 || assetUrl.isEmpty()) return false;
    url = assetUrl;
    ver = latest;
    status = "Downloading " + ver + "...";
  }
  dlDone = 0;
  dlTotal = 0;
  dlStartMs = millis();
  stage = 2;
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(15000);
  h.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);  // GitHub redirects to its asset CDN
  h.setUserAgent("Home-Thermostat/" FW_VERSION);
  bool ok = false;
  if (h.begin(c, url)) {
      const int code = h.GET();
    const int len = h.getSize();
    if (code == 200 && len > 0 && Update.begin(len, U_FLASH)) {
      dlTotal = len;
      auto* s = h.getStreamPtr();
      uint8_t buf[2048];
      int left = len;
      uint32_t lastData = millis();
      bool first = true;
      while (left > 0 && millis() - lastData < 15000) {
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
        dlDone = len - left;
        lastData = millis();
      }
      if (left == 0) {
        stage = 3;
        setStatus("Verifying and installing " + ver + "...");
      }
      ok = left == 0 && Update.end(true);
      if (!ok) {
        setStatus("Install failed: " + String(Update.errorString()));
        Update.abort();
      }
    } else {
      setStatus("Download failed (" + String(code) + ")");
    }
    h.end();
  }
  if (ok) {
    stage = 4;
    setStatus("Installed " + ver + ", restarting");
  } else {
    stage = 5;
    if (status.indexOf("failed") < 0) setStatus("Install failed: connection lost after " + String(dlDone / 1024) + " kB");
  }
  return ok;
}

void worker(void* arg) {
  const Want w = (Want)(intptr_t)arg;
  if (w == Want::Install) {
    installOk = install();
    installDone = true;
  } else {
    const bool ok = fetchLatest();
    stage = 0;
    if (!ok) retryMs = 60UL * 60UL * 1000UL;  // try again in an hour, not tomorrow
  }
  {
    Lock l;
    Serial.println("[update] " + status);
  }
  busy = false;
  vTaskSuspend(nullptr);  // deleted from loop(): a task with a PSRAM stack can't delete itself
}

bool busyNow() { return busy || installing || want != Want::Nothing; }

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
  if (!mtx) mtx = xSemaphoreCreateMutex();
  if (installDone) {  // the worker finished an install attempt
    installDone = false;
    installing = false;
    if (installOk) app::requestReboot(1000);
    else app::exitMaintenance();
  }
  if (workerHandle && !busy && eTaskGetState(workerHandle) == eSuspended) {  // finished: free its stack
    if (workerCaps) vTaskDeleteWithCaps(workerHandle);
    else vTaskDelete(workerHandle);
    workerHandle = nullptr;
  }
  if (!online || busy || workerHandle) return;
  const uint32_t every = retryMs ? retryMs : 24UL * 3600UL * 1000UL;
  if (want == Want::Nothing && autoCheck && (lastCheck == 0 ? now > 60000 : now - lastCheck >= every))
    want = Want::Check;
  if (want == Want::Nothing) return;
  const Want w = want;
  want = Want::Nothing;
  lastCheck = now;
  retryMs = 0;
  if (!enoughMemory()) {
    setStatus("Not enough free memory to reach GitHub right now; will retry");
    retryMs = 10UL * 60UL * 1000UL;
    Serial.printf("[update] skipped: largest free block %u bytes\r\n",
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    return;
  }
  stage = 0;
  if (w == Want::Install) {
    installing = true;
    app::enterMaintenance();  // relays off while flashing
  }
  busy = true;
  // A check only talks to the network, so its stack can live in PSRAM. An
  // install writes flash (which pauses PSRAM), so it needs an internal stack.
  BaseType_t made;
  if (w == Want::Check && heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0)
    made = xTaskCreatePinnedToCoreWithCaps(worker, "updater", 10240, (void*)(intptr_t)w, 1, &workerHandle,
                                           tskNO_AFFINITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  else
    made = xTaskCreate(worker, "updater", 8192, (void*)(intptr_t)w, 1, &workerHandle);
  workerCaps = made == pdPASS && w == Want::Check && heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
  if (made != pdPASS) {
    workerHandle = nullptr;
    busy = false;
    installing = false;
    if (w == Want::Install) app::exitMaintenance();
    setStatus("Could not start the update task");
  }
}

bool available() {
  if (!mtx) return false;
  Lock l;
  return checked && compareVersions(latest, FW_VERSION) > 0 && !assetUrl.isEmpty();
}
String latestVersion() {
  if (!mtx) return "";
  Lock l;
  return latest;
}
String statusText() {
  if (!mtx) return status;
  Lock l;
  return status;
}
bool isBusy() { return busyNow(); }
int stageNum() { return stage; }
int percent() { return dlTotal ? (int)((uint64_t)dlDone * 100 / dlTotal) : 0; }
uint32_t bytesDone() { return dlDone; }
uint32_t bytesTotal() { return dlTotal; }
uint32_t bytesPerSec() {
  const uint32_t ms = millis() - dlStartMs;
  return ms > 500 ? (uint32_t)((uint64_t)dlDone * 1000 / ms) : 0;
}
String progressText() {
  const int st = stage;
  if (st < 1 || st > 5) return "";
  static const char* names[] = {"", "Checking for update", "Downloading", "Verifying and installing", "Restarting", "Failed"};
  String s = names[st];
  if (st == 2 || st == 3) {
    char b[96];
    const uint32_t bps = bytesPerSec();
    int n = snprintf(b, sizeof b, " %d%%\n%u of %u kB", percent(), (unsigned)(dlDone / 1024), (unsigned)(dlTotal / 1024));
    if (st == 2 && bps > 0) {
      n += snprintf(b + n, sizeof b - n, ", %u kB/s", (unsigned)(bps / 1024));
      const uint32_t left = dlTotal > dlDone ? (dlTotal - dlDone) / bps : 0;
      snprintf(b + n, sizeof b - n, ", about %us left", (unsigned)left);
    }
    s += b;
  }
  return s;
}

void stateJson(JsonObject o) {
  if (!mtx) mtx = xSemaphoreCreateMutex();
  Lock l;
  o["current"] = FW_VERSION;
  o["latest"] = latest;
  o["available"] = checked && compareVersions(latest, FW_VERSION) > 0 && !assetUrl.isEmpty();
  o["status"] = status;
  o["busy"] = busy || installing || want != Want::Nothing;
  o["stage"] = (int)stage;
  o["percent"] = percent();
  o["bytesDone"] = (uint32_t)dlDone;
  o["bytesTotal"] = (uint32_t)dlTotal;
  o["bytesPerSec"] = bytesPerSec();
  o["progress"] = progressText();
}

}  // namespace updater
