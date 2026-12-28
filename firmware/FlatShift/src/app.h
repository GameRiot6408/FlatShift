// SPDX-License-Identifier: GPL-3.0-or-later
// The main loop: scan, debounce, send. Nothing in it waits for the PC, the
// radio or the web page. Serial protocol: docs/protocol.md.
#pragma once

#include <stdlib.h>

#include "config.h"
#include "debounce.h"
#include "finder.h"
#include "link_ble.h"
#include "link_usb.h"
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
  std::vector<uint32_t> got;
  void begin() {}
  void poll() {}
  bool ready() { return up; }
  bool send(uint32_t v) {
    if (refuse) {
      refuse--;
      return false;
    }
    got.push_back(v);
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
    startScanning();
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
    else
      scan(nowUs, nowMs);
    deliver();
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
  uint32_t buttons() const { return debouncer_.state(); }
  bool fault() const { return fault_; }
#if defined(FS_PLATFORM_HOST)
  HostLink host;
#endif

 private:
  void startScanning() {
    debouncer_.reset();
    fault_ = false;
    misses_ = 0;
    push(0);
#if FS_CAN_FIND
    finder_.stop();
    if (!cfg_.pinsKnown) {
      finder_.start();
      return;
    }
#endif
    chain_.begin(cfg_.pins, cfg_.chips);
  }

  void find() {
#if FS_CAN_FIND
    Pins pins;
    uint8_t chips;
    if (!finder_.active()) return finder_.start();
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

  void scan(uint32_t nowUs, uint32_t nowMs) {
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
    raw_ = chain_.scan();
    // Missed answers make the reading suspect, so hold the last state.
    if (misses_ && !fault_) return;
    if (debouncer_.update(fault_ ? 0 : raw_, nowUs, cfg_.debounceMs * 1000UL)) push(debouncer_.state());
  }

  // ---- to the PC ----------------------------------------------------------

  void push(uint32_t v) { outbox_.push(v); }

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

  bool sendOn(Route r, uint32_t v) {
#if defined(FS_PLATFORM_HOST)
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

  void deliver() {
    const Route now = route();
    if (now != route_) {
#if FS_HAS_BLE && FS_HAS_USB
      // Moving to the cable: let go of everything on the Bluetooth side.
      if (route_ == ROUTE_BLE && ble_.ready()) ble_.send(0);
#endif
      route_ = now;
      outbox_.clear();
      push(debouncer_.state());  // a new listener gets the present, not the past
    }
#if FS_HAS_BLE && FS_HAS_USB
    if (now == ROUTE_NONE && !bleOn_) startBle();  // the cable was pulled
#endif
    if (now == ROUTE_NONE) return;
    while (!outbox_.empty()) {
      if (!sendOn(now, outbox_.front())) return;  // busy: try again next scan
      outbox_.pop();
      sent_++;
    }
  }

#if FS_HAS_BLE
  void startBle() {
    ble_.begin(cfg_.power);
    bleOn_ = true;
  }
#endif

  // ---- serial -------------------------------------------------------------

  enum : uint8_t { SHOW_HELLO = 1, SHOW_CONFIG = 2 };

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
    return !*end && end != t && out >= -1000 && out <= 1000;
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
      pending_ = SHOW_HELLO | SHOW_CONFIG;
    } else if (!strcmp_P(cmd, PSTR("stream"))) {
      if (!number(p, v) || v < 0 || v > 100) return error(F("stream 0..100"));
      streamHz_ = (uint8_t)v;
    } else if (!strcmp_P(cmd, PSTR("set"))) {
      commandSet(p);
    } else if (!strcmp_P(cmd, PSTR("find"))) {
#if FS_CAN_FIND
      cfg_.pinsKnown = 0;  // the old pins stay saved until new ones are found
      startScanning();
      pending_ |= SHOW_CONFIG;
      done(F("find"));
#else
      error(F("this board cannot find pins by itself, set them instead"));
#endif
    } else if (!strcmp_P(cmd, PSTR("defaults"))) {
      defaultConfig(cfg_);
      saveConfig(cfg_);
      startScanning();
      pending_ |= SHOW_CONFIG;
      done(F("defaults"));
    } else if (!strcmp_P(cmd, PSTR("forget"))) {
#if FS_HAS_BLE
      if (bleOn_) ble_.forget();
#endif
      done(F("forget"));
    } else {
      error(F("try: ? stream set find defaults forget"));
    }
  }

  void commandSet(char*& p) {
    const char* key = token(p);
    long v;
    if (!key || !number(p, v)) return error(F("set <key> <value>"));
    if (!strcmp_P(key, PSTR("pins"))) {  // all three together: set pins <data> <clk> <load>
      long clk, load;
      if (!number(p, clk) || !number(p, load)) return error(F("set pins <data> <clk> <load>"));
      if (v < 0 || clk < 0 || load < 0 || v > 255 || clk > 255 || load > 255) return error(F("not a usable pin"));
      Config c = cfg_;
      c.pins.data = (uint8_t)v;
      c.pins.clk = (uint8_t)clk;
      c.pins.load = (uint8_t)load;
      c.pinsKnown = 1;
      return apply(c, true);
    }
    if (v < -100 || v > 100) return error(F("value out of range"));
    Config c = cfg_;
    if (!strcmp_P(key, PSTR("chips"))) {
      if (v < 0) return error(F("value out of range"));
      c.chips = (uint8_t)v;
      return apply(c, true);
    } else if (!strcmp_P(key, PSTR("debounce"))) {
      if (v < 0) return error(F("value out of range"));
      c.debounceMs = (uint8_t)v;
    } else if (!strcmp_P(key, PSTR("power"))) {
      c.power = (int8_t)v;
    } else {
      return error(F("unknown setting"));
    }
    apply(c, false);
  }

  void apply(const Config& c, bool rescan) {
    if (!settingsValid(c)) return error(F("value out of range"));
#if FS_HAS_BLE
    if (bleOn_ && c.power != cfg_.power) ble_.setPower(c.power);
#endif
    cfg_ = c;
    saveConfig(cfg_);
    if (rescan) startScanning();
    pending_ |= SHOW_CONFIG;
    done(F("set"));
  }

  void field(const __FlashStringHelper* name, long value) {
    tx_.print(F(",\""));
    tx_.print(name);
    tx_.print(F("\":"));
    tx_.print(value);
  }

  void dump() {
    if (!pending_ || tx_.space() < 320) return;
    if (pending_ & SHOW_HELLO) {
      pending_ &= (uint8_t)~SHOW_HELLO;
      tx_.print(F("{\"t\":\"hello\",\"fw\":\"FlatShift\",\"ver\":\"" FLATSHIFT_VERSION "\",\"board\":\"" FS_BOARD_NAME
                  "\",\"prefix\":\"" FS_PIN_PREFIX "\",\"boot\":\""));
      tx_.print(bootReason());
      tx_.print('"');
      field(F("proto"), FLATSHIFT_PROTOCOL);
      field(F("ble"), FS_HAS_BLE);
      field(F("usb"), FS_HAS_USB);
      field(F("canfind"), FS_CAN_FIND);
      tx_.print(F(",\"pins\":["));
      for (uint8_t i = 0; i < sizeof(PINS); i++) {
        if (i) tx_.print(',');
        tx_.print(PINS[i]);
      }
      tx_.print(F("]}\n"));
      return;
    }
    pending_ = 0;
    tx_.print(F("{\"t\":\"cfg\""));
    field(F("known"), cfg_.pinsKnown);
    field(F("data"), cfg_.pins.data);
    field(F("clk"), cfg_.pins.clk);
    field(F("load"), cfg_.pins.load);
    field(F("chips"), cfg_.chips);
    field(F("debounce"), cfg_.debounceMs);
    field(F("power"), cfg_.power);
    tx_.print(F("}\n"));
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

  // "s <status> <buttons> <raw> <interval> <sent> <drops> <reason> <loop us> <seconds up> <data pins>" in hex
  void stream(uint32_t nowMs) {
    if (!streamHz_) return;
    if (nowMs - lastRxMs_ > 5000) {
      streamHz_ = 0;
      return;
    }
    if (nowMs - lastStreamMs_ < (uint16_t)(1000 / streamHz_) || tx_.space() < 90) return;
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
    column(debouncer_.state());
    column(cfg_.pinsKnown ? raw_ : 0);
    column(interval);
    column(sent_);
    column(drops);
    column(reason);
    column(loopMaxUs_);
    column(nowMs / 1000);
    column(dataPins);
    tx_.print('\n');
    loopMaxUs_ = 0;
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
  uint32_t raw_ = 0;
  uint32_t sent_ = 0;
  uint32_t lastScanUs_ = 0;
  uint32_t aliveMs_ = 0;
  uint32_t lastRxMs_ = 0;
  uint32_t lastStreamMs_ = 0;
  uint32_t loopMaxUs_ = 0;
  uint8_t misses_ = 0;
  uint8_t pending_ = 0;
  uint8_t streamHz_ = 0;
  uint8_t lineLen_ = 0;
  bool fault_ = false;
  bool lineOverflow_ = false;
  char line_[48];
};

}  // namespace fs165
