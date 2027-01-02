// SPDX-License-Identifier: GPL-3.0-or-later
// The main loop: scan, debounce, send. Nothing in it waits for the PC, the
// radio or the web page. Serial protocol: docs/protocol.md.
#pragma once

#include <stdlib.h>

#include "config.h"
#include "ffb_engine.h"
#include "finder.h"
#include "link_ble.h"
#include "link_usb.h"
#include "schema.h"
#include "txbuffer.h"

#if defined(FS_PLATFORM_ESP32)
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#endif

namespace fs165 {

static const uint32_t SCAN_US = 500;  // 2000 scans a second

enum : uint8_t {
  STATUS_FAULT = 1,      // the shift registers do not answer
  STATUS_FINDING = 2,    // looking for the pins
  STATUS_CONNECTED = 4,  // Bluetooth connected
  STATUS_READY = 8,      // Bluetooth paired and listening
  STATUS_USB = 16,       // wired and in use
};

#if defined(FS_PLATFORM_HOST)
// Stands in for the PC in tests.
struct HostLink {
  bool up = true;
  uint32_t refuse = 0;  // refuse this many sends
  std::vector<uint32_t> got;  // buttons 1 to 32
  std::vector<Report> reports;
  void begin() {}
  void poll() {}
  bool ready() { return up; }
  bool send(const Report& r) {
    if (refuse) {
      refuse--;
      return false;
    }
    uint32_t v;
    memcpy(&v, r.bytes, 4);
    got.push_back(v);
    reports.push_back(r);
    return true;
  }
};
#endif

class App {
 public:
  void setup() {
#if FS_HAS_USB
    usb_.begin();
#endif
#if defined(FS_PLATFORM_ESP32) && ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);  // never wait for a PC that is not reading
#endif
    Serial.begin(115200);
    loadConfig(cfg_);
    now_.clear();
    queued_.clear();
    touched_.clear();
    startScanning();
#if FS_HAS_FFB
    ffb_.begin(cfg_);
#endif
#if FS_HAS_BLE && FS_HAS_USB
    // Plugged into a PC: stay wired. Otherwise use Bluetooth.
    for (uint8_t i = 0; i < 150 && !usb_.ready(); i++) delay(10);
    if (!usb_.ready()) startBle();
#elif FS_HAS_BLE
    startBle();
#endif
#if defined(FS_PLATFORM_ESP32)
    tick_ = xSemaphoreCreateBinary();
    esp_timer_create_args_t args = {};
    args.callback = [](void* s) { xSemaphoreGive((SemaphoreHandle_t)s); };
    args.arg = tick_;
    args.name = "scan";
    esp_timer_handle_t timer;
    esp_timer_create(&args, &timer);
    esp_timer_start_periodic(timer, SCAN_US);
    enableLoopWDT();  // restart by itself if anything ever hangs
#endif
  }

  void loop() {
#if defined(FS_PLATFORM_ESP32)
    // Sleeping until the next scan leaves the processor to the radio.
    xSemaphoreTake(tick_, pdMS_TO_TICKS(20));
    const uint32_t nowUs = micros();
#else
    const uint32_t nowUs = micros();
#if FS_HAS_USB
    usb_.poll();
#endif
    if (nowUs - lastScanUs_ < SCAN_US) return;
#endif
    lastScanUs_ = nowUs;
    const uint32_t nowMs = millis();

    if (!cfg_.pinsKnown)
      find();
    else if (cfg_.chips)
      scan(nowMs);
    process(nowMs);
    deliver(nowMs);
#if FS_HAS_BLE
    if (bleOn_) ble_.poll(nowMs);
#endif
    readSerial(nowMs);
    stream(nowMs);
    dump();
    tx_.pump(Serial);
    const uint32_t took = micros() - nowUs;
    if (took > loopMaxUs_) loopMaxUs_ = took;
  }

  // Read-only access for the tests.
  const Config& config() const { return cfg_; }
  const Buttons& buttons() const { return now_; }
  const uint16_t* axes() const { return controls_.axes; }
  bool fault() const { return fault_; }
#if FS_HAS_FFB
  FfbEngine& ffb() { return ffb_; }
#endif
#if defined(FS_PLATFORM_HOST)
  HostLink host;
#endif

 private:
  static const uint16_t NO_READING = 0xFFFF;

  void startScanning() {
    debouncer_.reset();
    raw_.clear();
    before_.clear();
    fault_ = false;
    misses_ = 0;
    learning_ = false;
    settled_ = false;
#if FS_CAN_FIND
    finder_.stop();
#endif
    for (uint8_t i = 0; i < sizeof(PINS); i++) {  // let go of what was used before
#if FS_HAS_FFB
      if (cfg_.ffbEnable && ffbUsesPin(PINS[i])) continue;
#endif
      halClaim(PINS[i]);
      halInput(PINS[i], PULL_UP);
    }
#if FS_CAN_FIND
    if (!cfg_.pinsKnown)
      finder_.start(cfg_.controls);
    else
#endif
      chain_.begin(cfg_.pins, cfg_.chips);
    controls_.begin(cfg_.controls);
  }

  void find() {
#if FS_CAN_FIND
    Pins pins;
    uint8_t chips;
    if (!finder_.active()) return finder_.start(cfg_.controls);
    if (!finder_.step(pins, chips)) return;
    cfg_.pins = pins;
    cfg_.chips = chips;
    cfg_.pinsKnown = 1;
    saveConfig(cfg_);
    startScanning();
    // The button used for finding is probably still held, which is fine: idle
    // is the level most inputs share.
    pending_ |= SHOW_CONFIG;
#endif
  }

  void scan(uint32_t nowMs) {
    if (nowMs - aliveMs_ >= 250) {
      aliveMs_ = nowMs;
      if (chain_.alive()) {
        misses_ = 0;
        if (fault_) {
          fault_ = false;
          chain_.learnIdle();
        }
      } else if (!fault_ && ++misses_ >= 2) {
        fault_ = true;  // a loose wire must not press random buttons
      }
    }
    const uint8_t* v = chain_.scan();
    if (fault_)
      memset(raw_.b, 0, MAX_CHIPS);
    else if (!misses_)  // missed answers make the reading suspect: hold the last one
      memcpy(raw_.b, v, cfg_.chips);
  }

  void process(uint32_t nowMs) {
    controls_.readPins(raw_);
    if (settled_)
      for (uint8_t k = 0; k < sizeof(raw_.b); k++) touched_.b[k] |= raw_.b[k] ^ before_.b[k];
    settled_ = true;
    before_ = raw_;
    debouncer_.update(raw_, nowMs, cfg_.debounceMs);
    if (learning_)
      learn();
    else
      controls_.readAnalog((uint16_t)nowMs);
    controls_.update(raw_, debouncer_.state(), (uint16_t)nowMs, cfg_.tapMs, now_);
#if FS_HAS_FFB
    if (cfg_.ffbEnable) {
      // Same-board hardware clutch/throttle fallback when no external PC telemetry is active!
      if (!ffb_.simLive(nowMs)) {
        const int8_t cl = controls_.pedalPercent(PEDAL_ROLE_CLUTCH);
        const int8_t th = controls_.pedalPercent(PEDAL_ROLE_THROTTLE);
        if (cl >= 0 || th >= 0) {
          ffb_.setTelemetry(2000, 7000, (uint8_t)(cl >= 0 ? cl : 100), (uint8_t)(th >= 0 ? th : 0), 40, 1, 0, nowMs);
        }
      }
      ffb_.applyHidButtons(now_);
    }
#endif
#if FS_HAS_RIGLINK
    if (cfg_.rigLink && (uint32_t)(nowMs - rigLinkMs_) >= 20) {
      rigLinkMs_ = nowMs;
      sendRigLink();
    }
#endif
    if (!(now_ == queued_)) {
      queued_ = now_;
      outbox_.push(now_);
    }
  }

  // ---- learning: watch the free pins while someone moves a new control -----

  void learnStart() {
    learning_ = true;
    learnLow_ = learnTouched_ = 0;
    for (uint8_t i = 0; i < sizeof(PINS); i++)
      if (pinFree(PINS[i]) && !pinAnalog(PINS[i])) halInput(PINS[i], PULL_UP);
    // With a pull-up, an open pin reads high, a closed switch reads zero and a
    // pot reads something in between.
    for (uint8_t i = 0; i < sizeof(ADC_PINS); i++) {
      learnAnalog_[i] = NO_READING;
      learnBetween_[i] = 0;
      if (pinFree(ADC_PINS[i])) halAnalogBegin(ADC_PINS[i], true);
    }
    touched_.clear();
  }

  void learn() {
    uint32_t low = learnLow_;
    for (uint8_t i = 0; i < sizeof(PINS); i++) {
      const uint8_t p = PINS[i];
      if (pinAnalog(p) || !pinFree(p)) continue;
      const uint32_t mask = 1UL << i;
      low = halRead(p) ? low & ~mask : low | mask;
    }
    learnNext_ = (uint8_t)((learnNext_ + 1) % sizeof(ADC_PINS));
    const uint8_t p = ADC_PINS[learnNext_];
    if (pinFree(p)) {
      const uint16_t v = halAnalogRead(p);
      learnAnalog_[learnNext_] = v;
      // Steadily in between: a pot, so stop the pull-up from bending its reading.
      uint8_t& between = learnBetween_[learnNext_];
      if (between < 20) {
        between = v > 400 && v < 3700 ? (uint8_t)(between + 1) : 0;
        if (between == 20) halAnalogBegin(p, false);
      }
      for (uint8_t i = 0; i < sizeof(PINS); i++)
        if (PINS[i] == p) low = v < 400 ? low | 1UL << i : low & ~(1UL << i);
    }
    learnTouched_ |= low ^ learnLow_;
    learnLow_ = low;
  }

  bool pinFree(uint8_t p) const {
#if FS_HAS_FFB
    if (cfg_.ffbEnable && ffbUsesPin(p)) return false;
#endif
    if (cfg_.chips && (p == cfg_.pins.data || p == cfg_.pins.clk || p == cfg_.pins.load)) return false;
    for (uint8_t i = 0; i < MAX_CONTROLS; i++)
      if (usesPin(cfg_.controls[i], p)) return false;
    return true;
  }

  // ---- to the PC ----------------------------------------------------------

  enum Route : uint8_t { ROUTE_NONE, ROUTE_USB, ROUTE_BLE };

  Route route() {
#if defined(FS_PLATFORM_HOST)
    return host.ready() ? ROUTE_USB : ROUTE_NONE;
#endif
#if FS_HAS_USB
    if (usb_.ready()) return ROUTE_USB;
#endif
#if FS_HAS_BLE
    if (bleOn_ && ble_.ready()) return ROUTE_BLE;
#endif
    return ROUTE_NONE;
  }

  bool sendOn(Route r, const Report& v) {
#if defined(FS_PLATFORM_HOST)
    (void)r;
    return host.send(v);
#endif
#if FS_HAS_USB
    if (r == ROUTE_USB) return usb_.send(v);
#endif
#if FS_HAS_BLE
    if (r == ROUTE_BLE) return ble_.send(v);
#endif
    (void)r;
    return false;
  }

  // Axis movement alone waits its turn, so that a wobbling pot can never fill
  // the radio queue and hold up a button.
  uint8_t axisGapMs(Route r) const {
#if FS_HAS_BLE
    if (r == ROUTE_BLE) return (uint8_t)(ble_.interval() > 100 ? 125 : (ble_.interval() * 5 + 3) / 4);
#endif
    (void)r;
    return 1;
  }

  void deliver(uint32_t nowMs) {
    const Route now = route();
    if (now != route_) {
#if FS_HAS_BLE && FS_HAS_USB
      // Moving to the cable: let go of everything on the Bluetooth side.
      if (route_ == ROUTE_BLE && ble_.ready()) ble_.send(idleReport());
#endif
      route_ = now;
      outbox_.clear();
      outbox_.push(now_);  // a new listener gets the present, not the past
    }
#if FS_HAS_BLE && FS_HAS_USB
    if (now == ROUTE_NONE && !bleOn_) startBle();  // the cable was pulled
#endif
    if (now == ROUTE_NONE) return;
    Report r;
    while (!outbox_.empty()) {
      r.pack(outbox_.front(), controls_.axes);
      if (!sendOn(now, r)) return;  // busy: try again next scan
      outbox_.pop();
      sentAxes(nowMs);
    }
    if (nowMs - axesMs_ < axisGapMs(now) || !memcmp(axesSent_, controls_.axes, sizeof(axesSent_))) return;
    r.pack(now_, controls_.axes);
    if (sendOn(now, r)) sentAxes(nowMs);
  }

  void sentAxes(uint32_t nowMs) {
    memcpy(axesSent_, controls_.axes, sizeof(axesSent_));
    axesMs_ = nowMs;
    sent_++;
  }

  static Report idleReport() {
    Buttons none;
    none.clear();
    uint16_t middle[AXES];
    for (uint8_t i = 0; i < AXES; i++) middle[i] = AXIS_MID;
    Report r;
    r.pack(none, middle);
    return r;
  }

#if FS_HAS_BLE
  void startBle() {
    ble_.begin(cfg_.power, idleReport(), cfg_.name);
    bleOn_ = true;
  }
#endif

#if FS_HAS_RIGLINK
  void sendRigLink() {
#if FS_HAS_FFB
    if (cfg_.ffbEnable) return;  // FFB shifter receives on Serial1 RX (and reads same-board pedals directly)
#endif
    if (!rigLinkUp_) {
      Serial1.begin(115200);
      rigLinkUp_ = true;
    }
    const int8_t cl = controls_.pedalPercent(PEDAL_ROLE_CLUTCH);
    const int8_t th = controls_.pedalPercent(PEDAL_ROLE_THROTTLE);
    if (cl < 0 && th < 0) return;
    Serial1.print(F("sim 2000 7000 "));
    Serial1.print((int)(cl >= 0 ? cl : 100));
    Serial1.print(' ');
    Serial1.print((int)(th >= 0 ? th : 0));
    Serial1.print(F(" 40 1 0\n"));
  }
#endif

  // ---- serial -------------------------------------------------------------

  // Bits from SHOW_CONTROL up: one per control.
  enum : uint32_t { SHOW_HELLO = 1, SHOW_CONFIG = 2, SHOW_CONTROL = 4 };
  static const uint32_t SHOW_ALL = (SHOW_CONTROL << MAX_CONTROLS) - 1;

  void readSerial(uint32_t nowMs) {
    for (uint8_t budget = 32; budget && Serial.available() > 0; budget--) {
      const char ch = (char)Serial.read();
      lastRxMs_ = nowMs;
      if (ch == '\n' || ch == '\r') {
        const bool run = lineLen_ && !lineOverflow_;
        line_[lineLen_] = 0;
        lineLen_ = 0;
        lineOverflow_ = false;
        if (run) return execute(line_);
      } else if (lineLen_ < sizeof(line_) - 1) {
        line_[lineLen_++] = ch;
      } else {
        lineOverflow_ = true;
      }
    }
  }

  static char* token(char*& p) {
    while (*p == ' ') p++;
    if (!*p) return nullptr;
    char* start = p;
    while (*p && *p != ' ') p++;
    if (*p) *p++ = 0;
    return start;
  }

  static bool number(char*& p, long& out) {
    const char* t = token(p);
    if (!t) return false;
    char* end;
    out = strtol(t, &end, 10);
    return !*end && end != t && out >= -32768 && out <= 32767;
  }

  void reply(const __FlashStringHelper* type, const __FlashStringHelper* key, const __FlashStringHelper* value) {
    tx_.print(F("{\"t\":\""));
    tx_.print(type);
    tx_.print(F("\",\""));
    tx_.print(key);
    tx_.print(F("\":\""));
    tx_.print(value);
    tx_.print(F("\"}\n"));
  }
  void error(const __FlashStringHelper* message) { reply(F("err"), F("m"), message); }
  void done(const __FlashStringHelper* command) { reply(F("ok"), F("c"), command); }

  void execute(char* line) {
    char* p = line;
    const char* cmd = token(p);
    long v;
    if (!cmd) return;
    if (!strcmp_P(cmd, PSTR("ping"))) {
      // keeps the stream alive
    } else if (!strcmp_P(cmd, PSTR("?"))) {
      tx_.clear();
      tx_.print('\n');
      pending_ = SHOW_ALL;
      schemaIdx_ = 0;
    } else if (!strcmp_P(cmd, PSTR("schema"))) {
      schemaIdx_ = 1;
    } else if (!strcmp_P(cmd, PSTR("stream"))) {
      if (!number(p, v) || v < 0 || v > 100) return error(F("stream 0..100"));
      streamHz_ = (uint8_t)v;
    } else if (!strcmp_P(cmd, PSTR("set"))) {
      commandSet(p);
    } else if (!strcmp_P(cmd, PSTR("control"))) {
      commandControl(p);
    } else if (!strcmp_P(cmd, PSTR("learn"))) {
      if (!number(p, v) || v < 0 || v > 1) return error(F("learn 0|1"));
      startScanning();
#if FS_HAS_FFB
      ffb_.applyConfig(cfg_);
#endif
      if (v) learnStart();
      done(F("learn"));
    } else if (!strcmp_P(cmd, PSTR("find"))) {
#if FS_CAN_FIND
      if (!cfg_.chips) cfg_.chips = 3;
      cfg_.pinsKnown = 0;  // the old pins stay saved until new ones are found
      startScanning();
#if FS_HAS_FFB
      ffb_.applyConfig(cfg_);
#endif
      pending_ |= SHOW_CONFIG;
      done(F("find"));
#else
      error(F("this board cannot find pins by itself, set them instead"));
#endif
    } else if (!strcmp_P(cmd, PSTR("defaults"))) {
      defaultConfig(cfg_);
      saveConfig(cfg_);
      startScanning();
#if FS_HAS_FFB
      ffb_.begin(cfg_);
#endif
      pending_ = SHOW_ALL;
      done(F("defaults"));
    } else if (!strcmp_P(cmd, PSTR("forget"))) {
#if FS_HAS_BLE
      if (bleOn_) ble_.forget();
#endif
      done(F("forget"));
    } else if (!strcmp_P(cmd, PSTR("tare"))) {
      commandTare(p);
#if FS_HAS_FFB
    } else if (!strcmp_P(cmd, PSTR("ffb"))) {
      commandFfb(p);
    } else if (!strcmp_P(cmd, PSTR("sim"))) {
      commandSim(p);
#endif
    } else {
      error(F("try: ? schema stream set control learn tare find defaults forget"));
    }
  }

  void commandSet(char*& p) {
    const char* key = token(p);
    if (!key) return error(F("set <key> <value>"));
    if (!strcmp_P(key, PSTR("name"))) {
      while (*p == ' ') p++;
      if (!*p) return error(F("set name <label>"));
      uint8_t n = 0;
      while (p[n] && n < NAME_LEN - 1) {
        const char ch = p[n];
        if (ch >= 32 && ch <= 126 && ch != '"' && ch != '\\') cfg_.name[n] = ch;
        else cfg_.name[n] = ' ';
        n++;
      }
      while (n > 0 && cfg_.name[n - 1] == ' ') n--;
      if (!n) return error(F("bad name"));
      cfg_.name[n] = 0;
      saveConfig(cfg_);
      pending_ |= SHOW_HELLO;
      return done(F("set"));
    }
    long v;
    if (!number(p, v)) return error(F("set <key> <value>"));
    if (!strcmp_P(key, PSTR("pins"))) {  // all three together: set pins <data> <clk> <load>
      long clk, load;
      if (!number(p, clk) || !number(p, load)) return error(F("set pins <data> <clk> <load>"));
      if (v < 0 || clk < 0 || load < 0 || v > 255 || clk > 255 || load > 255) return error(F("not a usable pin"));
      const Pins old = cfg_.pins;
      const uint8_t known = cfg_.pinsKnown;
      cfg_.pins = {(uint8_t)v, (uint8_t)clk, (uint8_t)load};
      cfg_.pinsKnown = 1;
      if (!configFits()) {
        cfg_.pins = old;
        cfg_.pinsKnown = known;
        return error(F("not a usable pin"));
      }
      return applied(true);
    }
    // Change one setting in place, and put it back if it does not fit.
    int8_t* power = &cfg_.power;
    uint8_t* target = !strcmp_P(key, PSTR("chips"))      ? &cfg_.chips
                      : !strcmp_P(key, PSTR("debounce")) ? &cfg_.debounceMs
                      : !strcmp_P(key, PSTR("tap"))      ? &cfg_.tapMs
                      : !strcmp_P(key, PSTR("power"))    ? reinterpret_cast<uint8_t*>(power)
                      : !strcmp_P(key, PSTR("rig_link")) ? &cfg_.rigLink
#if FS_HAS_FFB
                      : !strcmp_P(key, PSTR("ffb_en"))    ? &cfg_.ffbEnable
                      : !strcmp_P(key, PSTR("ffb_prof"))  ? &cfg_.ffbProfile
                      : !strcmp_P(key, PSTR("ffb_gain"))  ? &cfg_.ffbGain
                      : !strcmp_P(key, PSTR("ffb_max"))   ? &cfg_.ffbMaxPwm
                      : !strcmp_P(key, PSTR("ffb_lock"))  ? &cfg_.ffbLockout
                      : !strcmp_P(key, PSTR("ffb_grind")) ? &cfg_.ffbGrind
                      : !strcmp_P(key, PSTR("ffb_vib"))   ? &cfg_.ffbVib
                      : !strcmp_P(key, PSTR("ffb_seq"))   ? &cfg_.ffbSeq
                      : !strcmp_P(key, PSTR("ffb_push"))  ? &cfg_.ffbPushMode
                      : !strcmp_P(key, PSTR("ffb_out"))   ? &cfg_.ffbOut
#endif
                                                         : nullptr;
    if (!target) return error(F("unknown setting"));
    if (v < (target == reinterpret_cast<uint8_t*>(power) ? -100 : 0) || v > 250) return error(F("value out of range"));
    const uint8_t old = *target;
    const uint8_t known = cfg_.pinsKnown;
    const uint8_t oldChips = cfg_.chips;
    *target = (uint8_t)v;
    // Without shift registers there is nothing to look for, and with new ones
    // the pins have to be found.
    if (target == &cfg_.chips && !v) cfg_.pinsKnown = 1;
    if (target == &cfg_.chips && v && !old && FS_CAN_FIND) cfg_.pinsKnown = 0;
#if FS_HAS_FFB
    // Enabling standalone Active FFB when shift registers aren't found yet cleanly switches chips=0 so pins don't clash!
    if (target == &cfg_.ffbEnable && v && !cfg_.pinsKnown) {
      cfg_.chips = 0;
      cfg_.pinsKnown = 1;
    }
#endif
    if (!configFits()) {
      *target = old;
      cfg_.pinsKnown = known;
      cfg_.chips = oldChips;
      return error(F("value out of range or pin in use"));
    }
#if FS_HAS_BLE
    if (bleOn_) ble_.setPower(cfg_.power);
#endif
    bool rescan = target == &cfg_.chips;
#if FS_HAS_FFB
    if (target == &cfg_.ffbEnable) {
      rescan = true;
      pending_ |= SHOW_HELLO;
    }
#endif
    applied(rescan);
  }

  bool configFits() const {
    if (!settingsValid(cfg_)) return false;
    for (uint8_t i = 0; i < MAX_CONTROLS; i++)
      if (!controlFits(cfg_, i, cfg_.controls[i])) return false;
    return true;
  }

  // control <slot> <type> <out> <option> <deadzone> <lo> <mid> <hi> <src...>
  // control <slot> 0   removes it
  void commandControl(char*& p) {
    long slot, f[7] = {0, 0, 0, 0, 0, 0, 0};
    if (!number(p, slot) || slot < 0 || slot >= MAX_CONTROLS || !number(p, f[0])) return error(F("bad control"));
    Control c;
    memset(&c, 0, sizeof(c));
    memset(c.src, NONE, sizeof(c.src));
    if (f[0]) {
      for (uint8_t i = 1; i < 7; i++)
        if (!number(p, f[i])) return error(F("bad control"));
      for (uint8_t i = 0; i < 4; i++)
        if (f[i] < 0 || f[i] > 255) return error(F("bad control"));
      for (uint8_t i = 4; i < 7; i++)
        if (f[i] < 0) return error(F("bad control"));
      long v;
      for (uint8_t i = 0; number(p, v); i++) {
        if (i >= MAX_POSITIONS || v < 0 || v >= NONE) return error(F("bad control"));
        c.src[i] = (uint8_t)v;
      }
      c.type = (uint8_t)f[0];
      c.out = (uint8_t)f[1];
      c.option = (uint8_t)f[2];
      c.deadzone = (uint8_t)f[3];
      c.lo = (uint16_t)f[4];
      c.mid = (uint16_t)f[5];
      c.hi = (uint16_t)f[6];
    }
    if (!controlFits(cfg_, (uint8_t)slot, c)) return error(F("that does not fit: check the wires and buttons"));
    cfg_.controls[slot] = c;
    pending_ |= SHOW_CONTROL << slot;
    applied(true);
  }

  void applied(bool rescan) {
    saveConfig(cfg_);
    if (rescan) startScanning();
#if FS_HAS_FFB
    ffb_.applyConfig(cfg_);
#endif
    pending_ |= SHOW_CONFIG;
    done(F("set"));
  }

  void commandTare(char*& p) {
    long slot;
    if (!number(p, slot) || slot < 0 || slot >= MAX_CONTROLS) return error(F("tare <slot>"));
    Control& c = cfg_.controls[slot];
    if (c.type != CONTROL_PEDAL) return error(F("not a pedal"));
    const uint16_t cur = controls_.reading((uint8_t)slot);
    if (cur == c.hi) return error(F("press pedal away from max"));
    c.lo = cur;
    saveConfig(cfg_);
    pending_ |= SHOW_CONTROL << slot;
    done(F("tare"));
  }

#if FS_HAS_FFB
  void commandFfb(char*& p) {
    if (!cfg_.ffbEnable) return error(F("enable Active FFB first"));
    const char* sub = token(p);
    if (!sub) return error(F("ffb zero|test"));
    if (!strcmp_P(sub, PSTR("zero"))) {
      ffb_.captureNeutral(cfg_);
      saveConfig(cfg_);
      pending_ |= SHOW_CONFIG;
      return done(F("ffb"));
    }
    if (!strcmp_P(sub, PSTR("test"))) {
      ffb_.triggerTestPulse(millis());
      return done(F("ffb"));
    }
    error(F("ffb zero|test"));
  }

  void commandSim(char*& p) {
    if (!cfg_.ffbEnable) return;
    long v[7] = {0, 7000, 100, 0, 0, 0, 0};
    for (uint8_t i = 0; i < 7; i++) {
      if (!number(p, v[i])) break;
    }
    ffb_.setTelemetry((uint16_t)(v[0] < 0 ? 0 : v[0]), (uint16_t)(v[1] < 1000 ? 7000 : v[1]),
                      (uint8_t)(v[2] < 0 ? 0 : v[2]), (uint8_t)(v[3] < 0 ? 0 : v[3]),
                      (uint16_t)(v[4] < 0 ? 0 : v[4]), (int8_t)v[5], (uint8_t)(v[6] < 0 ? 0 : v[6]), millis());
  }
#endif

  void field(const __FlashStringHelper* name, long value) {
    tx_.print(F(",\""));
    tx_.print(name);
    tx_.print(F("\":"));
    tx_.print(value);
  }

  void dump() {
    if ((!pending_ && !schemaIdx_) || tx_.space() < 320) return;
    if (!pending_) {
      schemaIdx_ = writeSchemaLine(tx_, schemaIdx_, cfg_);
      return;
    }
    if (pending_ & SHOW_HELLO) {
      pending_ &= ~SHOW_HELLO;
      tx_.print(F("{\"t\":\"hello\",\"fw\":\"FlatShift\",\"ver\":\"" FLATSHIFT_VERSION "\",\"board\":\"" FS_BOARD_NAME
                  "\",\"name\":\""));
      tx_.print(cfg_.name[0] ? cfg_.name : "FlatShift");
      tx_.print(F("\",\"prefix\":\"" FS_PIN_PREFIX "\",\"boot\":\""));
      tx_.print(bootReason());
      tx_.print('"');
      field(F("proto"), FLATSHIFT_PROTOCOL);
      field(F("schema"), 1);
      field(F("ffb_cap"), FS_HAS_FFB);
#if FS_HAS_FFB
      field(F("ffb"), cfg_.ffbEnable);
#else
      field(F("ffb"), 0);
#endif
      field(F("ble"), FS_HAS_BLE);
      field(F("usb"), FS_HAS_USB);
      field(F("canfind"), FS_CAN_FIND);
      field(F("controls"), MAX_CONTROLS);
      list(F("pins"), PINS, sizeof(PINS));
      list(F("adc"), ADC_PINS, sizeof(ADC_PINS));
      tx_.print(F("}\n"));
      return;
    }
    if (!(pending_ & SHOW_CONFIG)) return dumpControl();
    pending_ &= ~SHOW_CONFIG;
    tx_.print(F("{\"t\":\"cfg\""));
    field(F("known"), cfg_.pinsKnown);
    field(F("data"), cfg_.pins.data);
    field(F("clk"), cfg_.pins.clk);
    field(F("load"), cfg_.pins.load);
    field(F("chips"), cfg_.chips);
    field(F("debounce"), cfg_.debounceMs);
    field(F("power"), cfg_.power);
    field(F("tap"), cfg_.tapMs);
    field(F("rig_link"), cfg_.rigLink);
#if FS_HAS_FFB
    field(F("ffb_en"), cfg_.ffbEnable);
    field(F("ffb_prof"), cfg_.ffbProfile);
    field(F("ffb_gain"), cfg_.ffbGain);
    field(F("ffb_max"), cfg_.ffbMaxPwm);
    field(F("ffb_lock"), cfg_.ffbLockout);
    field(F("ffb_grind"), cfg_.ffbGrind);
    field(F("ffb_vib"), cfg_.ffbVib);
    field(F("ffb_seq"), cfg_.ffbSeq);
    field(F("ffb_push"), cfg_.ffbPushMode);
    field(F("ffb_out"), cfg_.ffbOut);
#endif
    tx_.print(F("}\n"));
  }

  void dumpControl() {
    uint8_t i = 0;
    while (!(pending_ & (SHOW_CONTROL << i))) i++;
    pending_ &= ~(SHOW_CONTROL << i);
    const Control& c = cfg_.controls[i];
    tx_.print(F("{\"t\":\"control\""));
    field(F("i"), i);
    field(F("type"), c.type);
    if (c.type) {
      field(F("out"), c.out);
      field(F("option"), c.option);
      field(F("deadzone"), c.deadzone);
      field(F("lo"), c.lo);
      field(F("mid"), c.mid);
      field(F("hi"), c.hi);
      list(F("src"), c.src, c.sources());
    }
    tx_.print(F("}\n"));
  }

  void list(const __FlashStringHelper* name, const uint8_t* values, uint8_t count) {
    tx_.print(F(",\""));
    tx_.print(name);
    tx_.print(F("\":["));
    for (uint8_t i = 0; i < count; i++) {
      if (i) tx_.print(',');
      tx_.print(values[i]);
    }
    tx_.print(']');
  }

  static const __FlashStringHelper* bootReason() {
#if defined(FS_PLATFORM_ESP32)
    switch (esp_reset_reason()) {
      case ESP_RST_BROWNOUT: return F("brownout");
      case ESP_RST_PANIC: return F("crash");
      case ESP_RST_INT_WDT:
      case ESP_RST_TASK_WDT:
      case ESP_RST_WDT: return F("hang");
      default: break;
    }
#endif
    return F("normal");
  }

  // Status lines, all in hex: see docs/protocol.md.
  void stream(uint32_t nowMs) {
    if (!streamHz_) return;
    if (nowMs - lastRxMs_ > 5000) {
      streamHz_ = 0;
      if (learning_) startScanning();  // the page went away
      return;
    }
    if (nowMs - lastStreamMs_ < (uint16_t)(1000 / streamHz_) || tx_.space() < 380) return;
    lastStreamMs_ = nowMs;
    uint8_t status = 0;
    if (fault_) status |= STATUS_FAULT;
    if (!cfg_.pinsKnown) status |= STATUS_FINDING;
    if (route_ == ROUTE_USB) status |= STATUS_USB;
    uint16_t interval = 0, drops = 0, reason = 0;
#if FS_HAS_BLE
    if (bleOn_) {
      if (ble_.connected()) status |= STATUS_CONNECTED;
      if (ble_.ready()) status |= STATUS_READY;
      interval = ble_.interval();
      drops = ble_.drops();
      reason = ble_.lastReason();
    }
#endif
    uint8_t dataPins = 0;
#if FS_CAN_FIND
    dataPins = finder_.dataCandidates();
#endif
    tx_.print('s');
    column(status);
    bytes(now_.b, 8);
    bytes(raw_.b, 8);
    bytes(touched_.b, 8);
    touched_.clear();
    column(interval);
    column(sent_);
    column(drops);
    column(reason);
    column(loopMaxUs_);
    column(nowMs / 1000);
    column(dataPins);
    tx_.print('\n');
    loopMaxUs_ = 0;
    if (learning_) {
      tx_.print('l');
      column(learnLow_);
      column(learnTouched_);
      learnTouched_ = 0;
      for (uint8_t i = 0; i < sizeof(ADC_PINS); i++) column(learnAnalog_[i]);
    } else {
      tx_.print('a');
      for (uint8_t i = 0; i < AXES; i++) column(controls_.axes[i]);
      for (uint8_t i = 0; i < MAX_CONTROLS; i++) {
        const Control& c = cfg_.controls[i];
        if (c.type == CONTROL_AXIS || c.type == CONTROL_LADDER || c.type == CONTROL_PEDAL)
          column(controls_.reading(i));  // raw, in slot order
        else if (c.type == CONTROL_SHIFTER_XY) {
          column(controls_.reading(i));   // Y raw
          column(controls_.readingX(i));  // X raw
        }
      }
    }
    tx_.print('\n');
  }

  // Most significant byte first, like any other number.
  void bytes(const uint8_t* b, uint8_t n) {
    tx_.print(' ');
    while (n--) {
      if (b[n] < 16) tx_.print('0');
      tx_.hexUnsigned(b[n]);
    }
  }

  void column(uint32_t v) {
    tx_.print(' ');
    tx_.hexUnsigned(v);
  }

  Config cfg_;
  Chain chain_;
  Debouncer debouncer_;
  Outbox outbox_;
#if FS_CAN_FIND
  Finder finder_;
#endif
#if FS_HAS_USB
  UsbLink usb_;
#endif
#if FS_HAS_BLE
  BleLink ble_;
  bool bleOn_ = false;
#endif
#if defined(FS_PLATFORM_ESP32)
  SemaphoreHandle_t tick_ = nullptr;
#endif
  TxBuffer<512> tx_;
  Route route_ = ROUTE_NONE;
  Controls controls_;
#if FS_HAS_FFB
  FfbEngine ffb_;
#endif
#if FS_HAS_RIGLINK
  uint32_t rigLinkMs_ = 0;
  bool rigLinkUp_ = false;
#endif
  Bits raw_, before_, touched_;
  Buttons now_, queued_;
  uint16_t axesSent_[AXES] = {0};
  uint32_t axesMs_ = 0;
  uint32_t learnLow_ = 0;
  uint32_t learnTouched_ = 0;
  uint16_t learnAnalog_[sizeof(ADC_PINS)];
  uint8_t learnBetween_[sizeof(ADC_PINS)];
  uint8_t learnNext_ = 0;
  bool learning_ = false;
  bool settled_ = false;
  uint32_t sent_ = 0;
  uint32_t lastScanUs_ = 0;
  uint32_t aliveMs_ = 0;
  uint32_t lastRxMs_ = 0;
  uint32_t lastStreamMs_ = 0;
  uint32_t loopMaxUs_ = 0;
  uint8_t misses_ = 0;
  uint32_t pending_ = 0;
  uint8_t schemaIdx_ = 0;
  uint8_t streamHz_ = 0;
  uint8_t lineLen_ = 0;
  bool fault_ = false;
  bool lineOverflow_ = false;
  char line_[112];
};

}  // namespace fs165
