// Touchscreen GUI. See gui.h.
//
// Screens (240x320 portrait):
//   Home      room temperature, humidity, what the system is doing, heat and
//             cool setpoints with -/+, mode, fan, Away and a settings button.
//   Settings  schedule on/off, hold, units, day/night brightness, Wi-Fi,
//             Matter pairing, version/IP, restart.
//   Wi-Fi     saved networks (tap to delete), scan and add with a keyboard.
//   Matter    pairing QR code and manual code.
#if USE_GUI

#include "gui.h"

#include <ArduinoJson.h>
#include <Wire.h>
#include <algorithm>
#include <lvgl.h>

#include "app.h"
#include "backlight.h"
#include "board.h"
#include "board_display.h"
#include "config.h"
#include "net.h"
#include "schedule.h"
#include "settings.h"
#include "mqtt.h"
#include "stats.h"
#include "updater.h"
#include "version.h"

using thermo::Mode;

namespace gui {
namespace {

LGFX tft;
bool tftReady = false;
uint32_t splashUntil = 0;  // millis() until which the boot photo stays up (0 = none shown)
lv_display_t* disp = nullptr;
uint8_t* drawBuf = nullptr;
int scrW = DISP_W, scrH = DISP_H;  // logical screen size, swapped when rotated 90/270
uint8_t appliedRot = 0;        // rotation the screen is showing now (0-3)
constexpr int BUF_LINES = 12;  // internal DMA RAM is shared with Wi-Fi, TLS and Matter

// Colours
constexpr uint32_t C_BG = 0x101418, C_CARD = 0x1E252C, C_TEXT = 0xE8ECEF, C_DIM = 0x8A949E;
constexpr uint32_t C_COOL = 0x3B9BFF, C_HEAT = 0xFF7A3B, C_OK = 0x2ED39A, C_WARN = 0xFFB300, C_BAD = 0xFF5252;

constexpr float MIN_C = 7.0f, MAX_C = 35.0f;
constexpr uint32_t COMMIT_MS = 1200;      // setpoint taps are collected, then saved once
constexpr uint32_t IDLE_HOME_MS = 60000;  // other screens return home after a minute untouched

// ---------------------------------------------------------------------------
// Units
bool unitsF() { return app::cfg().unitsF; }
float toDisp(float c) { return unitsF() ? c * 9.0f / 5.0f + 32.0f : c; }
float fromDisp(float d) { return unitsF() ? (d - 32.0f) * 5.0f / 9.0f : d; }
float stepDisp() { return unitsF() ? 1.0f : 0.5f; }
String fmtSet(float c) {
  char b[12];
  const float d = toDisp(c);
  const float h = roundf(d * 2) / 2;  // setpoints are always .0 or .5
  if (unitsF() && fabsf(h - roundf(h)) < 0.01f) snprintf(b, sizeof b, "%d°", (int)lroundf(h));
  else snprintf(b, sizeof b, "%.1f°", h);
  return b;
}
// Next setpoint one step up/down: whole °F or half °C. A 76.5 °F setpoint
// (set from the web or Home Assistant) steps to 77 or 76.
float stepSet(float c, int dir) {
  const float s = stepDisp();
  const float q = toDisp(c) / s;
  const float d = (dir > 0 ? floorf(q + 0.001f) + 1 : ceilf(q - 0.001f) - 1) * s;
  return fromDisp(d);
}

// ---------------------------------------------------------------------------
// Touch: FT6336 and CST816 share the same register layout for the first point.
uint8_t touchAddr() { return TOUCH_CHIP == 2 ? 0x15 : 0x38; }
bool touchOk = false;

void touchBegin() {
#if TOUCH_RST >= 0
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(10);
  digitalWrite(TOUCH_RST, HIGH);
  delay(60);
#endif
#if TOUCH_INT >= 0
  pinMode(TOUCH_INT, INPUT_PULLUP);
#endif
#if TOUCH_RST < 0
  delay(200);  // touch chip reset shared with the panel's reset: let it boot
#endif
  // The board probe may have started Wire already; a second begin() only
  // logs "Bus already started in Master Mode".
  if (!(board::touchBusStarted() && TOUCH_SDA == 8 && TOUCH_SCL == 9)) {
    Wire.begin(TOUCH_SDA, TOUCH_SCL, 400000);
    Wire.setTimeOut(20);
  }
  Wire.beginTransmission(touchAddr());
  touchOk = Wire.endTransmission() == 0;
  Serial.printf("[gui] Touch controller %s at 0x%02x\r\n", touchOk ? "found" : "NOT found", touchAddr());
}

int32_t dbgRawX = -1, dbgRawY = -1, dbgX = -1, dbgY = -1;  // last touch, for the web Debugging tab
uint32_t dbgAt = 0;

bool touchRead(int32_t& x, int32_t& y) {
  if (!touchOk) return false;
  Wire.beginTransmission(touchAddr());
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(touchAddr(), (uint8_t)5) != 5) return false;
  uint8_t b[5];
  for (uint8_t& v : b) v = Wire.read();
  if ((b[0] & 0x0F) == 0) return false;
  int32_t rx = ((b[1] & 0x0F) << 8) | b[2];
  int32_t ry = ((b[3] & 0x0F) << 8) | b[4];
  dbgRawX = rx;
  dbgRawY = ry;
  if (TOUCH_SWAP_XY) std::swap(rx, ry);
  if (TOUCH_FLIP_X) rx = DISP_W - 1 - rx;
  if (TOUCH_FLIP_Y) ry = DISP_H - 1 - ry;
  rx = constrain(rx, 0, DISP_W - 1);
  ry = constrain(ry, 0, DISP_H - 1);
  // rx, ry are now in the panel's own portrait frame; turn them into the
  // frame of the rotation the user picked (quarter turns clockwise).
  switch (appliedRot) {
    case 1: x = ry; y = DISP_W - 1 - rx; break;
    case 2: x = DISP_W - 1 - rx; y = DISP_H - 1 - ry; break;
    case 3: x = DISP_H - 1 - ry; y = rx; break;
    default: x = rx; y = ry; break;
  }
  dbgX = x;
  dbgY = y;
  dbgAt = millis();
  return true;
}

uint32_t lastTouch = 0;
bool saverOn = false;
bool swallowTouch = false;  // the touch that woke the screensaver is ignored until the finger lifts
bool saverWakeReq = false;
int32_t lastX = 0, lastY = 0;

void touchCb(lv_indev_t*, lv_indev_data_t* data) {
  int32_t x, y;
  if (touchRead(x, y)) {
    lastX = x;
    lastY = y;
    if (saverOn) {
      saverWakeReq = true;  // gui::loop() leaves the screensaver
      swallowTouch = true;
    }
    if (millis() - lastTouch > 1000) {
      if (!saverOn) backlight::wake(15000);
    }
    lastTouch = millis();
    data->state = swallowTouch ? LV_INDEV_STATE_RELEASED : LV_INDEV_STATE_PRESSED;
  } else {
    swallowTouch = false;
    data->state = LV_INDEV_STATE_RELEASED;
  }
  data->point.x = lastX;
  data->point.y = lastY;
}

void flushCb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  const int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
  tft.startWrite();
  tft.pushImage(a->x1, a->y1, w, h, (lgfx::rgb565_t*)px);
  tft.endWrite();
  lv_display_flush_ready(d);
}

// ---------------------------------------------------------------------------
// Small helpers
void setText(lv_obj_t* l, const String& s) {
  const char* cur = lv_label_get_text(l);
  if (!cur || strcmp(cur, s.c_str()) != 0) lv_label_set_text(l, s.c_str());
}

lv_obj_t* newScreen() {
  lv_obj_t* s = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(s, lv_color_hex(C_BG), 0);
  lv_obj_set_style_text_color(s, lv_color_hex(C_TEXT), 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}

lv_obj_t* card(lv_obj_t* parent, int x, int y, int w, int h) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_set_pos(c, x, y);
  lv_obj_set_size(c, w, h);
  lv_obj_set_style_bg_color(c, lv_color_hex(C_CARD), 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_radius(c, 10, 0);
  lv_obj_set_style_pad_all(c, 4, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}

lv_obj_t* button(lv_obj_t* parent, const char* text, lv_event_cb_t cb, void* user = nullptr) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, text);
  lv_obj_center(l);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  return b;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font = &lv_font_montserrat_14,
                uint32_t color = C_TEXT) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_label_set_text(l, text);
  return l;
}

// Even left and right margins for the text in a dialog (title, text and buttons).
void tidyDialog(lv_obj_t* mb) {
  lv_obj_t* parts[] = {lv_msgbox_get_header(mb), lv_msgbox_get_content(mb), lv_msgbox_get_footer(mb)};
  for (lv_obj_t* o : parts) {
    if (!o) continue;
    lv_obj_set_style_pad_left(o, 14, 0);
    lv_obj_set_style_pad_right(o, 14, 0);
  }
  lv_obj_t* content = lv_msgbox_get_content(mb);
  if (content) {
    const uint32_t n = lv_obj_get_child_count(content);
    for (uint32_t i = 0; i < n; i++) lv_obj_set_width(lv_obj_get_child(content, i), lv_pct(100));
  }
}

// Header with a back button and a title, for the secondary screens.
void backCb(lv_event_t*);
void header(lv_obj_t* scr, const char* title) {
  lv_obj_t* b = button(scr, LV_SYMBOL_LEFT, backCb);
  lv_obj_set_size(b, 44, 36);
  lv_obj_set_pos(b, 4, 4);
  lv_obj_t* t = label(scr, title, &lv_font_montserrat_18);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 10, 12);
}

// A scrolling column below the header.
lv_obj_t* column(lv_obj_t* scr) {
  lv_obj_t* c = lv_obj_create(scr);
  lv_obj_set_pos(c, 0, 44);
  lv_obj_set_size(c, scrW, scrH - 44);
  lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_pad_all(c, 6, 0);
  lv_obj_set_style_pad_row(c, 6, 0);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  return c;
}

// One row: text on the left, a widget on the right.
lv_obj_t* row(lv_obj_t* parent, const char* text, int h = 40) {
  lv_obj_t* r = lv_obj_create(parent);
  lv_obj_set_size(r, lv_pct(100), h);
  lv_obj_set_style_bg_color(r, lv_color_hex(C_CARD), 0);
  lv_obj_set_style_border_width(r, 0, 0);
  lv_obj_set_style_radius(r, 8, 0);
  lv_obj_set_style_pad_hor(r, 8, 0);
  lv_obj_set_style_pad_ver(r, 2, 0);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* l = label(r, text);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
  return r;
}

// ---------------------------------------------------------------------------
// Screens
lv_obj_t* scrHome = nullptr;
lv_obj_t* scrSettings = nullptr;
lv_obj_t* scrSched = nullptr;
lv_obj_t* scrDisplay = nullptr;
lv_obj_t* scrSystem = nullptr;
lv_obj_t* scrWireless = nullptr;
lv_obj_t* scrWifi = nullptr;
lv_obj_t* scrMatter = nullptr;
lv_obj_t* scrScan = nullptr;
lv_obj_t* scrPass = nullptr;
lv_obj_t* scrSaver = nullptr;
lv_obj_t *saverBox = nullptr, *lSaverClk = nullptr, *lSaverT = nullptr, *lSaverH = nullptr, *lSaverS = nullptr;
int saverX = 0, saverY = 0, saverDx = 1, saverDy = 1;
constexpr uint32_t C_SAVER = 0x3A424A;  // dim gray on black: low burn-in

void show(lv_obj_t* s) { lv_screen_load(s); }

void commitSetpoints();
// --- Screensaver ---------------------------------------------------------------
void buildSaver() {
  scrSaver = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(scrSaver, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(scrSaver, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(scrSaver, 0, 0);
  lv_obj_set_style_pad_all(scrSaver, 0, 0);
  lv_obj_remove_flag(scrSaver, LV_OBJ_FLAG_SCROLLABLE);
  saverBox = lv_obj_create(scrSaver);
  lv_obj_set_size(saverBox, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(saverBox, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(saverBox, 0, 0);
  lv_obj_set_style_pad_all(saverBox, 2, 0);
  lv_obj_set_style_pad_row(saverBox, 2, 0);
  lv_obj_set_flex_flow(saverBox, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(saverBox, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(saverBox, LV_OBJ_FLAG_SCROLLABLE);
  lSaverClk = label(saverBox, "", &lv_font_montserrat_24, C_SAVER);
  lSaverT = label(saverBox, "--", &lv_font_montserrat_48, C_SAVER);
  lSaverH = label(saverBox, "", &lv_font_montserrat_16, C_SAVER);
  lSaverS = label(saverBox, "", &lv_font_montserrat_16, C_SAVER);
}

void saverText() {
  thermo::Controller& c = app::ctl();
  String clk = "";  // local time, same 12/24 h convention as the Home screen; empty until the clock is set
  if (net::timeValid()) {
    time_t now = time(nullptr);
    struct tm tmv;
    localtime_r(&now, &tmv);
    char b[16];
    strftime(b, sizeof b, unitsF() ? "%I:%M %p" : "%H:%M", &tmv);
    clk = (unitsF() && b[0] == '0') ? String(b + 1) : String(b);
  }
  setText(lSaverClk, clk);
  String t = "--";
  if (c.hasReading() && !c.sensorFault()) {
    char b[12];
    const float d = toDisp(c.temperature());
    if (unitsF()) snprintf(b, sizeof b, "%d", (int)lroundf(d));
    else snprintf(b, sizeof b, "%.1f", roundf(d * 10) / 10);
    t = String(b) + (unitsF() ? "°F" : "°C");
  }
  setText(lSaverT, t);
  const float rh = app::humidity();
  setText(lSaverH, isnan(rh) ? String("") : String((int)lroundf(rh)) + "% humidity");
  const thermo::Outputs o = c.outputs();
  String st = thermo::systemState(o);
  if (o.g && (o.y || o.w)) st += " + Fan";
  setText(lSaverS, st);
  lv_obj_update_layout(saverBox);
}

// Pure position step used by the saver: moves one pixel step and bounces off the edges.
void saverStep() {
  lv_obj_update_layout(saverBox);
  const int w = lv_obj_get_width(saverBox), h = lv_obj_get_height(saverBox);
  const int maxX = std::max(0, scrW - w), maxY = std::max(0, scrH - h);
  saverX += saverDx * 2;
  saverY += saverDy;
  if (saverX <= 0) { saverX = 0; saverDx = 1; }
  if (saverX >= maxX) { saverX = maxX; saverDx = -1; }
  if (saverY <= 0) { saverY = 0; saverDy = 1; }
  if (saverY >= maxY) { saverY = maxY; saverDy = -1; }
  lv_obj_set_pos(saverBox, saverX, saverY);
}

void saverStart() {
  commitSetpoints();
  lv_obj_clean(lv_layer_top());  // close any open dialog
  saverText();
  lv_obj_update_layout(saverBox);
  const int maxX = std::max(1, (int)(scrW - lv_obj_get_width(saverBox))), maxY = std::max(1, (int)(scrH - lv_obj_get_height(saverBox)));
  saverX = (int)(esp_random() % maxX);
  saverY = (int)(esp_random() % maxY);
  saverDx = (esp_random() & 1) ? 1 : -1;
  saverDy = (esp_random() & 1) ? 1 : -1;
  lv_obj_set_pos(saverBox, saverX, saverY);
  saverOn = true;
  swallowTouch = false;
  show(scrSaver);
  backlight::wake(0);
  backlight::setCap(app::cfg().screensaverBright);
  Serial.println("[gui] Screensaver on");
}

void saverStop() {
  if (!saverOn) return;
  saverOn = false;
  backlight::setCap(0);
  backlight::wake(15000);
  lv_indev_reset(nullptr, nullptr);
  show(scrHome);
  lastTouch = millis();
  Serial.println("[gui] Screensaver off");
}

// --- Home -------------------------------------------------------------------
lv_obj_t *lRouter, *lRouterSig, *lRouterBase, *lTime, *lWifi, *lUpd, *lMatterIco, *lHa, *lTemp, *lUnit, *lHum, *lAction, *lHeatVal, *lCoolVal, *cardHeat, *cardCool;
lv_obj_t *modeBm, *btnFan, *lFan, *btnAway, *lAway;
float pendHeat = NAN, pendCool = NAN;
uint32_t lastTap = 0;
bool mapHasHeat = true;

const char* mapHeat[] = {"Off", "Cool", "Heat", "Auto", "Fan", ""};
const Mode modesHeat[] = {Mode::Off, Mode::Cool, Mode::Heat, Mode::Auto, Mode::FanOnly};
const char* mapCool[] = {"Off", "Cool", "Fan", ""};
const Mode modesCool[] = {Mode::Off, Mode::Cool, Mode::FanOnly};

float shownHeat() { return isnan(pendHeat) ? app::ctl().heatSetpoint() : pendHeat; }
float shownCool() { return isnan(pendCool) ? app::ctl().coolSetpoint() : pendCool; }

// -1/+1 on heat (user data 0/1) or cool (2/3). Keeps the heat-cool gap the
// same way the controller does, so the numbers don't jump after saving.
void setpointCb(lv_event_t* e) {
  const intptr_t id = (intptr_t)lv_event_get_user_data(e);
  const int dir = (id & 1) ? 1 : -1;
  const float gap = app::cfg().deadbandC;
  float h = shownHeat(), c = shownCool();
  if (id < 2) {
    h = constrain(stepSet(h, dir), MIN_C, MAX_C - gap);
    if (c - h < gap - 0.01f) c = h + gap;
  } else {
    c = constrain(stepSet(c, dir), MIN_C + gap, MAX_C);
    if (c - h < gap - 0.01f) h = c - gap;
  }
  pendHeat = h;
  pendCool = c;
  lastTap = millis();
  setText(lHeatVal, fmtSet(h));
  setText(lCoolVal, fmtSet(c));
}

void commitSetpoints() {
  if (isnan(pendHeat) && isnan(pendCool)) return;
  const float h = pendHeat, c = pendCool;
  pendHeat = pendCool = NAN;
  // Apply in the order that never squeezes the gap: raising -> cool first.
  if (!isnan(c) && c > app::ctl().coolSetpoint()) {
    app::setCoolSetpointC(c);
    if (!isnan(h)) app::setHeatSetpointC(h);
  } else {
    if (!isnan(h)) app::setHeatSetpointC(h);
    if (!isnan(c)) app::setCoolSetpointC(c);
  }
}

void modeCb(lv_event_t* e) {
  lv_obj_t* bm = (lv_obj_t*)lv_event_get_target(e);
  const uint32_t i = lv_buttonmatrix_get_selected_button(bm);
  if (i == LV_BUTTONMATRIX_BUTTON_NONE) return;
  const Mode m = mapHasHeat ? (i < 5 ? modesHeat[i] : Mode::Off) : (i < 3 ? modesCool[i] : Mode::Off);
  commitSetpoints();
  app::setMode(m);
}

void fanCb(lv_event_t*) { app::setFanAlwaysOn(!app::ctl().fanAlwaysOn()); }
void awayCb(lv_event_t*) { schedule::setAway(!schedule::away()); }
void openSettingsCb(lv_event_t*);
void openSystemCb(lv_event_t*);

bool landscape() { return appliedRot & 1; }

lv_obj_t* setpointCard(lv_obj_t* scr, int x, int y, int w, int h, const char* title, uint32_t color, intptr_t base,
                       lv_obj_t** val) {
  lv_obj_t* c = card(scr, x, y, w, h);
  if (landscape()) {
    lv_obj_t* t = label(c, title, &lv_font_montserrat_14, color);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 0);
    *val = label(c, "--", &lv_font_montserrat_24);
    lv_obj_align(*val, LV_ALIGN_CENTER, 0, 10);
    lv_obj_t* minus = button(c, LV_SYMBOL_MINUS, setpointCb, (void*)base);
    lv_obj_set_size(minus, 40, 36);
    lv_obj_align(minus, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t* plus = button(c, LV_SYMBOL_PLUS, setpointCb, (void*)(base + 1));
    lv_obj_set_size(plus, 40, 36);
    lv_obj_align(plus, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(minus, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(plus, lv_color_hex(color), 0);
    return c;
  }
  lv_obj_t* t = label(c, title, &lv_font_montserrat_14, color);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 0);
  *val = label(c, "--", &lv_font_montserrat_24);
  lv_obj_align(*val, LV_ALIGN_TOP_MID, 0, 18);
  lv_obj_t* minus = button(c, LV_SYMBOL_MINUS, setpointCb, (void*)base);
  lv_obj_set_size(minus, 48, 36);
  lv_obj_align(minus, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t* plus = button(c, LV_SYMBOL_PLUS, setpointCb, (void*)(base + 1));
  lv_obj_set_size(plus, 48, 36);
  lv_obj_align(plus, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_obj_set_style_bg_color(minus, lv_color_hex(color), 0);
  lv_obj_set_style_bg_color(plus, lv_color_hex(color), 0);
  return c;
}

// Tint the MQTT logo (dot + arcs) with one colour.
void setMqttIcon(uint32_t c) {
  for (uint32_t i = 0; i < lv_obj_get_child_count(lHa); i++) {
    lv_obj_t* o = lv_obj_get_child(lHa, i);
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_arc_color(o, lv_color_hex(c), LV_PART_INDICATOR);
  }
}

void buildHome() {
  scrHome = newScreen();
  lTime = label(scrHome, "", &lv_font_montserrat_14, C_DIM);
  lv_obj_set_pos(lTime, 8, 6);
  // Status icons, top right: [update] [Wi-Fi] [Matter] [MQTT]
  lv_obj_t* icons = lv_obj_create(scrHome);
  lv_obj_remove_style_all(icons);
  lv_obj_set_size(icons, LV_SIZE_CONTENT, 22);
  lv_obj_align(icons, LV_ALIGN_TOP_RIGHT, -6, 4);
  lv_obj_set_flex_flow(icons, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(icons, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(icons, 10, 0);
  lv_obj_remove_flag(icons, LV_OBJ_FLAG_SCROLLABLE);
  lUpd = label(icons, LV_SYMBOL_DOWNLOAD, &lv_font_montserrat_14, C_WARN);
  lv_obj_add_flag(lUpd, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(lUpd, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_ext_click_area(lUpd, 12);
  lv_obj_add_event_cb(lUpd, openSystemCb, LV_EVENT_CLICKED, nullptr);
  lWifi = label(icons, LV_SYMBOL_WIFI, &lv_font_montserrat_14, C_DIM);
  // Setup hotspot up: a router (box with two antennas) with a Wi-Fi signal above it.
  lRouter = lv_obj_create(icons);
  lv_obj_remove_style_all(lRouter);
  lv_obj_set_size(lRouter, 18, 15);
  lv_obj_remove_flag(lRouter, LV_OBJ_FLAG_SCROLLABLE);
  lRouterSig = label(lRouter, LV_SYMBOL_WIFI, &lv_font_montserrat_12, C_OK);
  lv_obj_align(lRouterSig, LV_ALIGN_TOP_MID, 0, -3);
  lRouterBase = lv_obj_create(lRouter);
  lv_obj_remove_style_all(lRouterBase);
  lv_obj_set_size(lRouterBase, 18, 5);
  lv_obj_align(lRouterBase, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(lRouterBase, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(lRouterBase, lv_color_hex(C_OK), 0);
  lv_obj_set_style_radius(lRouterBase, 2, 0);
  for (int i = 0; i < 2; i++) {  // antennas
    lv_obj_t* a = lv_obj_create(lRouter);
    lv_obj_remove_style_all(a);
    lv_obj_set_size(a, 2, 3);
    lv_obj_align(a, LV_ALIGN_BOTTOM_LEFT, i ? 13 : 3, -5);
    lv_obj_set_style_bg_opa(a, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(a, lv_color_hex(C_OK), 0);
  }
  lv_obj_add_flag(lRouter, LV_OBJ_FLAG_HIDDEN);
  lMatterIco = label(icons, "M", &lv_font_montserrat_14, C_DIM);  // Matter
  // MQTT: the broadcast logo (a dot with two arcs radiating up and right).
  lHa = lv_obj_create(icons);
  lv_obj_remove_style_all(lHa);
  lv_obj_set_size(lHa, 16, 16);
  lv_obj_remove_flag(lHa, LV_OBJ_FLAG_SCROLLABLE);
  {
    lv_obj_t* dot = lv_obj_create(lHa);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 4, 4);
    lv_obj_align(dot, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    for (int i = 0; i < 2; i++) {
      int d = i ? 26 : 16;  // arc diameter; the arcs share the dot as their centre
      lv_obj_t* a = lv_arc_create(lHa);
      lv_obj_remove_style(a, nullptr, LV_PART_KNOB);
      lv_obj_remove_flag(a, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
      lv_obj_set_size(a, d, d);
      lv_obj_align(a, LV_ALIGN_BOTTOM_LEFT, 2 - d / 2, d / 2 - 2);
      lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, 0);
      lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
      lv_obj_set_style_arc_width(a, 2, LV_PART_MAIN);
      lv_obj_set_style_arc_width(a, 2, LV_PART_INDICATOR);
      lv_arc_set_bg_angles(a, 270, 360);
      lv_arc_set_range(a, 0, 100);
      lv_arc_set_value(a, 100);
    }
  }
  setMqttIcon(C_DIM);

  // Landscape: temperature, humidity and status are one centred group in the open area left of the
  // setpoint cards, between the status bar and the Fan/Away row.
  lv_obj_t* tparent = scrHome;
  lv_obj_t* trow = nullptr;
  if (landscape()) {
    lv_obj_t* grp = lv_obj_create(scrHome);
    lv_obj_remove_style_all(grp);
    lv_obj_set_size(grp, 172, 122);
    lv_obj_set_pos(grp, 0, 28);
    lv_obj_remove_flag(grp, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(grp, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(grp, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(grp, 2, 0);
    trow = lv_obj_create(grp);
    lv_obj_remove_style_all(trow);
    lv_obj_set_size(trow, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_remove_flag(trow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(trow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(trow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(trow, 2, 0);
    tparent = grp;
  }
  lTemp = label(trow ? trow : scrHome, "--", &lv_font_montserrat_48);
  if (!landscape()) lv_obj_align(lTemp, LV_ALIGN_TOP_MID, -8, 26);
  lUnit = label(trow ? trow : scrHome, "°F", &lv_font_montserrat_18, C_DIM);
  if (landscape()) lv_obj_set_style_translate_y(lUnit, 4, 0);
  else lv_obj_align_to(lUnit, lTemp, LV_ALIGN_OUT_RIGHT_TOP, 2, 4);
  lHum = label(tparent, "", &lv_font_montserrat_14, C_DIM);
  if (!landscape()) lv_obj_align(lHum, LV_ALIGN_TOP_MID, 0, 82);
  lAction = label(tparent, "", &lv_font_montserrat_16);
  lv_obj_set_style_text_align(lAction, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(lAction, landscape() ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_SCROLL_CIRCULAR);
  if (landscape()) {
    lv_obj_set_width(lAction, 164);
  } else {
    lv_obj_set_width(lAction, scrW - 8);
    lv_obj_align(lAction, LV_ALIGN_TOP_MID, 0, 106);
  }

  if (landscape()) {
    cardHeat = setpointCard(scrHome, 176, 28, 140, 80, "HEAT TO", C_HEAT, 0, &lHeatVal);
    cardCool = setpointCard(scrHome, 176, 112, 140, 80, "COOL TO", C_COOL, 2, &lCoolVal);
  } else {
    cardHeat = setpointCard(scrHome, 4, 136, 114, 92, "HEAT TO", C_HEAT, 0, &lHeatVal);
    cardCool = setpointCard(scrHome, 122, 136, 114, 92, "COOL TO", C_COOL, 2, &lCoolVal);
  }

  modeBm = lv_buttonmatrix_create(scrHome);
  lv_obj_set_pos(modeBm, 4, landscape() ? 198 : 234);
  lv_obj_set_size(modeBm, landscape() ? 256 : scrW - 8, 40);
  lv_obj_set_style_pad_all(modeBm, 2, 0);
  lv_obj_set_style_pad_column(modeBm, 3, 0);
  lv_obj_set_style_bg_color(modeBm, lv_color_hex(C_CARD), 0);
  lv_obj_set_style_border_width(modeBm, 0, 0);
  lv_obj_set_style_text_font(modeBm, &lv_font_montserrat_14, LV_PART_ITEMS);
  mapHasHeat = app::cfg().heatEnabled;
  lv_buttonmatrix_set_map(modeBm, mapHasHeat ? mapHeat : mapCool);
  lv_buttonmatrix_set_button_ctrl_all(modeBm, LV_BUTTONMATRIX_CTRL_CHECKABLE);
  lv_buttonmatrix_set_one_checked(modeBm, true);
  lv_obj_add_event_cb(modeBm, modeCb, LV_EVENT_VALUE_CHANGED, nullptr);

  btnFan = button(scrHome, "Fan: Auto", fanCb);
  lv_obj_set_size(btnFan, landscape() ? 84 : 92, 38);
  lv_obj_set_pos(btnFan, 4, landscape() ? 154 : 278);
  lFan = lv_obj_get_child(btnFan, 0);
  btnAway = button(scrHome, "Away", awayCb);
  lv_obj_set_size(btnAway, landscape() ? 76 : 80, 38);
  lv_obj_set_pos(btnAway, landscape() ? 92 : 100, landscape() ? 154 : 278);
  lAway = lv_obj_get_child(btnAway, 0);
  lv_obj_t* gear = button(scrHome, LV_SYMBOL_SETTINGS, openSettingsCb);
  lv_obj_set_size(gear, 52, 38);
  if (landscape()) lv_obj_set_pos(gear, 264, 198);
  else lv_obj_set_pos(gear, 184, 278);
}

static String actionTextBase(uint32_t& color);

// Test mode (serial console) is always shown, with its time left.
String actionText(uint32_t& color) {
  String s = actionTextBase(color);
  if (app::testActive()) {
    const uint32_t left = app::testLeftS();
    char b[24];
    snprintf(b, sizeof b, "TEST %u:%02u  ", (unsigned)(left / 60), (unsigned)(left % 60));
    s = String(b) + s;
    color = C_WARN;
  }
  return s;
}

static String actionTextBase(uint32_t& color) {
  thermo::Controller& c = app::ctl();
  color = C_DIM;
  if (c.sensorFault()) {
    color = C_BAD;
    return LV_SYMBOL_WARNING " Sensor fault - system off";
  }
  if (app::inMaintenance()) {
    color = C_WARN;
    return updater::stageNum() == 2 ? "Updating firmware " + String(updater::percent()) + "%" : String("Updating firmware...");
  }
  const thermo::Outputs o = c.outputs();
  String s;
  if (c.freezeProtecting()) {
    color = C_HEAT;
    s = "Freeze protection - heating";
  } else if (o.y) {
    color = C_COOL;
    s = "Cooling";
  } else if (o.w) {
    color = C_HEAT;
    s = "Heating";
  } else if (o.g) {
    s = "Fan running";
  } else if (c.mode() == Mode::Off) {
    s = "System off";
  } else {
    const uint32_t lock = c.lockoutRemainingMs(millis());
    if (lock > 0 && c.call() != thermo::Call::None) {
      char b[40];
      snprintf(b, sizeof b, "Waiting %u:%02u (compressor rest)", (unsigned)(lock / 60000),
               (unsigned)((lock / 1000) % 60));
      s = b;
    } else {
      s = "Idle";
    }
  }
  if (c.longRunAlert()) {
    color = C_WARN;
    s += "  " LV_SYMBOL_WARNING " Long run";
  }
  if (stats::filterDue(app::cfg().filterHours)) {
    if (color == C_DIM) color = C_WARN;
    s += "  " LV_SYMBOL_WARNING " Change filter";
  }
  return s;
}

void refreshHome() {
  thermo::Controller& c = app::ctl();
  // Clock
  if (net::timeValid()) {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    char b[16];
    if (unitsF()) strftime(b, sizeof b, "%I:%M %p", &t);  // US users get 12 h
    else strftime(b, sizeof b, "%H:%M", &t);
    setText(lTime, b[0] == '0' ? String(b + 1) : String(b));
  } else {
    setText(lTime, "");
  }
  {
    // Wi-Fi symbol whenever Wi-Fi is on (green when connected, gray when not).
    // Router symbol only while the setup hotspot is up (green).
    if (app::cfg().wifiOn) {
      lv_obj_remove_flag(lWifi, LV_OBJ_FLAG_HIDDEN);
      lv_obj_set_style_text_color(lWifi, lv_color_hex(net::connected() ? C_OK : C_DIM), 0);
    } else {
      lv_obj_add_flag(lWifi, LV_OBJ_FLAG_HIDDEN);
    }
    if (net::apActive()) {
      lv_obj_remove_flag(lRouter, LV_OBJ_FLAG_HIDDEN);
      const lv_color_t c = lv_color_hex(C_OK);
      lv_obj_set_style_text_color(lRouterSig, c, 0);
      for (uint32_t i = 0; i < lv_obj_get_child_count(lRouter); i++) {
        lv_obj_t* o = lv_obj_get_child(lRouter, i);
        if (o != lRouterSig) lv_obj_set_style_bg_color(o, c, 0);
      }
    } else {
      lv_obj_add_flag(lRouter, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (updater::available()) lv_obj_remove_flag(lUpd, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(lUpd, LV_OBJ_FLAG_HIDDEN);
  // Matter: green when paired, dim when not.
  if (app::matterEnabled()) lv_obj_set_style_text_color(lMatterIco, lv_color_hex(app::matterCommissioned() ? C_OK : C_DIM), 0);
  else lv_obj_add_flag(lMatterIco, LV_OBJ_FLAG_HIDDEN);
  // Home Assistant over MQTT: hidden when MQTT is off, green/red for connected.
  if (app::cfg().mqttEnabled) {
    lv_obj_remove_flag(lHa, LV_OBJ_FLAG_HIDDEN);
    setMqttIcon(mqtt::connected() ? C_OK : C_BAD);
  } else {
    lv_obj_add_flag(lHa, LV_OBJ_FLAG_HIDDEN);
  }

  // Temperature
  if (c.hasReading() && !c.sensorFault()) {
    char b[12];
    const float d = toDisp(c.temperature());
    if (unitsF()) snprintf(b, sizeof b, "%d", (int)lroundf(d));
    else snprintf(b, sizeof b, "%.1f", roundf(d * 10) / 10);
    setText(lTemp, b);
  } else {
    setText(lTemp, "--");
  }
  setText(lUnit, unitsF() ? "°F" : "°C");
  if (!landscape()) lv_obj_align_to(lUnit, lTemp, LV_ALIGN_OUT_RIGHT_TOP, 2, 4);
  const float rh = app::humidity();
  setText(lHum, isnan(rh) ? String("") : String((int)lroundf(rh)) + "% humidity");

  uint32_t col;
  const String act = actionText(col);
  setText(lAction, act);
  lv_obj_set_style_text_color(lAction, lv_color_hex(col), 0);

  // Setpoints: only the ones the current mode uses look active.
  if (isnan(pendHeat)) setText(lHeatVal, fmtSet(c.heatSetpoint()));
  if (isnan(pendCool)) setText(lCoolVal, fmtSet(c.coolSetpoint()));
  const Mode m = c.mode();
  const bool heatOn = app::cfg().heatEnabled;
  if (heatOn) lv_obj_remove_flag(cardHeat, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(cardHeat, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_opa(cardHeat, (m == Mode::Heat || m == Mode::Auto) ? LV_OPA_COVER : LV_OPA_50, 0);
  lv_obj_set_style_opa(cardCool, (m == Mode::Cool || m == Mode::Auto) ? LV_OPA_COVER : LV_OPA_50, 0);

  // Mode buttons
  if (heatOn != mapHasHeat) {
    mapHasHeat = heatOn;
    lv_buttonmatrix_set_map(modeBm, mapHasHeat ? mapHeat : mapCool);
    lv_buttonmatrix_set_button_ctrl_all(modeBm, LV_BUTTONMATRIX_CTRL_CHECKABLE);
  }
  const Mode* list = mapHasHeat ? modesHeat : modesCool;
  const uint32_t n = mapHasHeat ? 5 : 3;
  for (uint32_t i = 0; i < n; i++) {
    const bool want = list[i] == m;
    if (want != lv_buttonmatrix_has_button_ctrl(modeBm, i, LV_BUTTONMATRIX_CTRL_CHECKED)) {
      if (want) lv_buttonmatrix_set_button_ctrl(modeBm, i, LV_BUTTONMATRIX_CTRL_CHECKED);
      else lv_buttonmatrix_clear_button_ctrl(modeBm, i, LV_BUTTONMATRIX_CTRL_CHECKED);
    }
  }

  const bool fanOn = c.fanAlwaysOn();
  setText(lFan, fanOn ? "Fan: On" : "Fan: Auto");
  lv_obj_set_style_bg_color(btnFan, lv_color_hex(fanOn ? C_OK : 0x37414B), 0);
  const bool away = schedule::away();
  lv_obj_set_style_bg_color(btnAway, lv_color_hex(away ? C_WARN : 0x37414B), 0);
  setText(lAway, away ? "Away: On" : "Away");
}

// --- Settings -----------------------------------------------------------------
lv_obj_t *lRotBtn, *lSaverBtn, *lSaverBrBtn;
lv_obj_t *swAuto, *slMin, *slMax, *slSens, *lMinVal, *lMaxVal, *lSensVal;
lv_obj_t *swSched, *holdBm, *swUnits, *slDay, *slNight, *lDayVal, *lNightVal, *lInfo, *lMatterBtn;
lv_obj_t *lMenuIp, *lSchedLine, *lUpdStatus, *barUpd, *btnUpdCheck, *btnUpdInstall;

const char* holdMap[] = {"Follow", "Next", "Perm", ""};

void schedCb(lv_event_t* e) {
  app::cfg().scheduleEnabled = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
  app::configChanged();
}
void autoBrightCb(lv_event_t* e) {
  app::cfg().lightSensor = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
  app::configChanged();
}
void unitsCb(lv_event_t* e) {
  app::cfg().unitsF = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
  app::configChanged();
}
void holdCb(lv_event_t* e) {
  const uint32_t i = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
  if (i <= 2) schedule::setHold((schedule::Hold)i);
}
void brightMoveCb(lv_event_t* e) {
  lv_obj_t* s = (lv_obj_t*)lv_event_get_target(e);
  lv_obj_t* l = s == slDay ? lDayVal : s == slNight ? lNightVal : s == slMin ? lMinVal : s == slMax ? lMaxVal : lSensVal;
  setText(l, String(lv_slider_get_value(s)) + (s == slSens ? "" : "%"));
}
void brightDoneCb(lv_event_t* e) {
  lv_obj_t* s = (lv_obj_t*)lv_event_get_target(e);
  const uint8_t v = (uint8_t)lv_slider_get_value(s);
  AppConfig& c = app::cfg();
  if (s == slDay) c.dayBrightness = v;
  else if (s == slNight) c.nightBrightness = v;
  else if (s == slMin) {
    c.minBrightness = v;
    if (c.maxBrightness < v) c.maxBrightness = v;
  } else if (s == slMax) {
    c.maxBrightness = v;
    if (c.minBrightness > v) c.minBrightness = v;
  } else c.lightSensitivity = v;
  app::configChanged();
}
void openWifiCb(lv_event_t*);
void openWirelessCb(lv_event_t*);
void openMatterCb(lv_event_t*);
void rebootCb(lv_event_t*) {
  lv_obj_t* mb = lv_msgbox_create(nullptr);
  lv_msgbox_add_title(mb, "Restart?");
  lv_msgbox_add_text(mb, "The thermostat restarts. Heating and cooling pause for a few minutes.");
  lv_obj_t* yes = lv_msgbox_add_footer_button(mb, "Restart");
  lv_obj_add_event_cb(yes, [](lv_event_t*) { app::requestReboot(300); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* no = lv_msgbox_add_footer_button(mb, "Cancel");
  lv_obj_add_event_cb(
      no, [](lv_event_t* ev) { lv_msgbox_close((lv_obj_t*)lv_event_get_user_data(ev)); }, LV_EVENT_CLICKED, mb);
  tidyDialog(mb);
  lv_obj_set_width(mb, scrW - 20);
}

lv_obj_t* brightRow(lv_obj_t* col, const char* text, lv_obj_t** slider, lv_obj_t** val) {
  lv_obj_t* r = row(col, text, 58);
  lv_obj_t* l = lv_obj_get_child(r, 0);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 2);
  *val = label(r, "", &lv_font_montserrat_14, C_DIM);
  lv_obj_align(*val, LV_ALIGN_TOP_RIGHT, 0, 2);
  *slider = lv_slider_create(r);
  lv_slider_set_range(*slider, 5, 100);
  lv_obj_set_size(*slider, lv_pct(92), 10);
  lv_obj_align(*slider, LV_ALIGN_BOTTOM_MID, 0, -8);
  lv_obj_add_event_cb(*slider, brightMoveCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(*slider, brightDoneCb, LV_EVENT_RELEASED, nullptr);
  return r;
}

void openSchedCb(lv_event_t*);
void openDisplayCb(lv_event_t*);

lv_obj_t* menuButton(lv_obj_t* col, const char* text, lv_event_cb_t cb) {
  lv_obj_t* b = button(col, text, cb);
  lv_obj_set_size(b, lv_pct(100), 44);
  lv_obj_t* l = lv_obj_get_child(b, 0);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 4, 0);
  lv_obj_t* arrow = label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, C_DIM);
  lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(C_CARD), 0);
  return b;
}

// Settings menu: one button per section, like the web page's sections.
void buildSettings() {
  scrSettings = newScreen();
  header(scrSettings, "Settings");
  lv_obj_t* col = column(scrSettings);
  menuButton(col, LV_SYMBOL_LIST "  Schedule & hold", openSchedCb);
  menuButton(col, LV_SYMBOL_IMAGE "  Display", openDisplayCb);
  menuButton(col, LV_SYMBOL_WIFI "  Wi-Fi networks", openWifiCb);
  menuButton(col, LV_SYMBOL_EYE_CLOSE "  Wireless & security", openWirelessCb);
  if (app::matterEnabled()) menuButton(col, LV_SYMBOL_SHUFFLE "  Matter pairing", openMatterCb);
  menuButton(col, LV_SYMBOL_SETTINGS "  System & updates", openSystemCb);
  lv_obj_t* hint = label(col, "More settings on the web page:", &lv_font_montserrat_12, C_DIM);
  lv_obj_set_width(hint, lv_pct(100));
  lMenuIp = label(col, "", &lv_font_montserrat_14, C_TEXT);
  lv_obj_set_width(lMenuIp, lv_pct(100));
  lv_label_set_long_mode(lMenuIp, LV_LABEL_LONG_WRAP);
}

void buildSched() {
  scrSched = newScreen();
  header(scrSched, "Schedule");
  lv_obj_t* col = column(scrSched);
  lv_obj_t* r = row(col, "Follow the schedule");
  swSched = lv_switch_create(r);
  lv_obj_align(swSched, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_add_event_cb(swSched, schedCb, LV_EVENT_VALUE_CHANGED, nullptr);

  r = row(col, "Hold", 76);
  lv_obj_align(lv_obj_get_child(r, 0), LV_ALIGN_TOP_LEFT, 0, 2);
  holdBm = lv_buttonmatrix_create(r);
  lv_buttonmatrix_set_map(holdBm, holdMap);
  lv_buttonmatrix_set_button_ctrl_all(holdBm, LV_BUTTONMATRIX_CTRL_CHECKABLE);
  lv_buttonmatrix_set_one_checked(holdBm, true);
  lv_obj_set_size(holdBm, lv_pct(100), 44);
  lv_obj_align(holdBm, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_pad_all(holdBm, 2, 0);
  lv_obj_set_style_bg_opa(holdBm, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(holdBm, 0, 0);
  lv_obj_add_event_cb(holdBm, holdCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_t* h = label(col, "Follow: schedule runs.  Next: your change lasts until the next period.  Perm: keeps your setpoints.",
                      &lv_font_montserrat_12, C_DIM);
  lv_obj_set_width(h, lv_pct(100));
  lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
  lSchedLine = label(col, "", &lv_font_montserrat_14, C_TEXT);
  lv_obj_set_width(lSchedLine, lv_pct(100));
  lv_label_set_long_mode(lSchedLine, LV_LABEL_LONG_WRAP);
}

void refreshSettings();
void buildDisplay() {
  scrDisplay = newScreen();
  header(scrDisplay, "Display");
  lv_obj_t* col = column(scrDisplay);
  // Same groups, in the same order, as Settings > Display on the web page.
  label(col, "Screen", &lv_font_montserrat_12, C_DIM);
  lv_obj_t* r = row(col, "Show °F (off = °C)");
  swUnits = lv_switch_create(r);
  lv_obj_align(swUnits, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_add_event_cb(swUnits, unitsCb, LV_EVENT_VALUE_CHANGED, nullptr);
  r = row(col, "Rotate screen");
  lv_obj_t* rb = button(r, "", [](lv_event_t*) {
    app::cfg().rotation = (app::cfg().rotation + 1) & 3;
    app::configChanged();  // gui::loop() turns the screen
  });
  lv_obj_set_size(rb, 84, 32);
  lv_obj_align(rb, LV_ALIGN_RIGHT_MID, 6, 0);
  lRotBtn = lv_obj_get_child(rb, 0);
  lv_label_set_text(lRotBtn, (String(appliedRot * 90) + LV_SYMBOL_REFRESH).c_str());
  r = row(col, "Screensaver");
  lv_obj_t* sb = button(r, "", [](lv_event_t*) {
    static const uint16_t opts[] = {0, 1, 2, 5, 10, 15, 30, 60};
    uint16_t cur = app::cfg().screensaverMin;
    size_t i = 0;
    while (i < sizeof opts / sizeof *opts && opts[i] <= cur) i++;  // next larger option, wrapping to Off
    app::cfg().screensaverMin = opts[i % (sizeof opts / sizeof *opts)];
    app::configChanged();
    refreshSettings();
  });
  lv_obj_set_size(sb, 84, 32);
  lv_obj_align(sb, LV_ALIGN_RIGHT_MID, 6, 0);
  lSaverBtn = lv_obj_get_child(sb, 0);
  r = row(col, "Screensaver brightness");
  lv_obj_t* bb = button(r, "", [](lv_event_t*) {
    static const uint8_t opts[] = {1, 2, 5, 8, 15, 25, 50, 100};
    uint8_t cur = app::cfg().screensaverBright;
    size_t i = 0;
    while (i < sizeof opts / sizeof *opts && opts[i] <= cur) i++;  // next larger preset, wrapping to the lowest
    app::cfg().screensaverBright = opts[i % (sizeof opts / sizeof *opts)];
    app::configChanged();
    refreshSettings();
  });
  lv_obj_set_size(bb, 84, 32);
  lv_obj_align(bb, LV_ALIGN_RIGHT_MID, 6, 0);
  lSaverBrBtn = lv_obj_get_child(bb, 0);
  label(col, "Brightness", &lv_font_montserrat_12, C_DIM);
  brightRow(col, "Day brightness", &slDay, &lDayVal);
  brightRow(col, "Night brightness", &slNight, &lNightVal);
  label(col, "Auto-brightness (light sensor)", &lv_font_montserrat_12, C_DIM);
  r = row(col, "Auto-brightness");
  swAuto = lv_switch_create(r);
  lv_obj_align(swAuto, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_add_event_cb(swAuto, autoBrightCb, LV_EVENT_VALUE_CHANGED, nullptr);
  brightRow(col, "Auto: minimum", &slMin, &lMinVal);
  brightRow(col, "Auto: maximum", &slMax, &lMaxVal);
  brightRow(col, "Auto: sensitivity", &slSens, &lSensVal);
  lv_slider_set_range(slSens, 0, 100);
  lv_obj_t* h = label(col, "Auto-brightness follows the light sensor; day and night brightness apply when it is off. Day and night start times are set on the web page.", &lv_font_montserrat_12, C_DIM);
  lv_obj_set_width(h, lv_pct(100));
  lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
}

// System: version, network, firmware update (check + install), restart.
void updCheckCb(lv_event_t*) { updater::requestCheck(); }
void updInstallCb(lv_event_t*) {
  lv_obj_t* mb = lv_msgbox_create(nullptr);
  lv_msgbox_add_title(mb, "Install update?");
  lv_msgbox_add_text(mb, ("Version " + updater::latestVersion() +
                          " downloads and installs. Heating and cooling stop until it restarts, about a minute.")
                             .c_str());
  lv_obj_t* yes = lv_msgbox_add_footer_button(mb, "Install");
  lv_obj_add_event_cb(
      yes,
      [](lv_event_t* ev) {
        updater::requestInstall();
        lv_msgbox_close((lv_obj_t*)lv_event_get_user_data(ev));
      },
      LV_EVENT_CLICKED, mb);
  lv_obj_t* no = lv_msgbox_add_footer_button(mb, "Cancel");
  lv_obj_add_event_cb(
      no, [](lv_event_t* ev) { lv_msgbox_close((lv_obj_t*)lv_event_get_user_data(ev)); }, LV_EVENT_CLICKED, mb);
  tidyDialog(mb);
  lv_obj_set_width(mb, scrW - 20);
}

void buildSystem() {
  scrSystem = newScreen();
  header(scrSystem, "System");
  lv_obj_t* col = column(scrSystem);
  lv_obj_t* t = label(col, "Firmware update", &lv_font_montserrat_16, C_TEXT);
  (void)t;
  lUpdStatus = label(col, "", &lv_font_montserrat_14, C_DIM);
  lv_obj_set_width(lUpdStatus, lv_pct(100));
  lv_label_set_long_mode(lUpdStatus, LV_LABEL_LONG_WRAP);
  barUpd = lv_bar_create(col);
  lv_obj_set_size(barUpd, lv_pct(100), 12);
  lv_bar_set_range(barUpd, 0, 100);
  lv_obj_set_style_bg_color(barUpd, lv_color_hex(0x333333), 0);
  lv_obj_set_style_bg_color(barUpd, lv_color_hex(C_OK), LV_PART_INDICATOR);
  lv_obj_add_flag(barUpd, LV_OBJ_FLAG_HIDDEN);
  btnUpdCheck = button(col, LV_SYMBOL_REFRESH "  Check for update", updCheckCb);
  lv_obj_set_size(btnUpdCheck, lv_pct(100), 40);
  btnUpdInstall = button(col, LV_SYMBOL_DOWNLOAD "  Install update", updInstallCb);
  lv_obj_set_size(btnUpdInstall, lv_pct(100), 40);
  lv_obj_set_style_bg_color(btnUpdInstall, lv_color_hex(C_OK), 0);
  lv_obj_add_flag(btnUpdInstall, LV_OBJ_FLAG_HIDDEN);

  lInfo = label(col, "", &lv_font_montserrat_12, C_DIM);
  lv_obj_set_width(lInfo, lv_pct(100));
  lv_label_set_long_mode(lInfo, LV_LABEL_LONG_WRAP);

  lv_obj_t* b = button(col, LV_SYMBOL_POWER "  Restart", rebootCb);
  lv_obj_set_size(b, lv_pct(100), 40);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x5A2A2A), 0);
}

void refreshSettings() {
  const AppConfig& cfg = app::cfg();
  auto setSw = [](lv_obj_t* sw, bool on) {
    if (on != lv_obj_has_state(sw, LV_STATE_CHECKED)) {
      if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
      else lv_obj_remove_state(sw, LV_STATE_CHECKED);
    }
  };
  lv_obj_t* s = lv_screen_active();
  if (s == scrSettings) {
    setText(lMenuIp, net::connected() ? "http://" + net::ip() : net::apActive() ? "Hotspot " + net::apSsid() + ", http://192.168.4.1\nClients connected: " + String(net::apClients()) : String("(Wi-Fi not connected)"));
  } else if (s == scrSched) {
    setSw(swSched, cfg.scheduleEnabled);
    const uint32_t h = (uint32_t)schedule::hold();
    if (!lv_buttonmatrix_has_button_ctrl(holdBm, h, LV_BUTTONMATRIX_CTRL_CHECKED))
      lv_buttonmatrix_set_button_ctrl(holdBm, h, LV_BUTTONMATRIX_CTRL_CHECKED);
    JsonDocument d;
    schedule::stateJson(d.to<JsonObject>());
    String line;
    if (!cfg.scheduleEnabled) line = "Schedule is off. Periods are set on the web page.";
    else if (!net::timeValid()) line = "Waiting for the clock (needs Wi-Fi).";
    else {
      if (d["period"].is<const char*>()) line = String("Now: ") + (d["period"] | "") + "\n";
      if (d["next"].is<const char*>()) {
        const int m = d["nextStartMin"] | 0;
        char b[48];
        snprintf(b, sizeof b, "Next: %s at %d:%02d%s", (const char*)(d["next"] | ""), m / 60, m % 60,
                 (d["nextTomorrow"] | false) ? " tomorrow" : "");
        line += b;
      }
      if (d["away"] | false) line += "\nAway is on.";
    }
    setText(lSchedLine, line);
  } else if (s == scrDisplay) {
    setSw(swUnits, cfg.unitsF);
    setText(lSaverBtn, cfg.screensaverMin ? String(cfg.screensaverMin) + " min" : String("Off"));
    setText(lSaverBrBtn, String(cfg.screensaverBright) + "%");
    setSw(swAuto, cfg.lightSensor);
    auto syncSlider = [](lv_obj_t* sl, lv_obj_t* lab, int v, const char* unit) {
      if (lv_obj_has_state(sl, LV_STATE_PRESSED)) return;
      lv_slider_set_value(sl, v, LV_ANIM_OFF);
      setText(lab, String(v) + unit);
    };
    syncSlider(slMin, lMinVal, cfg.minBrightness, "%");
    syncSlider(slMax, lMaxVal, cfg.maxBrightness, "%");
    syncSlider(slSens, lSensVal, cfg.lightSensitivity, "");
    // Don't fight a finger that is dragging a slider.
    if (!lv_obj_has_state(slDay, LV_STATE_PRESSED)) {
      lv_slider_set_value(slDay, cfg.dayBrightness, LV_ANIM_OFF);
      setText(lDayVal, String(cfg.dayBrightness) + "%");
    }
    if (!lv_obj_has_state(slNight, LV_STATE_PRESSED)) {
      lv_slider_set_value(slNight, cfg.nightBrightness, LV_ANIM_OFF);
      setText(lNightVal, String(cfg.nightBrightness) + "%");
    }
  } else if (s == scrSystem) {
    const bool busy = updater::isBusy();
    String st = String("Installed: ") + FW_VERSION + "\n" + updater::statusText();
    const String prog = updater::progressText();
    if (prog.length()) st += "\n" + prog;
    setText(lUpdStatus, st);
    const int stg = updater::stageNum();
    if (stg >= 2 && stg <= 4) {
      lv_obj_remove_flag(barUpd, LV_OBJ_FLAG_HIDDEN);
      lv_bar_set_value(barUpd, stg == 2 ? updater::percent() : 100, LV_ANIM_OFF);
    } else {
      lv_obj_add_flag(barUpd, LV_OBJ_FLAG_HIDDEN);
    }
    if (updater::available() && !busy) {
      lv_obj_remove_flag(btnUpdInstall, LV_OBJ_FLAG_HIDDEN);
      setText(lv_obj_get_child(btnUpdInstall, 0), String(LV_SYMBOL_DOWNLOAD "  Install ") + updater::latestVersion());
    } else {
      lv_obj_add_flag(btnUpdInstall, LV_OBJ_FLAG_HIDDEN);
    }
    if (busy) lv_obj_add_state(btnUpdCheck, LV_STATE_DISABLED);
    else lv_obj_remove_state(btnUpdCheck, LV_STATE_DISABLED);

    String info = String("Board: ") + board::get().name + "\n";
    if (net::connected()) info += "Wi-Fi " + net::ssid() + "  " + net::ip() + "\n";
    else if (net::apActive()) info += "Setup hotspot " + net::apSsid() + "  192.168.4.1\n";
    else info += "Wi-Fi not connected\n";
    info += "Name " + cfg.hostname;
    if (app::matterEnabled()) info += app::matterCommissioned() ? "\nMatter: paired" : "\nMatter: not paired";
    if (cfg.mqttEnabled) info += mqtt::connected() ? "\nMQTT: connected" : "\nMQTT: not connected";
    info += String("\nBuild ") + FW_COMMIT;
    setText(lInfo, info);
  }
}

// --- Wi-Fi ----------------------------------------------------------------------
lv_obj_t* wifiList = nullptr;
lv_obj_t* scanList = nullptr;
lv_obj_t* scanStatus = nullptr;
bool scanning = false;
uint32_t scanStarted = 0;
String chosenSsid;
lv_obj_t* passTa = nullptr;
lv_obj_t* passTitle = nullptr;

void rebuildWifiList();

void deleteNetCb(lv_event_t* e) {
  lv_obj_t* btn = (lv_obj_t*)lv_event_get_target(e);
  const String ssid = lv_list_get_button_text(wifiList, btn);
  lv_obj_t* mb = lv_msgbox_create(nullptr);
  lv_msgbox_add_title(mb, "Forget network?");
  lv_msgbox_add_text(mb, ssid.c_str());
  static String pending;
  pending = ssid;
  lv_obj_t* yes = lv_msgbox_add_footer_button(mb, "Forget");
  lv_obj_add_event_cb(
      yes,
      [](lv_event_t* ev) {
        settings::removeWifi(app::cfg(), pending);
        app::configChanged();
        lv_msgbox_close((lv_obj_t*)lv_event_get_user_data(ev));
        rebuildWifiList();
      },
      LV_EVENT_CLICKED, mb);
  lv_obj_t* no = lv_msgbox_add_footer_button(mb, "Cancel");
  lv_obj_add_event_cb(
      no, [](lv_event_t* ev) { lv_msgbox_close((lv_obj_t*)lv_event_get_user_data(ev)); }, LV_EVENT_CLICKED, mb);
  tidyDialog(mb);
  lv_obj_set_width(mb, scrW - 20);
}

void startScanCb(lv_event_t*) {
  lv_obj_clean(scanList);
  setText(scanStatus, "Scanning...");
  scanning = true;
  scanStarted = millis();
  String dummy;
  net::scanResults(dummy);  // starts the scan
  show(scrScan);
}

void rebuildWifiList() {
  lv_obj_clean(wifiList);
  lv_list_add_text(wifiList, "Saved (tap to forget)");
  if (app::cfg().wifi.empty()) lv_list_add_text(wifiList, "none");
  for (const WifiNetwork& n : app::cfg().wifi) {
    lv_obj_t* b = lv_list_add_button(wifiList, LV_SYMBOL_WIFI, n.ssid.c_str());
    lv_obj_add_event_cb(b, deleteNetCb, LV_EVENT_CLICKED, nullptr);
  }
  lv_obj_t* add = lv_list_add_button(wifiList, LV_SYMBOL_PLUS, "Add a network");
  lv_obj_add_event_cb(add, startScanCb, LV_EVENT_CLICKED, nullptr);
  if (!net::wifiSwitchedOff() && app::cfg().apOn) {
    lv_obj_t* hs = lv_list_add_button(wifiList, LV_SYMBOL_REFRESH,
                                      net::apActive() ? "Setup hotspot is on" : "Start setup hotspot (10 min)");
    lv_obj_add_event_cb(
        hs, [](lv_event_t*) { net::restartAp(); rebuildWifiList(); }, LV_EVENT_CLICKED, nullptr);
  }
}

void buildWifi() {
  scrWifi = newScreen();
  header(scrWifi, "Wi-Fi");
  wifiList = lv_list_create(scrWifi);
  lv_obj_set_pos(wifiList, 4, 46);
  lv_obj_set_size(wifiList, scrW - 8, scrH - 50);
}

void pickNetCb(lv_event_t* e) {
  lv_obj_t* btn = (lv_obj_t*)lv_event_get_target(e);
  chosenSsid = lv_list_get_button_text(scanList, btn);
  lv_label_set_text(passTitle, chosenSsid.c_str());
  lv_textarea_set_text(passTa, "");
  show(scrPass);
}

void buildScan() {
  scrScan = newScreen();
  header(scrScan, "Pick a network");
  scanStatus = label(scrScan, "", &lv_font_montserrat_12, C_DIM);
  lv_obj_set_pos(scanStatus, 8, 46);
  scanList = lv_list_create(scrScan);
  lv_obj_set_pos(scanList, 4, 64);
  lv_obj_set_size(scanList, scrW - 8, scrH - 68);
}

void pollScan() {
  if (!scanning) return;
  String json;
  if (!net::scanResults(json)) {
    if (millis() - scanStarted > 20000) {
      scanning = false;
      setText(scanStatus, "Scan failed. Go back and try again.");
    }
    return;
  }
  scanning = false;
  JsonDocument d;
  deserializeJson(d, json);
  JsonArray a = d.as<JsonArray>();
  setText(scanStatus, a.size() ? "Tap your network" : "No networks found");
  for (JsonObject n : a) {
    const char* ssid = n["ssid"] | "";
    if (!*ssid) continue;
    const int rssi = n["rssi"] | -100;
    lv_obj_t* b = lv_list_add_button(scanList, n["secure"].as<bool>() ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_WIFI, ssid);
    lv_obj_add_event_cb(b, pickNetCb, LV_EVENT_CLICKED, nullptr);
    lv_obj_set_style_text_color(b, lv_color_hex(rssi > -65 ? C_TEXT : C_DIM), 0);
  }
}

void passReadyCb(lv_event_t*) {
  const String pass = lv_textarea_get_text(passTa);
  String err;
  if (!settings::upsertWifi(app::cfg(), chosenSsid, &pass, err)) {
    lv_obj_t* mb = lv_msgbox_create(nullptr);
    lv_msgbox_add_title(mb, "Not saved");
    lv_msgbox_add_text(mb, err.c_str());
    lv_msgbox_add_close_button(mb);
    tidyDialog(mb);
    lv_obj_set_width(mb, scrW - 20);
    return;
  }
  app::configChanged();  // the Wi-Fi manager starts over with the new list
  rebuildWifiList();
  show(scrWifi);
}

void buildPass() {
  scrPass = newScreen();
  header(scrPass, "Password");
  passTitle = label(scrPass, "", &lv_font_montserrat_14, C_DIM);
  lv_obj_set_pos(passTitle, 8, 46);
  passTa = lv_textarea_create(scrPass);
  lv_textarea_set_one_line(passTa, true);
  lv_textarea_set_password_mode(passTa, false);  // it's your own wall; easier to type correctly
  lv_textarea_set_max_length(passTa, 63);
  lv_obj_set_pos(passTa, 4, 66);
  lv_obj_set_size(passTa, scrW - 8, 40);
  lv_obj_t* kb = lv_keyboard_create(scrPass);
  lv_obj_set_size(kb, scrW, scrH - 112);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(kb, passTa);
  lv_obj_add_event_cb(kb, passReadyCb, LV_EVENT_READY, nullptr);
  lv_obj_add_event_cb(
      kb, [](lv_event_t*) { show(scrWifi); }, LV_EVENT_CANCEL, nullptr);
}

// --- Matter -------------------------------------------------------------------
lv_obj_t *qr = nullptr, *lMatter = nullptr;

void buildMatter() {
  scrMatter = newScreen();
  header(scrMatter, "Matter");
  qr = lv_qrcode_create(scrMatter);
  lv_qrcode_set_size(qr, 150);
  lv_qrcode_set_dark_color(qr, lv_color_black());
  lv_qrcode_set_light_color(qr, lv_color_white());
  lv_obj_set_style_border_color(qr, lv_color_white(), 0);
  lv_obj_set_style_border_width(qr, 6, 0);
  if (landscape()) lv_obj_align(qr, LV_ALIGN_TOP_LEFT, 12, 56);
  else lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 52);
  lMatter = label(scrMatter, "", &lv_font_montserrat_14);
  lv_label_set_long_mode(lMatter, LV_LABEL_LONG_WRAP);
  if (landscape()) {
    lv_obj_set_width(lMatter, scrW - 190);
    lv_obj_set_pos(lMatter, 180, 70);
  } else {
    lv_obj_set_width(lMatter, scrW - 16);
    lv_obj_set_style_text_align(lMatter, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(lMatter, LV_ALIGN_TOP_MID, 0, 222);
  }
}

void refreshMatter() {
  if (app::matterCommissioned()) {
    lv_obj_add_flag(qr, LV_OBJ_FLAG_HIDDEN);
    setText(lMatter, "Paired with a Matter controller.\n\nTo pair again, remove it in your app or use "
                     "System > Matter on the web page.");
    return;
  }
  lv_obj_remove_flag(qr, LV_OBJ_FLAG_HIDDEN);
  // The core gives a link to a QR page; the QR payload is its data= part.
  String url = app::matterQrUrl();
  const int i = url.indexOf("data=");
  String payload = i >= 0 ? url.substring(i + 5) : url;
  payload.replace("%3A", ":");
  payload.replace("%3a", ":");
  static String lastPayload;
  if (payload != lastPayload) {
    lastPayload = payload;
    lv_qrcode_update(qr, payload.c_str(), payload.length());
  }
  setText(lMatter, "Scan in Apple Home, Google Home or Home Assistant.\nCode: " + app::matterPairingCode());
}

// --- Wireless & security --------------------------------------------------------
struct WItem {
  const char* name;
  bool AppConfig::*field;
  bool needsWifi;       // greyed out while Wi-Fi is off (keeps its value)
  bool restarts;        // applied by a restart
  const char* warning;  // extra line in the "switch off?" dialog
};
const WItem W_ITEMS[] = {
    {"Wi-Fi", &AppConfig::wifiOn, false, true,
     "All network services stop: web page, MQTT, Matter, clock sync and updates."},
    {"Setup hotspot", &AppConfig::apOn, true, false,
     "Without it, the thermostat can only be set up from this screen or the USB cable."},
    {"Bluetooth", &AppConfig::bleOn, false, true, "Matter pairing by Bluetooth stops working."},
    {"Matter", &AppConfig::matterOn, true, true, "Apple Home, Google Home and similar apps lose the thermostat."},
    {"Web page", &AppConfig::webOn, true, true,
     "The web page, its setup hotspot page and firmware upload stop. Settings are then changed here."},
    {"MQTT", &AppConfig::mqttEnabled, true, false, nullptr},
    {"mDNS name", &AppConfig::mdnsOn, true, true, nullptr},
    {"Update check", &AppConfig::updateCheck, true, false, nullptr},
    {"Clock sync (NTP)", &AppConfig::ntpOn, true, true, "The clock and the schedule need it."},
    {"Serial setup (USB)", &AppConfig::improvOn, false, true, nullptr},
};
constexpr int W_N = sizeof(W_ITEMS) / sizeof(W_ITEMS[0]);
lv_obj_t* wSw[W_N];

void applyWireless(int i, bool on) {
  app::cfg().*(W_ITEMS[i].field) = on;
  app::configChanged();  // restarts by itself when a boot-time feature changed
}

void wirelessCb(lv_event_t* e) {
  lv_obj_t* sw = (lv_obj_t*)lv_event_get_target(e);
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  const bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
  if (on) {
    applyWireless(i, true);
    return;
  }
  // Switching off: put the switch back until the person confirms.
  lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_t* mb = lv_msgbox_create(nullptr);
  lv_msgbox_add_title(mb, (String("Turn off ") + W_ITEMS[i].name + "?").c_str());
  String msg = W_ITEMS[i].warning ? String(W_ITEMS[i].warning) + "\n" : String();
  msg += W_ITEMS[i].restarts ? "The thermostat restarts. You can turn it back on here at any time." : "You can turn it back on here at any time.";
  lv_msgbox_add_text(mb, msg.c_str());
  lv_obj_t* yes = lv_msgbox_add_footer_button(mb, "Turn off");
  lv_obj_add_event_cb(
      yes,
      [](lv_event_t* ev) {
        lv_obj_t* box = (lv_obj_t*)lv_event_get_user_data(ev);
        const int k = (int)(intptr_t)lv_obj_get_user_data(box);
        lv_obj_remove_state(wSw[k], LV_STATE_CHECKED);
        applyWireless(k, false);
        lv_msgbox_close(box);
      },
      LV_EVENT_CLICKED, mb);
  lv_obj_set_user_data(mb, (void*)(intptr_t)i);
  lv_obj_t* no = lv_msgbox_add_footer_button(mb, "Cancel");
  lv_obj_add_event_cb(
      no, [](lv_event_t* ev) { lv_msgbox_close((lv_obj_t*)lv_event_get_user_data(ev)); }, LV_EVENT_CLICKED, mb);
  tidyDialog(mb);
  lv_obj_set_width(mb, scrW - 20);
}

void reqPwCb(lv_event_t* e) {
  const bool on = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
  if (on && app::cfg().adminPassword.isEmpty()) {
    lv_obj_remove_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
    lv_obj_t* mb = lv_msgbox_create(nullptr);
    lv_msgbox_add_title(mb, "Set a password first");
    lv_msgbox_add_text(mb, "Set a web page password on the web page (Settings > Security), then turn this on.");
    lv_msgbox_add_close_button(mb);
    tidyDialog(mb);
    lv_obj_set_width(mb, scrW - 20);
    return;
  }
  app::cfg().requirePw = on;
  app::configChanged();
}

lv_obj_t* wReqPw = nullptr;

// Keep a row's text clear of the switch on the right.
void capLabel(lv_obj_t* r) {
  lv_obj_t* l = lv_obj_get_child(r, 0);
  lv_obj_set_width(l, scrW - 12 - 16 - 70);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
}

void buildWireless() {
  scrWireless = newScreen();
  header(scrWireless, "Wireless");
  lv_obj_t* col = column(scrWireless);
  for (int i = 0; i < W_N; i++) {
    lv_obj_t* r = row(col, W_ITEMS[i].name);
    capLabel(r);
    wSw[i] = lv_switch_create(r);
    lv_obj_align(wSw[i], LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(wSw[i], wirelessCb, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)i);
  }
  lv_obj_t* r = row(col, "Web password needed");
  capLabel(r);
  wReqPw = lv_switch_create(r);
  lv_obj_align(wReqPw, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_add_event_cb(wReqPw, reqPwCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_t* hint = label(col, "Wi-Fi off turns off every network service below it; their own settings are kept. Changes to Wi-Fi, Bluetooth, Matter, web page, mDNS, clock sync and serial setup restart the thermostat. Serial command \"radios on\" also turns everything back on.",
                         &lv_font_montserrat_12, C_DIM);
  lv_obj_set_width(hint, lv_pct(100));
  lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
}

void refreshWireless() {
  const AppConfig& cfg = app::cfg();
  auto setSw = [](lv_obj_t* sw, bool on) {
    if (on != lv_obj_has_state(sw, LV_STATE_CHECKED)) {
      if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
      else lv_obj_remove_state(sw, LV_STATE_CHECKED);
    }
  };
  for (int i = 0; i < W_N; i++) {
    setSw(wSw[i], cfg.*(W_ITEMS[i].field));
    if (W_ITEMS[i].needsWifi && !cfg.wifiOn) lv_obj_add_state(wSw[i], LV_STATE_DISABLED);
    else lv_obj_remove_state(wSw[i], LV_STATE_DISABLED);
  }
  setSw(wReqPw, cfg.requirePw);
}

// --- Rotation -----------------------------------------------------------------
void buildAll() {
  buildHome();
  buildSettings();
  buildSched();
  buildDisplay();
  buildSystem();
  buildWifi();
  buildWireless();
  buildScan();
  buildPass();
  if (app::matterEnabled()) buildMatter();
  buildSaver();
}

// Turn the screen to cfg.rotation (set from the web page or the Display
// screen): every screen is rebuilt for the new shape, then we land back on the
// Display screen so the change can be undone with one more tap.
void applyRotation() {
  const uint8_t r = app::cfg().rotation & 3;
  if (r == appliedRot) return;
  if (saverOn) {
    saverOn = false;
    backlight::setCap(0);
  }
  commitSetpoints();
  lv_obj_clean(lv_layer_top());  // close any open dialog
  lv_indev_reset(nullptr, nullptr);  // forget whatever the finger was on
  lv_obj_t* tmp = newScreen();
  lv_screen_load(tmp);
  lv_obj_t** all[] = {&scrHome, &scrSettings, &scrSched, &scrDisplay, &scrSystem, &scrWireless, &scrWifi, &scrMatter, &scrScan, &scrPass, &scrSaver};
  for (lv_obj_t** o : all) {
    if (*o) lv_obj_delete(*o);
    *o = nullptr;
  }
  appliedRot = r;
  scrW = (r & 1) ? DISP_H : DISP_W;
  scrH = (r & 1) ? DISP_W : DISP_H;
  tft.setRotation((DISP_ROTATION + r) & 3);
  tft.fillScreen(TFT_BLACK);
  lv_display_set_resolution(disp, scrW, scrH);
  buildAll();
  lv_screen_load(scrDisplay);
  refreshHome();
  refreshSettings();
  lv_obj_delete(tmp);
  lv_obj_invalidate(scrDisplay);
  lastTouch = millis();
  Serial.printf("[gui] Rotated to %u degrees\r\n", r * 90);
}

// --- Navigation -----------------------------------------------------------------
void refreshSettingsFor(lv_obj_t* scr);
void backCb(lv_event_t*) {
  lv_obj_t* s = lv_screen_active();
  if (s == scrScan || s == scrPass) show(scrWifi);
  else if (s == scrWifi || s == scrMatter || s == scrSched || s == scrDisplay || s == scrSystem || s == scrWireless) {
    refreshSettingsFor(scrSettings);
  }
  else show(scrHome);
}
void refreshSettingsFor(lv_obj_t* scr) {
  show(scr);
  refreshSettings();
}
void openSettingsCb(lv_event_t*) {
  commitSetpoints();
  refreshSettingsFor(scrSettings);
}
void openSchedCb(lv_event_t*) { refreshSettingsFor(scrSched); }
void openDisplayCb(lv_event_t*) { refreshSettingsFor(scrDisplay); }
void openSystemCb(lv_event_t*) {
  commitSetpoints();
  refreshSettingsFor(scrSystem);
}
void openWirelessCb(lv_event_t*) {
  refreshWireless();
  show(scrWireless);
}
void openWifiCb(lv_event_t*) {
  rebuildWifiList();
  show(scrWifi);
}
void openMatterCb(lv_event_t*) {
  refreshMatter();
  show(scrMatter);
}

}  // namespace

// ---------------------------------------------------------------------------
#if BOOT_SPLASH
extern const uint8_t splashPortrait[] asm("_binary_assets_boot_portrait_rgb565_start");
extern const uint8_t splashLandscape[] asm("_binary_assets_boot_landscape_rgb565_start");
#endif

// Boot photo: raw RGB565 embedded in flash (assets/, regenerate with
// scripts/make_boot_image.py), drawn straight to the panel before LVGL starts.
// Called early in setup() so it shows while Wi-Fi/Matter start; begin() keeps
// it up until SPLASH_MS after it appeared. Relays are already initialised.
void splash() {
#if BOOT_SPLASH
  if (!tftReady) {
    tft.init();
    tftReady = true;
  }
  const uint8_t r = app::cfg().rotation & 3;
  tft.setRotation((DISP_ROTATION + r) & 3);
  tft.fillScreen(TFT_BLACK);
  const bool land = r & 1;
  const int w = land ? DISP_H : DISP_W, h = land ? DISP_W : DISP_H;
  const uint8_t* src = land ? splashLandscape : splashPortrait;
  uint16_t row[DISP_H];
  tft.startWrite();
  for (int y = 0; y < h; y++) {
    memcpy(row, src + (size_t)y * w * 2, (size_t)w * 2);
    tft.pushImage(0, y, w, 1, (lgfx::rgb565_t*)row);
  }
  tft.endWrite();
  splashUntil = millis() + BOOT_SPLASH_MS;
  if (splashUntil == 0) splashUntil = 1;
#endif
}

void begin() {
  if (!tftReady) {
    tft.init();
    tftReady = true;
  }
  appliedRot = app::cfg().rotation & 3;
  scrW = (appliedRot & 1) ? DISP_H : DISP_W;
  scrH = (appliedRot & 1) ? DISP_W : DISP_H;
  tft.setRotation((DISP_ROTATION + appliedRot) & 3);
  if (!splashUntil) tft.fillScreen(TFT_BLACK);  // else the boot photo stays
  touchBegin();

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return (uint32_t)millis(); });
  disp = lv_display_create(scrW, scrH);
  const size_t bufBytes = DISP_H * BUF_LINES * sizeof(uint16_t);
  drawBuf = (uint8_t*)heap_caps_malloc(bufBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  lv_display_set_buffers(disp, drawBuf, nullptr, bufBytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flushCb);
  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);

  lv_theme_t* th = lv_theme_default_init(disp, lv_color_hex(C_COOL), lv_color_hex(C_HEAT), true,
                                         &lv_font_montserrat_14);
  lv_display_set_theme(disp, th);

  buildAll();
  refreshHome();
  // Leave the boot photo up for its full time (usually Matter start-up has
  // already taken longer than that).
  while (splashUntil && (int32_t)(splashUntil - millis()) > 0) delay(10);
  show(scrHome);
  Serial.println("[gui] Touchscreen ready");
}

bool touchInfo(int& rawX, int& rawY, int& x, int& y, uint32_t& ageMs, uint8_t& rotation) {
  if (!dbgAt) return false;
  rawX = dbgRawX;
  rawY = dbgRawY;
  x = dbgX;
  y = dbgY;
  ageMs = millis() - dbgAt;
  rotation = appliedRot;
  return true;
}

void loop(uint32_t now) {
  if (!disp) return;  // no screen on this board
  // Collected setpoint taps are saved once the finger stops.
  if ((!isnan(pendHeat) || !isnan(pendCool)) && now - lastTap >= COMMIT_MS) commitSetpoints();

  static uint32_t lastRefresh = 0;
  if (now - lastRefresh >= 500) {
    lastRefresh = now;
    lv_obj_t* s = lv_screen_active();
    if (s == scrHome) refreshHome();
    else if (s == scrSettings || s == scrSched || s == scrDisplay || s == scrSystem) refreshSettings();
    else if (s == scrMatter) refreshMatter();
    else if (s == scrWireless) refreshWireless();
    // Forgotten on another screen: go home (except while typing a password).
    if (s != scrHome && s != scrPass && s != scrSaver && now - lastTouch > IDLE_HOME_MS) show(scrHome);
  }
  pollScan();
  applyRotation();
  // Screensaver: starts after the idle time, any touch leaves it again.
  if (saverWakeReq) {
    saverWakeReq = false;
    saverStop();
  } else if (saverOn) {
    static uint32_t lastMove = 0, lastTxt = 0;
    if (now - lastMove >= 100) {
      lastMove = now;
      saverStep();
    }
    if (now - lastTxt >= 2000) {
      lastTxt = now;
      saverText();
    }
  } else if (app::cfg().screensaverMin && now - lastTouch > (uint32_t)app::cfg().screensaverMin * 60000UL) {
    saverStart();
  }
  lv_timer_handler();
}

}  // namespace gui

#endif  // USE_GUI
