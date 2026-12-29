#include "web.h"

#include <ArduinoJson.h>
#include <Update.h>
#include <WebServer.h>

#include "app.h"
#include "board.h"
#include "net.h"
#include "schedule.h"
#include "settings.h"
#include "stats.h"
#include "updater.h"
#include "web_ui_gz.h"  // generated from web_ui.h by scripts/gzip_web.py

using thermo::Mode;

namespace web {
namespace {

WebServer server(80);
bool updateOk = false;
bool firstChunk = true;
String updateError;

// --- helpers ---------------------------------------------------------------
bool authorized() {
  const String& pw = app::cfg().adminPassword;
  if (pw.isEmpty()) {
    if (app::cfg().requirePw && server.method() != HTTP_GET) {
      server.send(403, "application/json", "{\"error\":\"A web page password is required to change anything. Set one under Settings > Security.\"}");
      return false;
    }
    return true;
  }
  if (server.authenticate("admin", pw.c_str())) return true;
  server.requestAuthentication(BASIC_AUTH, "Thermostat", "Password required");
  return false;
}

void sendJson(int code, JsonDocument& doc) {
  String body;
  serializeJson(doc, body);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", body);
}

void sendError(int code, const String& msg) {
  JsonDocument d;
  d["error"] = msg;
  sendJson(code, d);
}

void sendOk() {
  JsonDocument d;
  d["ok"] = true;
  sendJson(200, d);
}

bool parseBody(JsonDocument& doc) {
  if (!server.hasArg("plain")) {
    sendError(400, "missing JSON body");
    return false;
  }
  if (deserializeJson(doc, server.arg("plain")) || !doc.is<JsonObject>()) {
    sendError(400, "invalid JSON");
    return false;
  }
  return true;
}

// --- handlers ----------------------------------------------------------------
void handleRoot() {
  if (!authorized()) return;
  server.sendHeader("Cache-Control", "no-cache");
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html", (const char*)WEB_UI_GZ, WEB_UI_GZ_LEN);
}

void handleState() {
  if (!authorized()) return;
  JsonDocument d;
  app::stateJson(d.to<JsonObject>());
  sendJson(200, d);
}

Mode parseMode(const String& m, bool& ok) {
  ok = true;
  if (m == "off") return Mode::Off;
  if (m == "cool") return Mode::Cool;
  if (m == "heat") return Mode::Heat;
  if (m == "auto") return Mode::Auto;
  if (m == "fan") return Mode::FanOnly;
  ok = false;
  return Mode::Off;
}

void handleControl() {
  if (!authorized()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  if (!in["mode"].isNull()) {
    bool ok;
    const Mode m = parseMode(in["mode"].as<String>(), ok);
    if (!ok) return sendError(400, "mode must be off, cool, heat, auto or fan");
    if ((m == Mode::Heat || m == Mode::Auto) && !app::cfg().heatEnabled)
      return sendError(400, "heat is disabled in settings");
    app::setMode(m);
  }
  // Heat first, then cool: each setter pushes the other one out to keep the
  // minimum gap, so the last one sent wins.
  if (!in["heatC"].isNull()) {
    const float v = in["heatC"].as<float>();
    if (v < 7 || v > 32) return sendError(400, "heat setpoint out of range");
    app::setHeatSetpointC(v);
  }
  if (!in["coolC"].isNull()) {
    const float v = in["coolC"].as<float>();
    if (v < 10 || v > 35) return sendError(400, "cool setpoint out of range");
    app::setCoolSetpointC(v);
  }
  if (!in["fanOn"].isNull()) app::setFanAlwaysOn(in["fanOn"].as<bool>());
  handleState();
}

void handleGetSettings() {
  if (!authorized()) return;
  JsonDocument d;
  settings::toJson(app::cfg(), d.to<JsonObject>(), false);
  d.remove("wifi");  // managed through /api/wifi
  d["hasDs18b20"] = board::get().onewire >= 0;  // the web UI hides the probe option without it
  sendJson(200, d);
}

void handlePostSettings() {
  if (!authorized()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  in.remove("wifi");
  String err;
  if (!settings::merge(app::cfg(), in.as<JsonObjectConst>(), err)) return sendError(400, err);
  if (!app::configChanged()) return sendError(500, "could not save settings");
  handleGetSettings();
}

void handleGetWifi() {
  if (!authorized()) return;
  JsonDocument d;
  JsonArray saved = d["saved"].to<JsonArray>();
  for (const auto& n : app::cfg().wifi) {
    JsonObject e = saved.add<JsonObject>();
    e["ssid"] = n.ssid;
    e["hasPass"] = n.pass.length() > 0;
  }
  d["max"] = MAX_WIFI_NETWORKS;
  d["connected"] = net::connected();
  d["ssid"] = net::ssid();
  d["ip"] = net::ip();
  d["rssi"] = net::rssi();
  d["ap"] = net::apActive();
  d["apSsid"] = net::apSsid();
  sendJson(200, d);
}

void handlePostWifi() {
  if (!authorized()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  const String ssid = in["ssid"].as<String>();
  String err;
  bool ok;
  if (in["pass"].isNull()) {
    ok = settings::upsertWifi(app::cfg(), ssid, nullptr, err);  // keep password
  } else {
    const String pass = in["pass"].as<String>();
    ok = settings::upsertWifi(app::cfg(), ssid, &pass, err);
  }
  if (!ok) return sendError(400, err);
  // Optional reorder: {"ssid":..., "priority": 0} moves it to the front.
  if (!in["first"].isNull() && in["first"].as<bool>()) {
    auto& list = app::cfg().wifi;
    for (size_t i = 0; i < list.size(); i++) {
      if (list[i].ssid == ssid && i > 0) {
        WifiNetwork n = list[i];
        list.erase(list.begin() + i);
        list.insert(list.begin(), n);
        break;
      }
    }
  }
  app::configChanged();
  handleGetWifi();
}

void handleDeleteWifi() {
  if (!authorized()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  if (!settings::removeWifi(app::cfg(), in["ssid"].as<String>())) return sendError(404, "network not saved");
  app::configChanged();
  handleGetWifi();
}

void handleScan() {
  if (!authorized()) return;
  String json;
  if (net::scanResults(json)) {
    server.send(200, "application/json", "{\"done\":true,\"networks\":" + json + "}");
  } else {
    server.send(200, "application/json", "{\"done\":false}");
  }
}

void handleBackup() {
  if (!authorized()) return;
  JsonDocument d;
  // Passwords are only included when the page itself is password protected.
  const bool secrets = app::cfg().adminPassword.length() > 0;
  settings::toJson(app::cfg(), d["settings"].to<JsonObject>(), secrets);
  d["includesPasswords"] = secrets;
  thermo::Controller& c = app::ctl();
  d["thermostat"]["mode"] = thermo::Controller::modeName(c.mode());
  d["thermostat"]["coolC"] = c.coolSetpoint();
  d["thermostat"]["heatC"] = c.heatSetpoint();
  d["thermostat"]["fanOn"] = c.fanAlwaysOn();
  JsonDocument state;
  app::stateJson(state.to<JsonObject>());
  d["version"] = state["version"];
  server.sendHeader("Content-Disposition", "attachment; filename=\"thermostat-backup.json\"");
  sendJson(200, d);
}

void handleRestore() {
  if (!authorized()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  JsonObjectConst s = in["settings"].as<JsonObjectConst>();
  if (s.isNull()) return sendError(400, "not a thermostat backup file");
  AppConfig merged = app::cfg();
  String err;
  if (!settings::merge(merged, s, err)) return sendError(400, err);
  // Wi-Fi entries without passwords keep the passwords already saved.
  for (auto& n : merged.wifi) {
    if (n.pass.isEmpty()) {
      for (const auto& old : app::cfg().wifi)
        if (old.ssid == n.ssid) n.pass = old.pass;
    }
  }
  app::cfg() = merged;
  app::configChanged();
  JsonObjectConst th = in["thermostat"].as<JsonObjectConst>();
  if (!th.isNull()) {
    if (!th["heatC"].isNull()) app::setHeatSetpointC(th["heatC"].as<float>());
    if (!th["coolC"].isNull()) app::setCoolSetpointC(th["coolC"].as<float>());
    if (!th["fanOn"].isNull()) app::setFanAlwaysOn(th["fanOn"].as<bool>());
    bool ok;
    const Mode m = parseMode(th["mode"].as<String>(), ok);
    if (ok) app::setMode(m);
  }
  sendOk();
}

void handleUpdateDone() {
  if (!authorized()) return;
  if (updateOk) {
    JsonDocument d;
    d["ok"] = true;
    d["message"] = "Update installed, restarting";
    sendJson(200, d);
    app::requestReboot(1000);
  } else {
    app::exitMaintenance();
    sendError(400, updateError.isEmpty() ? "update failed" : updateError);
  }
}

void handleUpdateUpload() {
  HTTPUpload& up = server.upload();
  switch (up.status) {
    case UPLOAD_FILE_START:
      updateOk = false;
      firstChunk = true;
      updateError = "";
      if ((app::cfg().adminPassword.isEmpty() ? app::cfg().requirePw : true) &&
          !(!app::cfg().adminPassword.isEmpty() && server.authenticate("admin", app::cfg().adminPassword.c_str()))) {
        updateError = "not authorized";
        return;
      }
      Serial.printf("[ota] Receiving %s\r\n", up.filename.c_str());
      app::enterMaintenance();  // all relays off while flashing
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) updateError = Update.errorString();
      break;
    case UPLOAD_FILE_WRITE:
      feedLoopWDT();
      if (!updateError.isEmpty()) return;
      if (firstChunk && up.currentSize > 0 && up.buf[0] != 0xE9) {
        updateError = "not an ESP32 firmware image (use the -ota.bin file)";
        Update.abort();
        return;
      }
      firstChunk = false;
      if (Update.write(up.buf, up.currentSize) != up.currentSize) updateError = Update.errorString();
      break;
    case UPLOAD_FILE_END:
      if (updateError.isEmpty()) {
        if (Update.end(true)) {
          updateOk = true;
          Serial.printf("[ota] Done, %u bytes\r\n", (unsigned)up.totalSize);
        } else {
          updateError = Update.errorString();
        }
      }
      break;
    case UPLOAD_FILE_ABORTED:
      Update.abort();
      updateError = "upload aborted";
      break;
  }
}

void handleSetTime() {
  if (!authorized()) return;
  JsonDocument d;
  if (!parseBody(d)) return;
  if (!net::setManualTime(d["year"] | 0, d["month"] | 0, d["day"] | 0, d["hour"] | -1, d["minute"] | -1))
    return sendError(400, "invalid date or time");
  sendOk();
}

void handleReboot() {
  if (!authorized()) return;
  sendOk();
  app::requestReboot(500);
}

void handleFactoryReset() {
  if (!authorized()) return;
  settings::factoryReset();
  sendOk();
  app::requestReboot(500);
}

void handleDecommission() {
  if (!authorized()) return;
  if (!app::matterEnabled()) return sendError(400, "Matter is not in this firmware");
  sendOk();
  app::matterDecommission();
}

void handleHistory() {
  if (!authorized()) return;
  JsonDocument d;
  stats::historyJson(d.to<JsonObject>());
  d["filterLimit"] = app::cfg().filterHours;
  sendJson(200, d);
}

void handleUsage() {
  if (!authorized()) return;
  const uint32_t ym = server.arg("ym").toInt();
  if (ym < 200001 || ym > 209912 || ym % 100 < 1 || ym % 100 > 12) return sendError(400, "ym must be YYYYMM");
  JsonDocument d;
  stats::usageJson(ym, d.to<JsonObject>());
  sendJson(200, d);
}

// {"hold":"none|temporary|permanent"} and/or {"away":true|false}
void handleSchedule() {
  if (!authorized()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  if (!in["away"].isNull()) schedule::setAway(in["away"].as<bool>());
  if (!in["hold"].isNull()) {
    const String h = in["hold"].as<String>();
    if (h == "none") schedule::setHold(schedule::Hold::None);
    else if (h == "temporary") schedule::setHold(schedule::Hold::Temporary);
    else if (h == "permanent") schedule::setHold(schedule::Hold::Permanent);
    else return sendError(400, "hold must be none, temporary or permanent");
  }
  handleState();
}

void handleFilterReset() {
  if (!authorized()) return;
  stats::resetFilter();
  handleState();
}

void handleUpdateCheck() {
  if (!authorized()) return;
  updater::requestCheck();
  sendOk();
}

void handleUpdateInstall() {
  if (!authorized()) return;
  updater::requestInstall();
  sendOk();
}

void handleNotFound() {
  // Captive portal: send phones/laptops on the setup hotspot to the UI.
  if (net::apActive()) {
    server.sendHeader("Location", String("http://") + net::ip() + "/", true);
    server.send(302, "text/plain", "");
    return;
  }
  server.send(404, "text/plain", "Not found");
}

}  // namespace

void begin() {
  const char* headers[] = {"Authorization"};
  server.collectHeaders(headers, 1);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/control", HTTP_POST, handleControl);
  server.on("/api/settings", HTTP_GET, handleGetSettings);
  server.on("/api/settings", HTTP_POST, handlePostSettings);
  server.on("/api/wifi", HTTP_GET, handleGetWifi);
  server.on("/api/wifi", HTTP_POST, handlePostWifi);
  server.on("/api/wifi/delete", HTTP_POST, handleDeleteWifi);
  server.on("/api/wifi/scan", HTTP_GET, handleScan);
  server.on("/api/backup", HTTP_GET, handleBackup);
  server.on("/api/restore", HTTP_POST, handleRestore);
  server.on("/api/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.on("/api/time", HTTP_POST, handleSetTime);
  server.on("/api/reboot", HTTP_POST, handleReboot);
  server.on("/api/factory-reset", HTTP_POST, handleFactoryReset);
  server.on("/api/matter/decommission", HTTP_POST, handleDecommission);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.on("/api/usage", HTTP_GET, handleUsage);
  server.on("/api/schedule", HTTP_POST, handleSchedule);
  server.on("/api/filter/reset", HTTP_POST, handleFilterReset);
  server.on("/api/update/check", HTTP_POST, handleUpdateCheck);
  server.on("/api/update/install", HTTP_POST, handleUpdateInstall);
  server.onNotFound(handleNotFound);
  server.begin();
}

void loop() { server.handleClient(); }

}  // namespace web
