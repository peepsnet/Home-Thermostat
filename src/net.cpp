#include "net.h"

#include <ArduinoJson.h>
#include <DNSServer.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <time.h>

#if !USE_MATTER
#include <ESPmDNS.h>
#endif

namespace net {
void startNtp();

namespace {

constexpr uint32_t ATTEMPT_MS = 15000;           // per network
constexpr uint32_t RETRY_WITH_AP_MS = 120000;    // retry STA while hotspot is up
constexpr uint32_t RETRY_NO_AP_MS = 30000;

std::vector<WifiNetwork> nets;
String hostname = "thermostat";
String tz;
String ntpSrv[3];  // kept alive: SNTP keeps pointers to these names
String apName;
String apPass = "thermostat";

enum class State { Idle, Connecting, Connected, Waiting };
State state = State::Idle;
size_t netIdx = 0;
uint32_t stateAt = 0;
bool ap = false;
bool external = false;
bool ntpStarted = false;
bool mdnsStarted = false;
DNSServer dns;

bool apWanted = false;     // the setup hotspot should be up
uint32_t apTriedAt = 0;

// The setup hotspot runs for 10 minutes. While a client is connected it stays
// up; 10 minutes after the last client left (or after it started with nobody
// joining) it shuts down and stays down until restartAp() or a reboot.
constexpr uint32_t AP_IDLE_MS = 10UL * 60UL * 1000UL;
uint32_t apLastClient = 0;
bool apExpired = false;
bool apAllowed = true;   // Settings > Security
bool ntpAllowed = true;
bool mdnsAllowed = true;
bool wifiOff = false;    // Wi-Fi switched off in Settings > Security

// With Matter running, the CHIP stack also manages the Wi-Fi mode and can
// change it under us, which makes softAP() fail with ESP_ERR_WIFI_MODE. So a
// failed start is retried from loop() instead of being reported as success.
void startAp() {
  if (ap || external || wifiOff || apExpired || !apAllowed) {
    static uint32_t lastNote = 0;
    if (!ap && !apAllowed && (lastNote == 0 || millis() - lastNote > 60000)) {
      lastNote = millis() | 1;
      Serial.println("[wifi] Setup hotspot not started: switched off in Settings > Security");
    }
    return;
  }
  apWanted = true;
  apTriedAt = millis();
  apLastClient = apTriedAt;
  WiFi.mode(WIFI_AP_STA);
  if (!WiFi.softAP(apName.c_str(), apPass.c_str())) {
    Serial.println("[wifi] Setup hotspot failed to start, will retry");
    return;
  }
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());  // captive portal: every name -> us
  ap = true;
  Serial.printf("[wifi] Setup hotspot \"%s\" (password \"%s\") at http://%s\r\n", apName.c_str(),
                apPass.c_str(), WiFi.softAPIP().toString().c_str());
}

void stopAp() {
  apWanted = false;
  if (!ap) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  ap = false;
  Serial.println("[wifi] Setup hotspot off");
}

void attempt(uint32_t now) {
  const WifiNetwork& n = nets[netIdx];
  Serial.printf("[wifi] Connecting to \"%s\"...\r\n", n.ssid.c_str());
  WiFi.begin(n.ssid.c_str(), n.pass.isEmpty() ? nullptr : n.pass.c_str());
  state = State::Connecting;
  stateAt = now;
}

void onConnected() {
  state = State::Connected;
  Serial.printf("[wifi] Connected to \"%s\", IP %s, RSSI %d\r\n", WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str(), WiFi.RSSI());
  stopAp();
  // Wi-Fi power save makes the radio doze between beacons, adding up to a
  // second before each web request is answered. A wall thermostat is mains
  // powered, so keep the radio awake. (Refused while Bluetooth is active.)
  if (esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK) Serial.println("[wifi] Could not turn off power save");
  if (!ntpStarted && ntpAllowed) {
    startNtp();
    ntpStarted = true;
  }
#if !USE_MATTER
  // Matter runs its own mDNS responder, so thermostat.local is only offered
  // in the standalone build. Use the IP address with Matter.
  if (!mdnsStarted && mdnsAllowed && MDNS.begin(hostname.c_str())) {
    MDNS.addService("http", "tcp", 80);
    mdnsStarted = true;
  }
#endif
}

}  // namespace

void startNtp() {
  // configTzTime takes up to three servers; nullptr for unused slots.
  const char* s[3];
  for (int i = 0; i < 3; i++) s[i] = ntpSrv[i].isEmpty() ? nullptr : ntpSrv[i].c_str();
  configTzTime(tz.c_str(), s[0] ? s[0] : "pool.ntp.org", s[1], s[2]);
  Serial.printf("[time] NTP: %s %s %s\r\n", s[0] ? s[0] : "pool.ntp.org", s[1] ? s[1] : "", s[2] ? s[2] : "");
}

static bool held = false;
void hold(bool on) {
  if (held == on) return;
  held = on;
  Serial.printf("[wifi] Wi-Fi %s for Matter pairing\r\n", on ? "held back" : "released");
}

void prepare() {
  // Bring the Arduino Wi-Fi driver (and its default netifs) up in plain STA
  // mode, without starting any hotspot. Arduino creates the default Wi-Fi
  // netifs the first time Wi-Fi is used; if Matter has created them first,
  // the later soft-AP start asserts on a duplicate "WIFI_AP_DEF" key.
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
}

void begin(const AppConfig& cfg) {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char buf[24];
  snprintf(buf, sizeof buf, "Thermostat-%02X%02X", mac[4], mac[5]);
  apName = buf;
  wifiOff = !cfg.wifiOn;
  if (wifiOff) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    Serial.println("[wifi] Wi-Fi is switched off in Settings > Security");
    return;
  }
  WiFi.persistent(false);  // our list lives in settings, not the Wi-Fi NVS
  WiFi.setAutoReconnect(true);
  reconfigure(cfg);
}

void reconfigure(const AppConfig& cfg) {
  if (wifiOff) return;
  apAllowed = cfg.apOn;
  Serial.printf("[wifi] Setup hotspot setting: %s\r\n", apAllowed ? "on" : "off");
  ntpAllowed = cfg.ntpOn;
  mdnsAllowed = cfg.mdnsOn;
  if (!apAllowed) stopAp();
  nets = cfg.wifi;
  hostname = cfg.hostname;
  apPass = cfg.apPassword;
  bool ntpChanged = false;
  for (int i = 0; i < 3; i++) {
    if (ntpSrv[i] != cfg.ntp[i]) {
      if (ntpStarted) esp_sntp_stop();  // SNTP must not read a name while it changes
      ntpSrv[i] = cfg.ntp[i];
      ntpChanged = true;
    }
  }
  if (ntpChanged && ntpStarted) startNtp();
  if (tz != cfg.timezone) {
    tz = cfg.timezone;
    if (ntpStarted) {
      setenv("TZ", tz.c_str(), 1);
      tzset();
    }
  }
  WiFi.setHostname(hostname.c_str());
  if (external) return;
  if (WiFi.status() == WL_CONNECTED) {
    // Stay on the current network if it is still in the list.
    const String cur = WiFi.SSID();
    for (const auto& n : nets) {
      if (n.ssid == cur) {
        state = State::Connected;
        return;
      }
    }
    WiFi.disconnect();
  }
  if (WiFi.getMode() == WIFI_MODE_NULL) WiFi.mode(WIFI_STA);
  netIdx = 0;
  state = nets.empty() ? State::Waiting : State::Idle;
  stateAt = millis();
  if (nets.empty() && !held) startAp();
}

void setExternallyManaged(bool on) {
  external = on;
  if (on) stopAp();
}

void restartAp() {
  if (wifiOff || !apAllowed) return;
  apExpired = false;
  startAp();
}

void loop(uint32_t now) {
  if (wifiOff || held) return;
  if (ap) {
    dns.processNextRequest();
    if (WiFi.softAPgetStationNum() > 0) apLastClient = now;
    if (now - apLastClient >= AP_IDLE_MS) {
      Serial.println("[wifi] Setup hotspot stopped after 10 minutes without a client");
      apExpired = true;
      stopAp();
    }
  }
  // Matter's Wi-Fi manager also sets the Wi-Fi mode and can switch the
  // access point off behind our back (seen right after boot). If the
  // hotspot should be up but the radio is no longer in AP mode, start it
  // again.
  static uint32_t lastApCheck = 0;
  if (ap && now - lastApCheck >= 2000) {
    lastApCheck = now;
    if (!(WiFi.getMode() & WIFI_MODE_AP)) {
      Serial.println("[wifi] Setup hotspot was switched off by Matter; restarting it");
      dns.stop();
      ap = false;
      apTriedAt = now;  // apWanted is still set: restarted below after 2 s
    }
  }
  if (apWanted && !ap && !external && now - apTriedAt >= 2000) startAp();

  if (WiFi.status() == WL_CONNECTED) {
    if (state != State::Connected) onConnected();
    return;
  }
  if (state == State::Connected) {
    Serial.println("[wifi] Connection lost");
    state = State::Waiting;
    stateAt = now;
    netIdx = 0;
  }
  if (external) return;

  switch (state) {
    case State::Idle:
      if (!nets.empty()) attempt(now);
      break;
    case State::Connecting:
      if (now - stateAt >= ATTEMPT_MS) {
        WiFi.disconnect();
        if (++netIdx >= nets.size()) {
          netIdx = 0;
          state = State::Waiting;
          stateAt = now;
          startAp();  // nothing worked: offer the setup hotspot
        } else {
          attempt(now);
        }
      }
      break;
    case State::Waiting: {
      if (nets.empty()) break;
      const uint32_t wait = ap ? RETRY_WITH_AP_MS : RETRY_NO_AP_MS;
      // Don't hop channels while someone is using the setup hotspot.
      if (now - stateAt >= wait && (!ap || WiFi.softAPgetStationNum() == 0)) attempt(now);
      break;
    }
    case State::Connected:
      break;
  }
}

bool connected() { return WiFi.status() == WL_CONNECTED; }
bool apActive() { return ap; }
int apClients() { return ap ? (int)WiFi.softAPgetStationNum() : 0; }
bool apExpiredNow() { return apExpired; }
bool wifiSwitchedOff() { return wifiOff; }
String apSsid() { return apName; }
String ip() { return connected() ? WiFi.localIP().toString() : (ap ? WiFi.softAPIP().toString() : String()); }
String ssid() { return connected() ? WiFi.SSID() : String(); }
int rssi() { return connected() ? WiFi.RSSI() : 0; }

bool timeValid() {
  return time(nullptr) > 1700000000;  // after Nov 2023 = NTP has synced
}

bool setManualTime(int year, int month, int day, int hour, int minute) {
  if (year < 2024 || year > 2099 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 ||
      minute < 0 || minute > 59)
    return false;
  tm t = {};
  t.tm_year = year - 1900;
  t.tm_mon = month - 1;
  t.tm_mday = day;
  t.tm_hour = hour;
  t.tm_min = minute;
  t.tm_isdst = -1;  // let the configured time zone decide
  const time_t epoch = mktime(&t);
  if (epoch < 1700000000) return false;
  const timeval tv = {epoch, 0};
  settimeofday(&tv, nullptr);
  Serial.printf("[time] set manually (no battery clock: lasts until restart; NTP overrides when it syncs)\r\n");
  return true;
}

bool scanResults(String& json) {
  const int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return false;
  if (n < 0) {
    WiFi.scanNetworks(true);  // async
    return false;
  }
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject e = arr.add<JsonObject>();
    e["ssid"] = WiFi.SSID(i);
    e["rssi"] = WiFi.RSSI(i);
    e["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
  }
  json.clear();
  serializeJson(doc, json);
  WiFi.scanDelete();
  return true;
}

}  // namespace net
