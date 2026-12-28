// SPDX-License-Identifier: GPL-3.0-or-later
// Everything beyond a plain button: encoders, rotary switches, toggles, D-pads,
// pots and joysticks, on the shift registers or on the board's own pins.
//
// Shift register inputs that no control uses stay plain buttons with the same
// number: input 1 is button 1, and so on.
#pragma once

#include "chain.h"
#include "inputs.h"
#include "report.h"

namespace fs165 {

#if defined(FS_PLATFORM_AVR)
static const uint8_t MAX_CONTROLS = 10;
#else
static const uint8_t MAX_CONTROLS = 24;
#endif
static const uint8_t MAX_POSITIONS = 12;
static const uint8_t NONE = 0xFF;
static const uint8_t PIN_SOURCE = 128;  // sources: 0..63 shift register input, 128 + pin

enum : uint8_t {
  CONTROL_OFF = 0,
  CONTROL_BUTTON = 1,   // one input, held like a button
  CONTROL_TOGGLE = 2,   // option 0: every flip taps one button; 1: on and off tap two
  CONTROL_ENCODER = 3,  // two inputs; taps out and out+1; option: counts per click
  CONTROL_SWITCH = 4,   // rotary switch, one input per position
  CONTROL_LADDER = 5,   // rotary switch with resistors on one analog pin
  CONTROL_AXIS = 6,     // pot, slider, paddle; option 1: self-centring joystick
  CONTROL_HAT = 7,      // four inputs: up, right, down, left
  CONTROL_TYPES
};
enum : uint8_t { TURN_HOLD = 0, TURN_UP_DOWN = 1, TURN_TAP = 2 };  // options for both rotary switches

struct Control {
  uint8_t type;
  uint8_t out;       // first button (0 = button 1), or the axis
  uint8_t option;
  uint8_t deadzone;  // percent, axes only
  uint16_t lo, mid, hi;  // axes only: raw readings
  uint8_t src[MAX_POSITIONS];  // inputs; for a ladder the pin, then levels / 16 (0..254)

  uint8_t sources() const {
    uint8_t n = 0;
    while (n < MAX_POSITIONS && src[n] != NONE) n++;
    return n;
  }
  bool analog() const { return type == CONTROL_LADDER || type == CONTROL_AXIS; }
  uint8_t positions() const { return (uint8_t)(type == CONTROL_LADDER ? sources() - 1 : sources()); }
  // How many of src[] are wires.
  uint8_t wires() const { return type == CONTROL_OFF ? 0 : analog() ? 1 : sources(); }
  uint8_t outputs() const {
    switch (type) {
      case CONTROL_BUTTON: return 1;
      case CONTROL_TOGGLE: return option ? 2 : 1;
      case CONTROL_ENCODER: return 2;
      case CONTROL_SWITCH:
      case CONTROL_LADDER: return option == TURN_UP_DOWN ? 2 : positions();
      default: return 0;
    }
  }
};

static inline bool controlValid(const Control& c) {
  if (c.type == CONTROL_OFF) return true;
  if (c.type >= CONTROL_TYPES) return false;
  const uint8_t n = c.sources();
  uint8_t need = 1;
  if (c.type == CONTROL_ENCODER) need = 2;
  if (c.type == CONTROL_HAT) need = 4;
  if (c.type == CONTROL_SWITCH || c.type == CONTROL_LADDER) {
    if (c.positions() < 2 || c.positions() > MAX_POSITIONS || c.option > TURN_TAP) return false;
  } else if (n != need) {
    return false;
  }
  if (c.type == CONTROL_TOGGLE && c.option > 1) return false;
  if (c.type == CONTROL_ENCODER && c.option != 1 && c.option != 2 && c.option != 4) return false;
  if (c.type == CONTROL_AXIS) {
    if (c.out >= AXES || c.option > 1 || c.deadzone > 40) return false;
    if (c.lo > AXIS_MAX || c.mid > AXIS_MAX || c.hi > AXIS_MAX || c.lo == c.hi) return false;
  } else if (c.type != CONTROL_HAT && c.out + c.outputs() > BUTTONS) {
    return false;
  }
  for (uint8_t i = 0; i < c.wires(); i++) {
    const uint8_t s = c.src[i];
    if (c.analog() ? !(s >= PIN_SOURCE && pinAnalog(s - PIN_SOURCE))
                   : !(s < LOCAL_BASE || (s >= PIN_SOURCE && pinAllowed(s - PIN_SOURCE))))
      return false;
    for (uint8_t j = 0; j < i; j++)
      if (c.src[j] == s) return false;
  }
  return true;
}

static inline bool controlsShareWire(const Control& a, const Control& b) {
  for (uint8_t i = 0; i < a.wires(); i++)
    for (uint8_t j = 0; j < b.wires(); j++)
      if (a.src[i] == b.src[j]) return true;
  return false;
}

static inline bool usesPin(const Control& c, uint8_t pin) {
  for (uint8_t i = 0; i < c.wires(); i++)
    if (c.src[i] == PIN_SOURCE + pin) return true;
  return false;
}

class Controls {
 public:
  uint16_t axes[AXES];

  void begin(const Control* list) {
    list_ = list;
    locals_ = 0;
    memset(claimed_, 0, sizeof(claimed_));
    memset(state_, 0, sizeof(state_));
    for (uint8_t i = 0; i < AXES; i++) axes[i] = AXIS_MID;
    for (uint8_t i = 0; i < MAX_CONTROLS; i++) {
      const Control& c = list_[i];
      State& s = state_[i];
      s.position = s.candidate = s.next = NONE;
      if (c.analog()) {
        halClaim(c.src[0] - PIN_SOURCE);
        halAnalogBegin(c.src[0] - PIN_SOURCE, false);
        continue;
      }
      for (uint8_t k = 0; k < c.wires(); k++) {
        const uint8_t src = c.src[k];
        if (src < LOCAL_BASE) {
          claimed_[src >> 3] |= (uint8_t)(1 << (src & 7));
          s.in[k] = src;
        } else if (locals_ < MAX_LOCAL) {
          const uint8_t pin = (uint8_t)(src - PIN_SOURCE);
          halClaim(pin);
          halInput(pin, PULL_UP);
          localPin_[locals_] = pin;
          s.in[k] = (uint8_t)(LOCAL_BASE + locals_++);
        }
      }
    }
  }

  void readPins(Bits& raw) const {
    for (uint8_t i = 0; i < locals_; i++) raw.put((uint8_t)(LOCAL_BASE + i), !halRead(localPin_[i]));
  }

  // One analog reading per scan keeps every scan short.
  void readAnalog(uint16_t nowMs) {
    for (uint8_t n = 0; n < MAX_CONTROLS; n++) {
      nextAnalog_ = (uint8_t)((nextAnalog_ + 1) % MAX_CONTROLS);
      const Control& c = list_[nextAnalog_];
      if (!c.analog()) continue;
      State& s = state_[nextAnalog_];
      s.reading = halAnalogRead(c.src[0] - PIN_SOURCE);
      if (c.type == CONTROL_AXIS)
        axis(c, s);
      else
        ladder(c, s, nowMs);
      return;
    }
  }

  void update(const Bits& raw, const Bits& settled, uint16_t nowMs, uint8_t tapMs, Buttons& out) {
    out.clear();
    for (uint8_t k = 0; k < sizeof(claimed_); k++) out.b[k] |= (uint8_t)(settled.b[k] & ~claimed_[k] & (k == 7 ? 0x0F : 0xFF));
    for (uint8_t i = 0; i < MAX_CONTROLS; i++) {
      const Control& c = list_[i];
      State& s = state_[i];
      switch (c.type) {
        case CONTROL_BUTTON:
          if (settled.get(s.in[0])) out.press(c.out);
          continue;
        case CONTROL_HAT: hat(s, settled, out); continue;
        case CONTROL_TOGGLE: toggle(c, s, settled.get(s.in[0])); break;
        case CONTROL_ENCODER: {
          // With one count per click bounce cannot cancel out, so debounce it.
          const Bits& from = c.option == 1 ? settled : raw;
          encoder(c, s, (uint8_t)(from.get(s.in[0]) | from.get(s.in[1]) << 1));
          break;
        }
        case CONTROL_SWITCH: rotary(c, s, settled); break;
        case CONTROL_LADDER: break;
        default: continue;
      }
      if (c.option == TURN_HOLD && (c.type == CONTROL_SWITCH || c.type == CONTROL_LADDER)) {
        if (s.position != NONE) out.press((uint8_t)(c.out + s.position));
        continue;
      }
      tap(c, s, nowMs, tapMs, out);
    }
  }

  uint16_t reading(uint8_t i) const { return state_[i].reading; }

 private:
  static const int8_t MAX_QUEUE = 10;
  static const uint8_t LADDER_SETTLE_MS = 15;

  struct State {
    uint8_t in[MAX_POSITIONS];
    uint8_t position;   // switch position, encoder contacts or toggle state
    uint8_t candidate;  // ladder: position waiting to settle
    uint8_t next;       // one button to tap, NONE for none
    uint8_t button;     // the one being tapped
    int8_t queue;       // taps still to do: positive on out, negative on out+1
    int8_t counts;
    uint8_t phase;  // 0 idle, 1 pressed, 2 released
    uint16_t since;
    uint16_t arrived;
    uint16_t reading;
    float filtered;
  };

  static void step(State& s, int8_t by) {
    if ((by > 0) != (s.queue > 0)) s.queue = 0;  // turning back cancels what is left
    const int16_t q = (int16_t)(s.queue + by);
    s.queue = (int8_t)(q > MAX_QUEUE ? MAX_QUEUE : q < -MAX_QUEUE ? -MAX_QUEUE : q);
  }

  // Short presses, long enough for a game to notice, with gaps between them.
  static void tap(const Control& c, State& s, uint16_t nowMs, uint8_t tapMs, Buttons& out) {
    if (s.phase && (uint16_t)(nowMs - s.since) >= tapMs) {
      s.phase = s.phase == 1 ? 2 : 0;
      s.since = nowMs;
    }
    if (!s.phase && (s.queue || s.next != NONE)) {
      if (s.next != NONE) {
        s.button = (uint8_t)(c.out + s.next);
        s.next = NONE;
      } else {
        s.button = (uint8_t)(c.out + (s.queue < 0));
        s.queue = (int8_t)(s.queue + (s.queue < 0 ? 1 : -1));
      }
      s.phase = 1;
      s.since = nowMs;
    }
    if (s.phase == 1) out.press(s.button);
  }

  static void toggle(const Control& c, State& s, bool on) {
    if (s.position == on) return;
    if (s.position != NONE) {
      if (c.option)
        s.next = on ? 0 : 1;
      else
        step(s, 1);
    }
    s.position = on;
  }

  // Counts quarter steps, which cancels contact bounce by itself, and decides
  // at rest, so a missed step can never put later clicks out of place.
  static void encoder(const Control& c, State& s, uint8_t now) {
    if (s.position == NONE) s.position = now;
    if (s.position == now) return;
    // Sequence 0, 1, 3, 2 is forward. Index: old << 2 | new.
    static const int8_t STEP[16] = {0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0};
    s.counts = (int8_t)(s.counts + STEP[s.position << 2 | now]);
    s.position = now;
    const bool rest = c.option == 1 || now == 0 || (c.option == 2 && now == 3);
    if (!rest) return;
    const int8_t enough = c.option == 4 ? 2 : 1;
    if (s.counts >= enough) step(s, 1);
    if (s.counts <= -enough) step(s, -1);
    s.counts = 0;
  }

  static void moved(const Control& c, State& s, uint8_t to) {
    const uint8_t from = s.position;
    s.position = to;
    if (from == NONE || from == to) return;  // the first position is not a move
    if (c.option == TURN_TAP) s.next = to;
    if (c.option != TURN_UP_DOWN) return;
    int8_t by = (int8_t)(to - from);
    const int8_t last = (int8_t)(c.positions() - 1);
    if (last > 1 && by == last) by = -1;  // endless switches wrap around
    if (last > 1 && by == -last) by = 1;
    step(s, by);
  }

  // Between two positions nothing is connected: stay on the last one.
  static void rotary(const Control& c, State& s, const Bits& settled) {
    uint8_t found = NONE;
    const uint8_t n = c.positions();
    for (uint8_t k = 0; k < n; k++) {
      if (!settled.get(s.in[k])) continue;
      if (found != NONE) return;
      found = k;
    }
    if (found != NONE && found != s.position) moved(c, s, found);
  }

  static void ladder(const Control& c, State& s, uint16_t nowMs) {
    uint8_t nearest = 0;
    uint16_t best = 0xFFFF;
    for (uint8_t k = 0; k < c.positions(); k++) {
      const int16_t d = (int16_t)(s.reading - (c.src[k + 1] * 16 + 8));
      const uint16_t distance = (uint16_t)(d < 0 ? -d : d);
      if (distance < best) {
        best = distance;
        nearest = k;
      }
    }
    if (nearest != s.candidate) {
      s.candidate = nearest;
      s.arrived = nowMs;
    }
    // Passing other levels between two positions must not count.
    if (nearest != s.position && (uint16_t)(nowMs - s.arrived) >= LADDER_SETTLE_MS) moved(c, s, nearest);
  }

  void axis(const Control& c, State& s) {
    // Heavy smoothing while still, none while moving.
    const float error = (float)s.reading - s.filtered;
    float e = (error < 0 ? -error : error) / 60.0f;
    if (e > 1 || !s.phase) e = 1;
    s.phase = 1;
    s.filtered += (0.06f + 0.94f * e * e) * error;

    const float edge = c.deadzone * 0.01f;
    float v;
    if (c.option) {  // joystick: dead around the centre
      const float side = s.filtered - (float)c.mid;
      const bool high = (side > 0) == (c.hi > c.mid);
      const float reach = (float)(high ? c.hi : c.lo) - (float)c.mid;
      v = reach != 0 ? side / reach : 0;
      v = v <= edge ? 0 : (v - edge) / (1 - edge);
      if (v > 1) v = 1;
      v = 0.5f + (high ? 0.5f : -0.5f) * v;
    } else {  // pot: dead at both ends
      v = (s.filtered - (float)c.lo) / ((float)c.hi - (float)c.lo);
      v = (v - edge) / (1 - 2 * edge);
      if (v < 0) v = 0;
      if (v > 1) v = 1;
    }
    const uint16_t now = v == 0.5f ? AXIS_MID : (uint16_t)(v * AXIS_MAX + 0.5f);
    uint16_t& shown = axes[c.out];
    const int16_t change = (int16_t)(now - shown);
    // Ignore flicker, but always reach the ends and the centre.
    if (change > 5 || change < -5 || now == 0 || now == AXIS_MAX || now == AXIS_MID) shown = now;
  }

  static void hat(const State& s, const Bits& settled, Buttons& out) {
    const int8_t y = (int8_t)(settled.get(s.in[0]) - settled.get(s.in[2]));
    const int8_t x = (int8_t)(settled.get(s.in[1]) - settled.get(s.in[3]));
    static const uint8_t DIRECTION[9] = {5, 4, 3, 6, HAT_CENTER, 2, 7, 0, 1};
    const uint8_t v = DIRECTION[(y + 1) * 3 + x + 1];
    if (v != HAT_CENTER) out.hat(v);
  }

  const Control* list_ = nullptr;
  State state_[MAX_CONTROLS];
  uint8_t claimed_[8];
  uint8_t localPin_[MAX_LOCAL];
  uint8_t locals_ = 0;
  uint8_t nextAnalog_ = 0;
};

}  // namespace fs165
