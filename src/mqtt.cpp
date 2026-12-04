#include "mqtt.h"

#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "app.h"
#include "schedule.h"
#include "stats.h"
#include "version.h"

using thermo::Call;
using thermo::Mode;

namespace mqtt {
namespace {

WiFiClient tcp;
PubSubClient client(tcp);

bool enabled = false;
String host, user, pass, base, prefix;
uint16_t port = 1883;
String devId;
uint32_t lastAttempt = 0;
uint32_t lastPublish = 0;
String lastState;
bool discoverySent = false;

String t(const char* suffix) { return base + "/" + suffix; }

const char* haMode(Mode m) {
  switch (m) {
    case Mode::Cool: return "cool";
    case Mode::Heat: return "heat";
    case Mode::Auto: return "heat_cool";
    case Mode::FanOnly: return "fan_only";
    default: return "off";
  }
}

String buildState() {
  thermo::Controller& c = app::ctl();
  JsonDocument d;
  d["mode"] = haMode(c.mode());
  d["fan"] = c.fanAlwaysOn() ? "on" : "auto";
  if (c.hasReading() && !c.sensorFault()) d["temp"] = roundf(c.temperature() * 10) / 10;
  else d["temp"] = nullptr;
  d["heat"] = c.heatSetpoint();
  d["cool"] = c.coolSetpoint();
  if (c.mode() == Mode::Cool) d["target"] = c.coolSetpoint();
  else if (c.mode() == Mode::Heat) d["target"] = c.heatSetpoint();
  else d["target"] = nullptr;
  const thermo::Outputs o = c.outputs();
  const char* action = "idle";
  if (c.mode() == Mode::Off && !o.g) action = "off";
  else if (o.y) action = "cooling";
  else if (o.w) action = "heating";
  else if (o.g) action = "fan";
  d["action"] = action;
  d["fault"] = c.sensorFault() ? "ON" : "OFF";
  const float rh = app::humidity();
  if (!isnan(rh)) d["humidity"] = roundf(rh);
  d["preset"] = schedule::away() ? "away" : "none";
  d["filter"] = stats::filterDue(app::cfg().filterHours) ? "ON" : "OFF";
  d["longrun"] = c.longRunAlert() ? "ON" : "OFF";
  d["freeze"] = c.freezeProtecting() ? "ON" : "OFF";
  String s;
  serializeJson(d, s);
  return s;
}

void sendDiscovery() {
  const String stateTopic = t("state");
  JsonDocument dev;
  dev["identifiers"][0] = devId;
  dev["name"] = "Thermostat";
  dev["manufacturer"] = "DIY";
  dev["model"] = "ESP32-S3 Home Thermostat";
  dev["sw_version"] = FW_VERSION;

  {
    JsonDocument d;
    d["name"] = nullptr;  // use the device name
    d["unique_id"] = devId + "_climate";
    d["device"] = dev;
    d["availability_topic"] = t("status");
    JsonArray modes = d["modes"].to<JsonArray>();
    modes.add("off");
    modes.add("cool");
    if (app::cfg().heatEnabled) {
      modes.add("heat");
      modes.add("heat_cool");
    }
    modes.add("fan_only");
    d["mode_state_topic"] = stateTopic;
    d["mode_state_template"] = "{{ value_json.mode }}";
    d["mode_command_topic"] = t("set/mode");
    JsonArray fans = d["fan_modes"].to<JsonArray>();
    fans.add("auto");
    fans.add("on");
    d["fan_mode_state_topic"] = stateTopic;
    d["fan_mode_state_template"] = "{{ value_json.fan }}";
    d["fan_mode_command_topic"] = t("set/fan");
    d["current_temperature_topic"] = stateTopic;
    d["current_temperature_template"] = "{{ value_json.temp }}";
    d["temperature_state_topic"] = stateTopic;
    d["temperature_state_template"] = "{{ value_json.target }}";
    d["temperature_command_topic"] = t("set/target");
    d["temperature_low_state_topic"] = stateTopic;
    d["temperature_low_state_template"] = "{{ value_json.heat }}";
    d["temperature_low_command_topic"] = t("set/heat");
    d["temperature_high_state_topic"] = stateTopic;
    d["temperature_high_state_template"] = "{{ value_json.cool }}";
    d["temperature_high_command_topic"] = t("set/cool");
    d["action_topic"] = stateTopic;
    d["action_template"] = "{{ value_json.action }}";
    d["current_humidity_topic"] = stateTopic;
    d["current_humidity_template"] = "{{ value_json.humidity | default(None) }}";
    JsonArray presets = d["preset_modes"].to<JsonArray>();
    presets.add("away");
    d["preset_mode_state_topic"] = stateTopic;
    d["preset_mode_value_template"] = "{{ value_json.preset }}";
    d["preset_mode_command_topic"] = t("set/preset");
    d["temperature_unit"] = "C";  // HA converts to the user's unit
    d["precision"] = 0.1;
    d["temp_step"] = 0.5;
    d["min_temp"] = 7;
    d["max_temp"] = 35;
    String payload;
    serializeJson(d, payload);
    client.publish((prefix + "/climate/" + devId + "/config").c_str(), payload.c_str(), true);
  }
  struct Problem {
    const char* key;
    const char* name;
  };
  const Problem problems[] = {{"fault", "Sensor fault"},
                              {"filter", "Filter change due"},
                              {"longrun", "Long run (not reaching setpoint)"},
                              {"freeze", "Freeze protection active"}};
  for (const Problem& p : problems) {
    JsonDocument d;
    d["name"] = p.name;
    d["unique_id"] = devId + "_" + p.key;
    d["device"] = dev;
    d["device_class"] = "problem";
    d["availability_topic"] = t("status");
    d["state_topic"] = stateTopic;
    d["value_template"] = String("{{ value_json.") + p.key + " }}";
    String payload;
    serializeJson(d, payload);
    client.publish((prefix + "/binary_sensor/" + devId + "_" + p.key + "/config").c_str(), payload.c_str(), true);
  }
  {
    JsonDocument d;
    d["name"] = "Humidity";
    d["unique_id"] = devId + "_humidity";
    d["device"] = dev;
    d["device_class"] = "humidity";
    d["unit_of_measurement"] = "%";
    d["availability_topic"] = t("status");
    d["state_topic"] = stateTopic;
    d["value_template"] = "{{ value_json.humidity | default(None) }}";
    String payload;
    serializeJson(d, payload);
    client.publish((prefix + "/sensor/" + devId + "_humidity/config").c_str(), payload.c_str(), true);
  }
  discoverySent = true;
}

void onMessage(char* topicC, byte* payloadB, unsigned int len) {
  String topic(topicC);
  String p;
  p.reserve(len);
  for (unsigned i = 0; i < len; i++) p += (char)payloadB[i];
  p.trim();
  Serial.printf("[mqtt] %s = %s\r\n", topicC, p.c_str());

  if (topic == t("set/mode")) {
    if (p == "off") app::setMode(Mode::Off);
    else if (p == "cool") app::setMode(Mode::Cool);
    else if (p == "heat") app::setMode(Mode::Heat);
    else if (p == "heat_cool" || p == "auto") app::setMode(Mode::Auto);
    else if (p == "fan_only") app::setMode(Mode::FanOnly);
  } else if (topic == t("set/preset")) {
    schedule::setAway(p == "away");
  } else if (topic == t("set/fan")) {
    app::setFanAlwaysOn(p == "on");
  } else if (topic == t("set/target")) {
    const float v = p.toFloat();
    if (app::ctl().mode() == Mode::Heat) app::setHeatSetpointC(v);
    else app::setCoolSetpointC(v);
  } else if (topic == t("set/heat")) {
    app::setHeatSetpointC(p.toFloat());
  } else if (topic == t("set/cool")) {
    app::setCoolSetpointC(p.toFloat());
  }
  lastPublish = 0;  // publish the new state right away
}

void connect(uint32_t now) {
  if (now - lastAttempt < 10000 && lastAttempt != 0) return;
  lastAttempt = now;
  client.setServer(host.c_str(), port);
  const String willTopic = t("status");
  Serial.printf("[mqtt] Connecting to %s:%u...\r\n", host.c_str(), port);
  const bool ok = user.isEmpty()
                      ? client.connect(devId.c_str(), willTopic.c_str(), 0, true, "offline")
                      : client.connect(devId.c_str(), user.c_str(), pass.c_str(), willTopic.c_str(), 0, true,
                                       "offline");
  if (!ok) {
    Serial.printf("[mqtt] Failed, state %d\r\n", client.state());
    return;
  }
  Serial.println("[mqtt] Connected");
  client.publish(willTopic.c_str(), "online", true);
  client.subscribe(t("set/#").c_str());
  sendDiscovery();
  lastState = "";
  lastPublish = 0;
}

}  // namespace

void begin(const AppConfig& cfg) {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char buf[32];
  snprintf(buf, sizeof buf, "thermostat_%02x%02x%02x", mac[3], mac[4], mac[5]);
  devId = buf;
  client.setBufferSize(2048);  // discovery payloads are ~1.5 kB
  client.setCallback(onMessage);
  client.setSocketTimeout(3);
  tcp.setTimeout(3);
  reconfigure(cfg);
}

void reconfigure(const AppConfig& cfg) {
  if (client.connected()) {
    client.publish(t("status").c_str(), "offline", true);
    client.disconnect();
  }
  enabled = cfg.mqttEnabled && cfg.mqttHost.length() > 0;
  host = cfg.mqttHost;
  port = cfg.mqttPort;
  user = cfg.mqttUser;
  pass = cfg.mqttPass;
  base = cfg.mqttBaseTopic;
  prefix = cfg.mqttDiscoveryPrefix;
  lastAttempt = 0;
  discoverySent = false;
}

void loop(uint32_t now) {
  if (!enabled || WiFi.status() != WL_CONNECTED) return;
  if (!client.connected()) {
    connect(now);
    return;
  }
  client.loop();
  static uint32_t lastCheck = 0;
  if (lastPublish != 0 && now - lastCheck < 1000) return;
  lastCheck = now;
  const String s = buildState();
  if (s != lastState || now - lastPublish >= 60000 || lastPublish == 0) {
    client.publish(t("state").c_str(), s.c_str(), true);
    lastState = s;
    lastPublish = now;
  }
}

bool connected() { return client.connected(); }

}  // namespace mqtt
