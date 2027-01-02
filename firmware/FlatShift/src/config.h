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
static const uint8_t CONFIG_VERSION = 4;
static const uint8_t NAME_LEN = 16;

#if FS_HAS_FFB
static inline bool ffbUsesPin(uint8_t p) {
  return (p >= 4 && p <= 12) || (p >= 15 && p <= 18);
}
#else
static inline bool ffbUsesPin(uint8_t) { return false; }
#endif

struct Config {
  uint16_t magic;
  uint8_t version;
  uint8_t pinsKnown;  // 0 until found or set by hand
  Pins pins;
  uint8_t chips;       // 0..8, 0 = no shift registers
  uint8_t debounceMs;  // 1..50
  int8_t power;        // Bluetooth transmit power, dBm
  uint8_t tapMs;       // how long encoder and switch taps last
  uint8_t rigLink;     // 0=off, 1=send pedal clutch/throttle on Serial1 TX (hardware-only Rig Link)
  char name[NAME_LEN]; // Custom device name for multi-device rigs (e.g., "Shifter", "Pedals", "Wheel")
  Control controls[MAX_CONTROLS];
#if FS_HAS_FFB
  uint8_t ffbEnable;    // 0=DORMANT (default: 0% CPU, 0 pins reserved!), 1=Active FFB Shifter enabled
  uint8_t ffbProfile;   // 0=Daily, 1=Sport, 2=Racecar, 3=Truck
  uint8_t ffbGain;      // 0..100 %
  uint8_t ffbMaxPwm;    // 15..95 % PLA-safe continuous stall cap
  uint8_t ffbLockout;   // 0=Off, 1=On (clutch lockout + grind + kickout)
  uint8_t ffbGrind;     // 0..100 % 40 Hz grind intensity
  uint8_t ffbVib;       // 0..100 % engine RPM / idle vibration
  uint8_t ffbSeq;       // 0=H-pattern 7+R, 1=Software Sequential
  uint8_t ffbPushMode;  // 0=Off, 1=G29 Rev, 2=Double Live, 3=Double Latch
  uint8_t ffbOut;       // 0..40 first HID button for FFB shifter
  uint16_t ffbZeroY;    // 0..4095 AS5600 Neutral Y
  uint16_t ffbZeroX;    // 0..4095 AS5600 Neutral X
#endif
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
  c.rigLink = 0;
  memcpy(c.name, "FlatShift", 10);
#if FS_HAS_FFB
  c.ffbEnable = 0;   // Dormant by default until enabled in configurator!
  c.ffbProfile = 2;  // Racecar Dogbox THONK
  c.ffbGain = 80;
  c.ffbMaxPwm = 38;  // PLA-safe continuous stall cap (short 92% bursts still deliver full racecar THONK!)
  c.ffbLockout = 1;
  c.ffbGrind = 75;
  c.ffbVib = 45;
  c.ffbSeq = 0;
  c.ffbPushMode = 3;  // Hands-free Layer 2 double-gear latch
  c.ffbOut = 0;
  c.ffbZeroY = 2048;
  c.ffbZeroX = 2048;
#endif
}

static inline uint16_t configCheck(const Config& c) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&c);
  uint16_t sum = 0x1D0F;
  for (size_t i = 0; i < offsetof(Config, check); i++) sum = (uint16_t)(((sum << 5) | (sum >> 11)) ^ p[i]);
  return sum;
}

// Does this control fit with the others, FFB (if enabled), and the shift registers' own pins?
static inline bool controlFits(const Config& c, uint8_t slot, const Control& control) {
  if (!controlValid(control)) return false;
  for (uint8_t i = 0; i < MAX_CONTROLS; i++)
    if (i != slot && controlsShareWire(control, c.controls[i])) return false;
#if FS_HAS_FFB
  if (c.ffbEnable) {
    const uint8_t ws = control.wireSlots();
    for (uint8_t k = 0; k < ws; k++) {
      const uint8_t s = control.src[k];
      if (s >= PIN_SOURCE && s < UNUSED && ffbUsesPin((uint8_t)(s - PIN_SOURCE))) return false;
    }
  }
#endif
  return !(c.chips && c.pinsKnown &&
           (usesPin(control, c.pins.data) || usesPin(control, c.pins.clk) || usesPin(control, c.pins.load)));
}

static inline bool settingsValid(const Config& c) {
#if FS_HAS_FFB
  if (c.ffbEnable && c.chips && c.pinsKnown &&
      (ffbUsesPin(c.pins.data) || ffbUsesPin(c.pins.clk) || ffbUsesPin(c.pins.load)))
    return false;
#endif
  return pinAllowed(c.pins.data) && pinAllowed(c.pins.clk) && pinAllowed(c.pins.load) && c.pins.data != c.pins.clk &&
         c.pins.data != c.pins.load && c.pins.clk != c.pins.load && c.pinsKnown <= 1 &&
         c.chips <= MAX_CHIPS && c.debounceMs >= 1 && c.debounceMs <= 50 && c.power >= -12 && c.power <= 9 &&
         c.tapMs >= 5 && c.tapMs <= 200 && c.rigLink <= 1 && c.name[NAME_LEN - 1] == 0
#if FS_HAS_FFB
         && c.ffbEnable <= 1 && c.ffbProfile <= 3 && c.ffbGain <= 100 && c.ffbMaxPwm >= 15 && c.ffbMaxPwm <= 95 &&
         c.ffbLockout <= 1 && c.ffbGrind <= 100 && c.ffbVib <= 100 && c.ffbSeq <= 1 &&
         c.ffbPushMode <= 3 && c.ffbOut <= 40 && c.ffbZeroY <= 4095 && c.ffbZeroX <= 4095
#endif
      ;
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
