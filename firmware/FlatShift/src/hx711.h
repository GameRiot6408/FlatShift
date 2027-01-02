// SPDX-License-Identifier: GPL-3.0-or-later
// Non-blocking HX711 24-bit load-cell driver (ported from HeelToe, zero-cost when unused).
#pragma once

#include "platform.h"

namespace fs165 {

struct Hx711Pin {
#if defined(FS_PLATFORM_AVR)
  volatile uint8_t* out = nullptr;
  volatile uint8_t* in = nullptr;
  uint8_t mask = 0;
  void attach(uint8_t pin) {
    const uint8_t port = digitalPinToPort(pin);
    mask = digitalPinToBitMask(pin);
    out = portOutputRegister(port);
    in = portInputRegister(port);
  }
  void high() const { *out |= mask; }
  void low() const { *out &= (uint8_t)~mask; }
  bool read() const { return (*in & mask) != 0; }
#else
  uint8_t pin = 0;
  void attach(uint8_t p) { pin = p; }
  void high() const {
#if defined(FS_PLATFORM_HOST)
    sim::write(pin, true);
#else
    digitalWrite(pin, HIGH);
#endif
  }
  void low() const {
#if defined(FS_PLATFORM_HOST)
    sim::write(pin, false);
#else
    digitalWrite(pin, LOW);
#endif
  }
  bool read() const {
#if defined(FS_PLATFORM_HOST)
    return sim::level(pin);
#else
    return digitalRead(pin) != LOW;
#endif
  }
#endif
};

static inline void hx711Begin(uint8_t dtPin, uint8_t sckPin) {
#if defined(FS_PLATFORM_HOST)
  sim::input(dtPin, 1);
  sim::output(sckPin, false);
#else
  pinMode(dtPin, INPUT_PULLUP);
  pinMode(sckPin, OUTPUT);
  digitalWrite(sckPin, LOW);
#endif
}

static inline bool hx711Ready(uint8_t dtPin) {
#if defined(FS_PLATFORM_HOST)
  return sim::hx711Ready[dtPin];
#else
  Hx711Pin d;
  d.attach(dtPin);
  return !d.read();
#endif
}

// Reads Channel A (gain 128) and returns false on glitch / saturation / disconnected module.
static inline bool hx711Read(uint8_t dtPin, uint8_t sckPin, int32_t& out) {
#if defined(FS_PLATFORM_HOST)
  (void)sckPin;
  if (!sim::hx711Ready[dtPin]) return false;
  sim::hx711Ready[dtPin] = false;
  out = sim::hx711[dtPin];
  return out != 0x7FFFFFL && out != -0x800000L;
#else
  Hx711Pin dout, sck;
  dout.attach(dtPin);
  sck.attach(sckPin);
  if (dout.read()) return false;
  uint32_t v = 0;
  for (uint8_t i = 0; i < 25; i++) {
    noInterrupts();
    sck.high();
    delayMicroseconds(1);
    sck.low();
    interrupts();
    delayMicroseconds(1);
    if (i < 24) v = (v << 1) | (dout.read() ? 1u : 0u);
  }
  if (!dout.read()) return false;                      // DOUT must return high after pulse 25
  if (v == 0x7FFFFFUL || v == 0x800000UL) return false;  // saturated / disconnected
  if (v & 0x800000UL) v |= 0xFF000000UL;
  out = (int32_t)v;
  return true;
#endif
}

// Power-cycles a stuck HX711 module (SCK high > 60 us) so one bad sensor never freezes others.
static inline void hx711Reset(uint8_t sckPin) {
#if defined(FS_PLATFORM_HOST)
  (void)sckPin;
#else
  Hx711Pin sck;
  sck.attach(sckPin);
  sck.high();
  delayMicroseconds(80);
  sck.low();
#endif
}

// Compresses signed 24-bit HX711 reading (-8388608..+8388607) into 0..32767 for compact storage/telemetry.
static inline uint16_t hx711Pack(int32_t raw) {
  int32_t s = (raw >> 9) + 16384;
  if (s < 0) s = 0;
  if (s > 32767) s = 32767;
  return (uint16_t)s;
}

}  // namespace fs165
