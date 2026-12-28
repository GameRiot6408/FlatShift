// SPDX-License-Identifier: GPL-3.0-or-later
// The few pin operations the scanner needs, as fast as each chip allows.
#pragma once

#include "board.h"

#if defined(FS_PLATFORM_ESP32)
#include "driver/gpio.h"
#include "esp32-hal-periman.h"
#include "hal/gpio_ll.h"
#elif defined(FS_PLATFORM_RP2040)
#include "hardware/adc.h"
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
// Analog values are 0..4095 on every board.
static inline void halAnalogBegin(uint8_t p, bool pullUp) {
  perimanClearPinBus(p);  // the pin may have been something else since
  analogRead(p);          // attaches the converter and clears the pulls
  if (pullUp && pinAllowed(p)) gpio_set_pull_mode((gpio_num_t)p, GPIO_PULLUP_ONLY);
}
static inline uint16_t halAnalogRead(uint8_t p) { return (uint16_t)((analogRead(p) + analogRead(p)) / 2); }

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
static inline void halAnalogBegin(uint8_t p, bool pullUp) {
  static bool ready = false;
  if (!ready) adc_init();
  ready = true;
  adc_gpio_init(p);
  gpio_set_pulls(p, pullUp, false);
}
static inline uint16_t halAnalogRead(uint8_t p) {
  adc_select_input(p - 26);
  uint16_t sum = 0;
  for (uint8_t i = 0; i < 4; i++) sum = (uint16_t)(sum + adc_read());
  return sum / 4;
}

#elif defined(FS_PLATFORM_AVR)

static inline void halClaim(uint8_t) {}
static inline void halInput(uint8_t p, Pull pull) { pinMode(p, pull == PULL_UP ? INPUT_PULLUP : INPUT); }
// digitalWrite() takes several microseconds here, so go to the port.
static inline void halWrite(uint8_t p, bool v) {
  volatile uint8_t* out = portOutputRegister(digitalPinToPort(p));
  const uint8_t mask = digitalPinToBitMask(p);
  if (v)
    *out |= mask;
  else
    *out &= (uint8_t)~mask;
}
static inline bool halRead(uint8_t p) { return *portInputRegister(digitalPinToPort(p)) & digitalPinToBitMask(p); }
static inline void halOutput(uint8_t p, bool v) {
  digitalWrite(p, v);
  pinMode(p, OUTPUT);
}
static inline void halPause() {}
static inline void halAnalogBegin(uint8_t p, bool pullUp) { pinMode(p, pullUp ? INPUT_PULLUP : INPUT); }
static inline uint16_t halAnalogRead(uint8_t p) {
  analogRead(p);  // let the input settle after switching
  uint16_t sum = 0;
  for (uint8_t i = 0; i < 4; i++) sum += analogRead(p);
  return sum;  // four 10-bit readings make 12 bits
}

#else  // host tests: tests/native/mock/Arduino.h

static inline void halClaim(uint8_t) {}
static inline void halInput(uint8_t p, Pull pull) { sim::input(p, pull); }
static inline void halWrite(uint8_t p, bool v) { sim::write(p, v); }
static inline bool halRead(uint8_t p) { return sim::level(p); }
static inline void halOutput(uint8_t p, bool v) { sim::output(p, v); }
static inline void halPause() {}
static inline void halAnalogBegin(uint8_t p, bool pullUp) { sim::input(p, pullUp ? PULL_UP : PULL_OFF); }
static inline uint16_t halAnalogRead(uint8_t p) { return sim::analog(p); }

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
