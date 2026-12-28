// SPDX-License-Identifier: GPL-3.0-or-later
// Settings kept on the board across power cycles.
#pragma once

#include <stddef.h>

#include "controls.h"

#if defined(FS_PLATFORM_ESP32)
#include <Preferences.h>
#elif defined(FS_PLATFORM_AVR) || defined(FS_PLATFORM_RP2040)
#include <EEPROM.h>
#endif

namespace fs165 {

static const uint16_t CONFIG_MAGIC = 0x4653;
static const uint8_t CONFIG_VERSION = 2;

struct Config {
  uint16_t magic;
  uint8_t version;
  uint8_t pinsKnown;  // 0 until found or set by hand
  Pins pins;
  uint8_t chips;       // 0..8, 0 = no shift registers
  uint8_t debounceMs;  // 1..50
  int8_t power;        // Bluetooth transmit power, dBm
  uint8_t tapMs;       // how long encoder and switch taps last
  Control controls[MAX_CONTROLS];
  uint16_t check;
};

static inline void defaultConfig(Config& c) {
  memset(&c, 0, sizeof(c));
  c.magic = CONFIG_MAGIC;
  c.version = CONFIG_VERSION;
  c.pins = DEFAULT_PINS;
  c.pinsKnown = FS_CAN_FIND ? 0 : 1;
  c.chips = 3;
  c.debounceMs = 5;
  c.power = 6;  // ample across a desk; small boards misbehave near maximum
  c.tapMs = 20;
}

static inline uint16_t configCheck(const Config& c) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&c);
  uint16_t sum = 0x1D0F;
  for (size_t i = 0; i < offsetof(Config, check); i++) sum = (uint16_t)(((sum << 5) | (sum >> 11)) ^ p[i]);
  return sum;
}

// Does this control fit with the others and the shift registers' own pins?
static inline bool controlFits(const Config& c, uint8_t slot, const Control& control) {
  if (!controlValid(control)) return false;
  for (uint8_t i = 0; i < MAX_CONTROLS; i++)
    if (i != slot && controlsShareWire(control, c.controls[i])) return false;
  return !(c.chips && c.pinsKnown &&
           (usesPin(control, c.pins.data) || usesPin(control, c.pins.clk) || usesPin(control, c.pins.load)));
}

static inline bool settingsValid(const Config& c) {
  return pinAllowed(c.pins.data) && pinAllowed(c.pins.clk) && pinAllowed(c.pins.load) && c.pins.data != c.pins.clk &&
         c.pins.data != c.pins.load && c.pins.clk != c.pins.load && c.pinsKnown <= 1 &&
         c.chips <= MAX_CHIPS && c.debounceMs >= 1 && c.debounceMs <= 50 && c.power >= -12 && c.power <= 9 &&
         c.tapMs >= 5 && c.tapMs <= 200;
}

static inline bool configValid(const Config& c) {
  if (c.magic != CONFIG_MAGIC || c.version != CONFIG_VERSION || c.check != configCheck(c) || !settingsValid(c)) return false;
  for (uint8_t i = 0; i < MAX_CONTROLS; i++)
    if (!controlFits(c, i, c.controls[i])) return false;
  return true;
}

#if defined(FS_PLATFORM_ESP32)

static inline void storageRead(Config& c) {
  Preferences p;
  p.begin("flatshift", false);
  if (p.getBytesLength("cfg") == sizeof(c)) p.getBytes("cfg", &c, sizeof(c));
  p.end();
}
static inline void storageWrite(const Config& c) {
  Preferences p;
  p.begin("flatshift", false);
  p.putBytes("cfg", &c, sizeof(c));
  p.end();
}

#elif defined(FS_PLATFORM_HOST)

static Config hostStore;
static inline void storageRead(Config& c) { c = hostStore; }
static inline void storageWrite(const Config& c) { hostStore = c; }

#else

static inline void storageRead(Config& c) {
#if defined(FS_PLATFORM_RP2040)
  EEPROM.begin(1024);
#endif
  EEPROM.get(0, c);
}
static inline void storageWrite(const Config& c) {
  EEPROM.put(0, c);
#if defined(FS_PLATFORM_RP2040)
  EEPROM.commit();
#endif
}

#endif

static inline void loadConfig(Config& c) {
  memset(&c, 0, sizeof(c));
  storageRead(c);
  if (!configValid(c)) defaultConfig(c);
}

static inline void saveConfig(Config& c) {
  c.check = configCheck(c);
  storageWrite(c);
}

}  // namespace fs165
