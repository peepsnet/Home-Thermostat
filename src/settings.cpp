#include "settings.h"

#include <LittleFS.h>
#include <Preferences.h>

#include "ThermoCore.h"

namespace settings {

static const char* NS = "cfg";
static const char* KEY = "json";
// The configuration is a few KB of JSON. In NVS it needs one contiguous run of
// entries in a single page, plus room for the new copy while the old one still
// exists, in a 20 KB partition that Matter's fabric and key storage shares. It
// ran out ("not enough space") and the save was lost. It lives in a file on
// the flash filesystem now (written to a temp file and renamed, so a power cut
// keeps the old copy); the NVS copy is only read once, to migrate, then erased.
static const char* FILE_PATH = "/config.json";
static const char* FILE_TMP = "/config.tmp";

static bool fsReady() {
  static int state = 0;  // 0 untried, 1 mounted, -1 failed
  if (state == 0) state = LittleFS.begin(true) ? 1 : -1;  // true: format if never used
  return state == 1;
}

void toJson(const AppConfig& c, JsonObject o, bool secrets) {
  o["heatEnabled"] = c.heatEnabled;
  o["fanWithHeat"] = c.fanWithHeat;
  o["relayActiveLow"] = c.relayActiveLow;
  o["board"] = c.board;
  o["hysteresisC"] = c.hysteresisC;
  o["deadbandC"] = c.deadbandC;
  o["sensorOffsetC"] = c.sensorOffsetC;
  o["minOffS"] = c.minOffS;
  o["minOnS"] = c.minOnS;
  o["fanOverrunS"] = c.fanOverrunS;
  o["unitsF"] = c.unitsF;
  o["rotation"] = c.rotation;
  o["freezeProtect"] = c.freezeProtect;
  o["freezeC"] = c.freezeC;
  o["longRunAlertMin"] = c.longRunAlertMin;
  o["filterHours"] = c.filterHours;
  o["tempSource"] = c.tempSource;
  o["scheduleEnabled"] = c.scheduleEnabled;
  auto periods = [](JsonArray a, const SchedulePeriod* p) {
    for (size_t i = 0; i < SCHEDULE_PERIODS; i++) {
      JsonObject e = a.add<JsonObject>();
      e["on"] = p[i].on;
      e["startMin"] = p[i].startMin;
      e["heatC"] = p[i].heatC;
      e["coolC"] = p[i].coolC;
    }
  };
  periods(o["weekday"].to<JsonArray>(), c.weekday);
  periods(o["weekend"].to<JsonArray>(), c.weekend);
  o["awayHeatC"] = c.awayHeatC;
  o["awayCoolC"] = c.awayCoolC;
  o["updateCheck"] = c.updateCheck;
  o["showDebug"] = c.showDebug;
  o["wifiOn"] = c.wifiOn;
  o["apOn"] = c.apOn;
  o["bleOn"] = c.bleOn;
  o["matterOn"] = c.matterOn;
  o["webOn"] = c.webOn;
  o["mdnsOn"] = c.mdnsOn;
  o["ntpOn"] = c.ntpOn;
  o["improvOn"] = c.improvOn;
  o["requirePw"] = c.requirePw;

  o["hostname"] = c.hostname;
  JsonArray w = o["wifi"].to<JsonArray>();
  for (const auto& n : c.wifi) {
    JsonObject e = w.add<JsonObject>();
    e["ssid"] = n.ssid;
    if (secrets) e["pass"] = n.pass;
    else e["hasPass"] = n.pass.length() > 0;
  }
  if (secrets) {
    o["apPassword"] = c.apPassword;
    o["adminPassword"] = c.adminPassword;
    o["mqttPass"] = c.mqttPass;
  } else {
    o["hasAdminPassword"] = c.adminPassword.length() > 0;
    o["hasMqttPass"] = c.mqttPass.length() > 0;
  }
  o["timezone"] = c.timezone;
  JsonArray ntp = o["ntp"].to<JsonArray>();
  for (const String& s : c.ntp) ntp.add(s);

  o["dayBrightness"] = c.dayBrightness;
  o["nightBrightness"] = c.nightBrightness;
  o["screensaverMin"] = c.screensaverMin;
  o["screensaverBright"] = c.screensaverBright;
  o["dayStartMin"] = c.dayStartMin;
  o["nightStartMin"] = c.nightStartMin;
  o["lightSensor"] = c.lightSensor;
  o["lightSensitivity"] = c.lightSensitivity;
  o["maxBrightness"] = c.maxBrightness;
  o["minBrightness"] = c.minBrightness;

  o["mqttEnabled"] = c.mqttEnabled;
  o["mqttHost"] = c.mqttHost;
  o["mqttPort"] = c.mqttPort;
  o["mqttUser"] = c.mqttUser;
  o["mqttBaseTopic"] = c.mqttBaseTopic;
  o["mqttDiscoveryPrefix"] = c.mqttDiscoveryPrefix;
}

// --- validation helpers ----------------------------------------------------
namespace {

struct Ctx {
  JsonObjectConst in;
  String& err;
  bool lenient;  // when loading from flash: skip bad keys instead of failing
  bool ok = true;

  bool fail(const char* key, const char* why) {
    if (lenient) return false;
    err = String(key) + ": " + why;
    ok = false;
    return false;
  }
  bool has(const char* k) const { return ok && !in[k].isNull(); }

  void b(const char* k, bool& dst) {
    if (!has(k)) return;
    if (!in[k].is<bool>()) { fail(k, "must be true/false"); return; }
    dst = in[k].as<bool>();
  }
  void f(const char* k, float& dst, float lo, float hi) {
    if (!has(k)) return;
    if (!in[k].is<float>()) { fail(k, "must be a number"); return; }
    const float v = in[k].as<float>();
    if (v < lo || v > hi) { fail(k, "out of range"); return; }
    dst = v;
  }
  template <typename T>
  void u(const char* k, T& dst, long lo, long hi) {
    if (!has(k)) return;
    if (!in[k].is<long>()) { fail(k, "must be a whole number"); return; }
    const long v = in[k].as<long>();
    if (v < lo || v > hi) { fail(k, "out of range"); return; }
    dst = (T)v;
  }
  void periods(const char* k, SchedulePeriod* dst, float deadband) {
    if (!has(k)) return;
    if (!in[k].is<JsonArrayConst>() || in[k].size() != SCHEDULE_PERIODS) { fail(k, "needs 4 periods"); return; }
    SchedulePeriod tmp[SCHEDULE_PERIODS];
    size_t i = 0;
    for (JsonObjectConst e : in[k].as<JsonArrayConst>()) {
      SchedulePeriod p;
      p.on = e["on"] | true;
      const long start = e["startMin"] | -1L;
      p.heatC = e["heatC"] | -100.0f;
      p.coolC = e["coolC"] | -100.0f;
      if (start < 0 || start > 1439 || p.heatC < 7 || p.heatC > 32 || p.coolC < 10 || p.coolC > 35) {
        fail(k, "period time or temperature out of range");
        return;
      }
      if (p.coolC - p.heatC < deadband - 0.01f) { fail(k, "period setpoints closer than the minimum gap"); return; }
      p.startMin = (uint16_t)start;
      tmp[i++] = p;
    }
    for (size_t j = 0; j < SCHEDULE_PERIODS; j++) dst[j] = tmp[j];
  }
  void s(const char* k, String& dst, size_t minLen, size_t maxLen) {
    if (!has(k)) return;
    if (!in[k].is<const char*>()) { fail(k, "must be text"); return; }
    String v = in[k].as<String>();
    v.trim();
    if (v.length() < minLen || v.length() > maxLen) { fail(k, "wrong length"); return; }
    dst = v;
  }
};

bool validHostname(const String& h) {
  if (h.isEmpty() || h.length() > 32) return false;
  for (char ch : h) {
    if (!isalnum((unsigned char)ch) && ch != '-') return false;
  }
  return true;
}

bool mergeImpl(AppConfig& cfg, JsonObjectConst in, String& err, bool lenient) {
  AppConfig n = cfg;  // work on a copy so a failure changes nothing
  Ctx c{in, err, lenient};

  c.b("heatEnabled", n.heatEnabled);
  c.b("fanWithHeat", n.fanWithHeat);
  c.b("relayActiveLow", n.relayActiveLow);
  c.u("board", n.board, 0, 2);
  c.f("hysteresisC", n.hysteresisC, 0.25f, 1.5f);
  c.f("deadbandC", n.deadbandC, 2.5f, 5.6f);  // 4.5-10 F; Matter needs >= 2.5 C
  c.f("sensorOffsetC", n.sensorOffsetC, -5.0f, 5.0f);
  c.u("minOffS", n.minOffS, 120, 900);
  c.u("minOnS", n.minOnS, 60, 900);
  c.u("fanOverrunS", n.fanOverrunS, 0, 300);
  c.b("unitsF", n.unitsF);
  c.u("rotation", n.rotation, 0, 3);
  c.b("freezeProtect", n.freezeProtect);
  c.f("freezeC", n.freezeC, 4.0f, 10.0f);  // 39-50 F
  c.u("longRunAlertMin", n.longRunAlertMin, 0, 600);
  c.u("filterHours", n.filterHours, 0, 2000);
  c.u("tempSource", n.tempSource, 0, 1);
  c.b("scheduleEnabled", n.scheduleEnabled);
  c.periods("weekday", n.weekday, n.deadbandC);
  c.periods("weekend", n.weekend, n.deadbandC);
  c.f("awayHeatC", n.awayHeatC, 7.0f, 25.0f);
  c.f("awayCoolC", n.awayCoolC, 20.0f, 35.0f);
  if (c.ok && n.awayCoolC - n.awayHeatC < n.deadbandC) c.fail("awayCoolC", "away setpoints are closer than the minimum gap");
  c.b("updateCheck", n.updateCheck);
  c.b("showDebug", n.showDebug);
  c.b("wifiOn", n.wifiOn);
  c.b("apOn", n.apOn);
  c.b("bleOn", n.bleOn);
  c.b("matterOn", n.matterOn);
  c.b("webOn", n.webOn);
  c.b("mdnsOn", n.mdnsOn);
  c.b("ntpOn", n.ntpOn);
  c.b("improvOn", n.improvOn);
  c.b("requirePw", n.requirePw);

  if (c.has("hostname")) {
    String h = in["hostname"].as<String>();
    h.trim();
    h.toLowerCase();
    if (validHostname(h)) n.hostname = h;
    else c.fail("hostname", "letters, digits and '-' only, max 32");
  }
  if (c.has("wifi")) {
    if (!in["wifi"].is<JsonArrayConst>()) {
      c.fail("wifi", "must be a list");
    } else {
      std::vector<WifiNetwork> list;
      for (JsonObjectConst e : in["wifi"].as<JsonArrayConst>()) {
        WifiNetwork w;
        w.ssid = e["ssid"].as<String>();
        w.pass = e["pass"].as<String>();
        if (w.ssid.isEmpty() || w.ssid.length() > 32 || w.pass.length() > 63) continue;
        if (list.size() < MAX_WIFI_NETWORKS) list.push_back(w);
      }
      n.wifi = list;
    }
  }
  c.s("apPassword", n.apPassword, 8, 63);
  c.s("adminPassword", n.adminPassword, 0, 63);
  if (c.ok && n.requirePw && n.adminPassword.isEmpty()) c.fail("requirePw", "set a web page password first");
  c.s("timezone", n.timezone, 3, 63);
  if (in["ntp"].is<JsonArrayConst>()) {
    String srv[3];
    int k = 0;
    for (JsonVariantConst v : in["ntp"].as<JsonArrayConst>()) {
      if (k >= 3) break;
      String h = v.as<String>();
      h.trim();
      if (h.length() > 63) {
        c.fail("ntp", "server names are at most 63 characters");
        break;
      }
      if (h.length()) srv[k++] = h;
    }
    if (k == 0) srv[0] = "pool.ntp.org";  // never leave the clock without a source
    for (int i = 0; i < 3; i++) n.ntp[i] = srv[i];
  }

  c.u("dayBrightness", n.dayBrightness, 1, 100);
  c.u("nightBrightness", n.nightBrightness, 1, 100);
  c.u("screensaverMin", n.screensaverMin, 0, 240);
  c.u("screensaverBright", n.screensaverBright, 1, 100);
  c.u("dayStartMin", n.dayStartMin, 0, 1439);
  c.u("nightStartMin", n.nightStartMin, 0, 1439);
  c.b("lightSensor", n.lightSensor);
  c.u("lightSensitivity", n.lightSensitivity, 0, 100);
  c.u("minBrightness", n.minBrightness, 1, 100);
  c.u("maxBrightness", n.maxBrightness, 1, 100);
  if (n.maxBrightness < n.minBrightness) n.maxBrightness = n.minBrightness;

  c.b("mqttEnabled", n.mqttEnabled);
  c.s("mqttHost", n.mqttHost, 0, 63);
  c.u("mqttPort", n.mqttPort, 1, 65535);
  c.s("mqttUser", n.mqttUser, 0, 63);
  c.s("mqttPass", n.mqttPass, 0, 63);
  c.s("mqttBaseTopic", n.mqttBaseTopic, 1, 63);
  c.s("mqttDiscoveryPrefix", n.mqttDiscoveryPrefix, 1, 63);

  if (!c.ok) return false;
  snapTemps(n);
  cfg = n;
  return true;
}

}  // namespace

void snapTemps(AppConfig& c) {
  const bool f = c.unitsF;
  // Smallest allowed swing is half a degree in either unit.
  c.hysteresisC = thermo::snapDeltaC(c.hysteresisC, f);
  const float minStep = f ? 0.5f * 5.0f / 9.0f : 0.5f;
  if (c.hysteresisC < minStep) c.hysteresisC = minStep;
  c.deadbandC = thermo::snapDeltaC(c.deadbandC, f);
  if (c.deadbandC < 2.5f) c.deadbandC = f ? 4.5f * 5.0f / 9.0f : 2.5f;  // Matter needs >= 2.5 C
  c.sensorOffsetC = thermo::snapDeltaC(c.sensorOffsetC, f);
  c.freezeC = thermo::snapC(c.freezeC, f);
  // Rounding both ends of a pair can't shrink the gap below a deadband that is
  // itself a whole number of half steps; the fix-up covers older stored values.
  auto pair = [&](float& heat, float& cool) {
    heat = thermo::snapC(heat, f);
    cool = thermo::snapC(cool, f);
    if (cool - heat < c.deadbandC - 0.01f) cool = thermo::snapC(heat + c.deadbandC + minStep * 0.49f, f);
  };
  for (size_t i = 0; i < SCHEDULE_PERIODS; i++) {
    pair(c.weekday[i].heatC, c.weekday[i].coolC);
    pair(c.weekend[i].heatC, c.weekend[i].coolC);
  }
  pair(c.awayHeatC, c.awayCoolC);
}

bool merge(AppConfig& cfg, JsonObjectConst in, String& err) {
  return mergeImpl(cfg, in, err, false);
}

void load(AppConfig& cfg) {
  String json;
  if (fsReady()) {
    File f = LittleFS.open(FILE_PATH, "r");
    if (f) {
      json = f.readString();
      f.close();
    }
  }
  const bool fromFile = !json.isEmpty();
  if (!fromFile) {  // first boot after the move, or the file system is unusable
    Preferences p;
    p.begin(NS, true);
    json = p.getString(KEY, "");
    p.end();
  }
  if (json.isEmpty()) return;
  JsonDocument doc;
  if (deserializeJson(doc, json)) {
    log_w("Stored config is corrupt, using defaults");
    return;
  }
  String err;
  mergeImpl(cfg, doc.as<JsonObjectConst>(), err, true);
  if (!fromFile && fsReady() && save(cfg)) Serial.println("[settings] moved the configuration out of NVS");
}

bool save(const AppConfig& cfg) {
  JsonDocument doc;
  toJson(cfg, doc.to<JsonObject>(), true);
  String json;
  serializeJson(doc, json);
  if (fsReady()) {
    File f = LittleFS.open(FILE_TMP, "w");
    if (f) {
      const bool wrote = f.print(json) == json.length();
      f.close();
      if (wrote) {
        LittleFS.remove(FILE_PATH);
        if (LittleFS.rename(FILE_TMP, FILE_PATH)) {
          // The old NVS copy is no longer needed: give its space back to Matter.
          Preferences p;
          if (p.begin(NS, false)) {
            if (p.isKey(KEY)) p.remove(KEY);
            p.end();
          }
          return true;
        }
      }
      LittleFS.remove(FILE_TMP);
    }
    Serial.println("[settings] could not write the configuration file");
    return false;
  }
  Preferences p;
  p.begin(NS, false);
  const bool ok = p.putString(KEY, json) == json.length();
  p.end();
  if (!ok) Serial.println("[settings] could not save the configuration (NVS full?)");
  return ok;
}

void factoryReset() {
  if (fsReady()) {
    LittleFS.remove(FILE_PATH);
    LittleFS.remove(FILE_TMP);
  }
  Preferences p;
  p.begin(NS, false);
  p.clear();
  p.end();
  p.begin("thermo", false);
  p.clear();
  p.end();
}

bool upsertWifi(AppConfig& cfg, const String& ssidIn, const String* pass, String& err) {
  String ssid = ssidIn;
  ssid.trim();
  if (ssid.isEmpty() || ssid.length() > 32) {
    err = "SSID must be 1-32 characters";
    return false;
  }
  if (pass && pass->length() > 0 && (pass->length() < 8 || pass->length() > 63)) {
    err = "Wi-Fi password must be 8-63 characters (or empty for an open network)";
    return false;
  }
  for (auto& n : cfg.wifi) {
    if (n.ssid == ssid) {
      if (pass) n.pass = *pass;
      return true;
    }
  }
  if (cfg.wifi.size() >= MAX_WIFI_NETWORKS) {
    err = "Up to 5 networks can be saved; delete one first";
    return false;
  }
  cfg.wifi.push_back({ssid, pass ? *pass : String()});
  return true;
}

bool removeWifi(AppConfig& cfg, const String& ssid) {
  for (auto it = cfg.wifi.begin(); it != cfg.wifi.end(); ++it) {
    if (it->ssid == ssid) {
      cfg.wifi.erase(it);
      return true;
    }
  }
  return false;
}

}  // namespace settings
