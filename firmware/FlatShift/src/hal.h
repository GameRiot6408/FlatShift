// SPDX-License-Identifier: GPL-3.0-or-later
// The few pin operations the scanner needs, as fast as each chip allows.
#pragma once

#include "board.h"

#if defined(FS_PLATFORM_ESP32)
#include "driver/gpio.h"
#include "hal/gpio_ll.h"
#elif defined(FS_PLATFORM_RP2040)
#include "hardware/gpio.h"
#endif

namespace fs165 {

enum Pull : uint8_t { PULL_OFF, PULL_UP, PULL_DOWN };

#if defined(FS_PLATFORM_ESP32)

static inline void halClaim(uint8_t p) {
  gpio_reset_pin((gpio_num_t)p);
  // Weakest drive: plenty for these inputs, less ringing on long wires, and
  // harmless if the pin finder ever meets another output.
  gpio_set_drive_capability((gpio_num_t)p, GPIO_DRIVE_CAP_0);
}
static inline void halInput(uint8_t p, Pull pull) {
  gpio_set_direction((gpio_num_t)p, GPIO_MODE_INPUT);
  gpio_set_pull_mode((gpio_num_t)p, pull == PULL_UP     ? GPIO_PULLUP_ONLY
                                    : pull == PULL_DOWN ? GPIO_PULLDOWN_ONLY
                                                        : GPIO_FLOATING);
}
static inline void halWrite(uint8_t p, bool v) { gpio_ll_set_level(&GPIO, (gpio_num_t)p, v); }
static inline bool halRead(uint8_t p) { return gpio_ll_get_level(&GPIO, (gpio_num_t)p); }
static inline void halOutput(uint8_t p, bool v) {
  halWrite(p, v);
  gpio_set_direction((gpio_num_t)p, GPIO_MODE_OUTPUT);
}
static inline void halPause() {  // about 200 ns
  for (uint32_t n = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ / 20; n; n--) __asm__ __volatile__("nop");
}

#elif defined(FS_PLATFORM_RP2040)

static inline void halClaim(uint8_t p) {
  gpio_init(p);
  gpio_set_drive_strength(p, GPIO_DRIVE_STRENGTH_2MA);
}
static inline void halInput(uint8_t p, Pull pull) {
  gpio_set_dir(p, GPIO_IN);
  gpio_set_pulls(p, pull == PULL_UP, pull == PULL_DOWN);
}
static inline void halWrite(uint8_t p, bool v) { gpio_put(p, v); }
static inline bool halRead(uint8_t p) { return gpio_get(p); }
static inline void halOutput(uint8_t p, bool v) {
  gpio_put(p, v);
  gpio_set_dir(p, GPIO_OUT);
}
static inline void halPause() { busy_wait_at_least_cycles(30); }

#elif defined(FS_PLATFORM_AVR)

static inline void halClaim(uint8_t) {}
static inline void halInput(uint8_t p, Pull pull) { pinMode(p, pull == PULL_UP ? INPUT_PULLUP : INPUT); }
static inline void halWrite(uint8_t p, bool v) { digitalWrite(p, v); }
static inline bool halRead(uint8_t p) { return digitalRead(p); }
static inline void halOutput(uint8_t p, bool v) {
  digitalWrite(p, v);
  pinMode(p, OUTPUT);
}
static inline void halPause() {}

#else  // host tests: tests/native/mock/Arduino.h

static inline void halClaim(uint8_t) {}
static inline void halInput(uint8_t p, Pull pull) { sim::input(p, pull); }
static inline void halWrite(uint8_t p, bool v) { sim::write(p, v); }
static inline bool halRead(uint8_t p) { return sim::level(p); }
static inline void halOutput(uint8_t p, bool v) { sim::output(p, v); }
static inline void halPause() {}

#endif

#if FS_CAN_FIND
// Is something actively holding this pin? A free pin follows whichever way it
// is pulled; the data output of a shift register does not.
static inline bool halDriven(uint8_t p, bool& level) {
  halInput(p, PULL_UP);
  delayMicroseconds(6);
  const bool up = halRead(p);
  halInput(p, PULL_DOWN);
  delayMicroseconds(6);
  const bool down = halRead(p);
  halInput(p, PULL_UP);
  level = down;
  return up == down;
}
#endif

}  // namespace fs165
