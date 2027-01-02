// SPDX-License-Identifier: GPL-3.0-or-later
// Everything beyond a plain button: encoders, rotary switches, toggles, D-pads,
// pots, joysticks and universal H/sequential shifters, on the shift registers
// or on the board's own pins.
//
// Shift register inputs that no control uses stay plain buttons with the same
// number: input 1 is button 1, and so on.
#pragma once

#include "chain.h"
#include "hx711.h"
#include "inputs.h"
#include "report.h"

namespace fs165 {

#if defined(FS_PLATFORM_AVR)
static const uint8_t MAX_CONTROLS = 10;
#else
static const uint8_t MAX_CONTROLS = 24;
#endif
static const uint8_t MAX_POSITIONS = 12;
static const uint8_t UNUSED = 254;      // optional wire / digital modifier flag (< NONE)
static const uint8_t NONE = 0xFF;       // end of src[] / no position
static const uint8_t PIN_SOURCE = 128;  // sources: 0..63 shift register input, 128 + pin
static const uint16_t DIGITAL_MOD = 4096;  // > AXIS_MAX: modifier input is digital (switch/A3144/74HC165)

enum : uint8_t {
  CONTROL_OFF = 0,
  CONTROL_BUTTON = 1,       // one input, held like a button
  CONTROL_TOGGLE = 2,       // option 0: every flip taps one button; 1: on and off tap two
  CONTROL_ENCODER = 3,      // two inputs; taps out and out+1; option: counts per click
  CONTROL_SWITCH = 4,       // rotary switch, one input per position
  CONTROL_LADDER = 5,       // rotary switch with resistors on one analog pin
  CONTROL_AXIS = 6,         // pot, slider, paddle; option 1: self-centring joystick
  CONTROL_HAT = 7,          // four inputs: up, right, down, left
  CONTROL_SHIFTER_XY = 8,   // 2-axis analog H/Seq shifter (Hall/pot) + optional push-down & mode
  CONTROL_SHIFTER_BTN = 9,  // switch/A3144/74HC165 H/Seq shifter + optional push-down & mode
  CONTROL_PEDAL = 10,       // Pedal / handbrake: ADC Hall/pot (1 pin) or HX711 load cell (2 pins DT,SCK) + curves & adaptive filter
  CONTROL_TYPES
};
enum : uint8_t { PEDAL_ADC = 0, PEDAL_HX711 = 1 };
enum : uint8_t { PEDAL_ROLE_GENERIC = 0, PEDAL_ROLE_THROTTLE = 1, PEDAL_ROLE_BRAKE = 2, PEDAL_ROLE_CLUTCH = 3 };
enum : uint8_t { TURN_HOLD = 0, TURN_UP_DOWN = 1, TURN_TAP = 2 };  // options for both rotary switches

// Shared option bit layout for CONTROL_SHIFTER_XY and CONTROL_SHIFTER_BTN:
//   bits 0..2: XY = gate columns (2..6 -> 4..12 gates); BTN = seqDown gear index (0..7)
//   bits 3..4: push-down layer mode (SHIFT_PUSH_*)
//   bit  5:    swap sequential up/down direction
//   bit  6:    send timed taps (tapMs) instead of hold in sequential mode
//   bit  7:    software sequential mode override (forces SEQ without hardware mode switch)
enum : uint8_t {
  SHIFT_PUSH_OFF = 0,     // single gear layer
  SHIFT_PUSH_REV = 1,     // Logitech G29 style: push-down + last gate -> extra Reverse button
  SHIFT_PUSH_DOUBLE = 2,  // ETS2 double gears (live): all gates double to 2*N buttons
  SHIFT_PUSH_LATCH = 3,   // ETS2 double gears + hands-free latch in gear until Neutral
};
static const uint8_t SHIFT_SEQ_SWAP = 0x20;
static const uint8_t SHIFT_SEQ_TAP = 0x40;
static const uint8_t SHIFT_SEQ_SOFT = 0x80;

struct Control {
  uint8_t type;
  uint8_t out;          // first button (0 = button 1), or the axis
  uint8_t option;
  uint8_t deadzone;     // percent (axes & XY shifter Y-threshold) or settle ms (BTN shifter)
  uint16_t lo, mid, hi; // axes: raw range; XY shifter: yRear, yNeutral, yFront; BTN: seqUpIdx, pushRest, modeRest
  uint8_t src[MAX_POSITIONS];

  uint8_t sources() const {
    uint8_t n = 0;
    while (n < MAX_POSITIONS && src[n] != NONE) n++;
    return n;
  }
  bool analog() const { return type == CONTROL_LADDER || type == CONTROL_AXIS || (type == CONTROL_PEDAL && (option & 1) == PEDAL_ADC); }
  bool pedalHx711() const { return type == CONTROL_PEDAL && (option & 1) == PEDAL_HX711; }
  bool shifter() const { return type == CONTROL_SHIFTER_XY || type == CONTROL_SHIFTER_BTN; }

  uint8_t pushMode() const { return (uint8_t)((option >> 3) & 3); }
  uint8_t shifterCols() const { return (uint8_t)(option & 7); }
  uint8_t shifterGears() const {
    if (type == CONTROL_SHIFTER_XY) return (uint8_t)(shifterCols() * 2);
    if (type == CONTROL_SHIFTER_BTN) {
      const uint8_t n = sources();
      return n >= 2 ? (uint8_t)(n - 2) : 0;
    }
    return 0;
  }
  uint8_t shifterPushWire() const {
    return type == CONTROL_SHIFTER_XY ? src[2] : type == CONTROL_SHIFTER_BTN ? src[0] : UNUSED;
  }
  uint8_t shifterModeWire() const {
    return type == CONTROL_SHIFTER_XY ? src[3] : type == CONTROL_SHIFTER_BTN ? src[1] : UNUSED;
  }
  bool shifterPushAnalog() const {
    if (shifterPushWire() == UNUSED) return false;
    return type == CONTROL_SHIFTER_XY ? src[10] < UNUSED : mid <= AXIS_MAX;
  }
  bool shifterModeAnalog() const {
    if (shifterModeWire() == UNUSED) return false;
    return type == CONTROL_SHIFTER_XY ? src[11] < UNUSED : hi <= AXIS_MAX;
  }
  uint16_t shifterPushRest() const {
    return type == CONTROL_SHIFTER_XY ? (uint16_t)(src[10] * 16 + 8) : mid;
  }
  uint16_t shifterModeRest() const {
    return type == CONTROL_SHIFTER_XY ? (uint16_t)(src[11] * 16 + 8) : hi;
  }
  bool shifterHasSeq() const {
    return shifter() && (shifterModeWire() != UNUSED || (option & SHIFT_SEQ_SOFT) != 0);
  }
  uint8_t shifterHButtons() const {
    const uint8_t g = shifterGears();
    const uint8_t pm = pushMode();
    if (pm == SHIFT_PUSH_OFF) return g;
    if (pm == SHIFT_PUSH_REV) return (uint8_t)(g + 1);
    return (uint8_t)(g * 2);
  }

  uint8_t positions() const { return (uint8_t)(type == CONTROL_LADDER ? sources() - 1 : sources()); }

  // Leading entries of src[] that represent wires (may include UNUSED on shifters).
  uint8_t wireSlots() const {
    if (type == CONTROL_OFF) return 0;
    if (analog()) return 1;
    if (pedalHx711()) return 2;
    if (type == CONTROL_SHIFTER_XY) return 4;
    return sources();
  }
  bool slotIsAnalog(uint8_t k) const {
    if (analog()) return k == 0;
    if (pedalHx711()) return false;  // HX711 uses 2 digital pins (DT, SCK)
    if (type == CONTROL_SHIFTER_XY) {
      if (k == 0 || k == 1) return true;
      if (k == 2) return shifterPushAnalog();
      if (k == 3) return shifterModeAnalog();
    }
    if (type == CONTROL_SHIFTER_BTN) {
      if (k == 0) return shifterPushAnalog();
      if (k == 1) return shifterModeAnalog();
    }
    return false;
  }
  bool hasAnalog() const {
    if (analog() || pedalHx711() || type == CONTROL_SHIFTER_XY) return true;
    return type == CONTROL_SHIFTER_BTN && (shifterPushAnalog() || shifterModeAnalog());
  }

  uint8_t outputs() const {
    switch (type) {
      case CONTROL_BUTTON: return 1;
      case CONTROL_TOGGLE: return option ? 2 : 1;
      case CONTROL_ENCODER: return 2;
      case CONTROL_SWITCH:
      case CONTROL_LADDER: return option == TURN_UP_DOWN ? 2 : positions();
      case CONTROL_SHIFTER_XY:
      case CONTROL_SHIFTER_BTN: {
        uint8_t n = shifterHButtons();
        if (shifterHasSeq()) n = (uint8_t)(n + (pushMode() >= SHIFT_PUSH_DOUBLE ? 4 : 2));
        return n;
      }
      default: return 0;
    }
  }
};

static inline bool wireSourceValid(uint8_t s, bool isAnalog) {
  if (isAnalog) return s >= PIN_SOURCE && pinAnalog((uint8_t)(s - PIN_SOURCE));
  return s < LOCAL_BASE || (s >= PIN_SOURCE && pinAllowed((uint8_t)(s - PIN_SOURCE)));
}

static inline bool controlValid(const Control& c) {
  if (c.type == CONTROL_OFF) return true;
  if (c.type >= CONTROL_TYPES) return false;
  const uint8_t n = c.sources();

  if (c.type == CONTROL_SHIFTER_XY) {
    if (n != MAX_POSITIONS) return false;
    const uint8_t cols = c.shifterCols();
    if (cols < 2 || cols > 6) return false;
    if (c.deadzone < 20 || c.deadzone > 90) return false;
    if (c.lo > AXIS_MAX || c.mid > AXIS_MAX || c.hi > AXIS_MAX) return false;
    if (c.lo == c.mid || c.hi == c.mid || (c.hi > c.mid) == (c.lo > c.mid)) return false;
    for (uint8_t k = 0; k < cols; k++)
      if (c.src[4 + k] >= UNUSED) return false;
    if (c.out + c.outputs() > BUTTONS) return false;
  } else if (c.type == CONTROL_SHIFTER_BTN) {
    if (n < 4 || n > MAX_POSITIONS) return false;
    const uint8_t g = c.shifterGears();
    if (c.deadzone > 50) return false;
    if (c.mid > DIGITAL_MOD || c.hi > DIGITAL_MOD) return false;
    if (c.shifterHasSeq()) {
      const uint8_t dn = (uint8_t)(c.option & 7);
      if (dn >= g || c.lo >= g || dn == c.lo) return false;
    }
    if (c.out + c.outputs() > BUTTONS) return false;
  } else if (c.type == CONTROL_PEDAL) {
    const uint8_t need = c.pedalHx711() ? 2 : 1;
    if (n != need || c.out >= AXES || c.deadzone > 40 || c.mid > PEDAL_ROLE_CLUTCH) return false;
    if (((c.option >> 1) & 7) > 5) return false;
    if (c.lo == c.hi) return false;
    if (!c.pedalHx711() && (c.lo > AXIS_MAX || c.hi > AXIS_MAX)) return false;
    if (c.pedalHx711() && (c.lo > 32767 || c.hi > 32767 || c.src[0] < PIN_SOURCE || c.src[1] < PIN_SOURCE)) return false;
  } else {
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
  }

  const uint8_t ws = c.wireSlots();
  for (uint8_t i = 0; i < ws; i++) {
    const uint8_t s = c.src[i];
    if (s == UNUSED) {
      // Only optional modifier slots may be UNUSED.
      const bool optXY = c.type == CONTROL_SHIFTER_XY && (i == 2 || i == 3);
      const bool optBtn = c.type == CONTROL_SHIFTER_BTN && (i == 0 || i == 1);
      if (!optXY && !optBtn) return false;
      continue;
    }
    if (!wireSourceValid(s, c.slotIsAnalog(i))) return false;
    for (uint8_t j = 0; j < i; j++)
      if (c.src[j] != UNUSED && c.src[j] == s) return false;
  }
  return true;
}

static inline bool controlsShareWire(const Control& a, const Control& b) {
  const uint8_t wa = a.wireSlots(), wb = b.wireSlots();
  for (uint8_t i = 0; i < wa; i++) {
    if (a.src[i] == UNUSED) continue;
    for (uint8_t j = 0; j < wb; j++)
      if (b.src[j] != UNUSED && a.src[i] == b.src[j]) return true;
  }
  return false;
}

static inline bool usesPin(const Control& c, uint8_t pin) {
  const uint8_t ws = c.wireSlots();
  for (uint8_t i = 0; i < ws; i++)
    if (c.src[i] == PIN_SOURCE + pin) return true;
  return false;
}

class Controls {
 public:
  uint16_t axes[AXES];

  void begin(const Control* list) {
    list_ = list;
    locals_ = 0;
    nextAnalog_ = 0;
    nextSub_ = 0;
    memset(claimed_, 0, sizeof(claimed_));
    memset(state_, 0, sizeof(state_));
    for (uint8_t i = 0; i < AXES; i++) axes[i] = AXIS_MID;
    for (uint8_t i = 0; i < MAX_CONTROLS; i++) {
      const Control& c = list_[i];
      State& s = state_[i];
      s.position = s.candidate = s.next = NONE;
      if (c.type == CONTROL_OFF) continue;

      // Seed neutral analog baselines so boot frames never glitch a false gear.
      if (c.type == CONTROL_SHIFTER_XY) {
        s.reading = c.mid;
        s.reading2 = (uint16_t)(c.src[4 + c.shifterCols() / 2] * 16 + 8);
        s.reading3 = c.shifterPushAnalog() ? c.shifterPushRest() : AXIS_MID;
        s.reading4 = c.shifterModeAnalog() ? c.shifterModeRest() : AXIS_MID;
      } else if (c.type == CONTROL_SHIFTER_BTN) {
        s.reading3 = c.shifterPushAnalog() ? c.shifterPushRest() : AXIS_MID;
        s.reading4 = c.shifterModeAnalog() ? c.shifterModeRest() : AXIS_MID;
      }

      if (c.pedalHx711()) {
        const uint8_t dt = (uint8_t)(c.src[0] - PIN_SOURCE);
        const uint8_t sck = (uint8_t)(c.src[1] - PIN_SOURCE);
        halClaim(dt);
        halClaim(sck);
        hx711Begin(dt, sck);
        s.reading = c.lo;
        axes[c.out] = 0;
        continue;
      }
      if (c.type == CONTROL_PEDAL) axes[c.out] = 0;

      const uint8_t ws = c.wireSlots();
      for (uint8_t k = 0; k < ws; k++) {
        const uint8_t src = c.src[k];
        if (src == UNUSED) continue;
        if (c.slotIsAnalog(k)) {
          const uint8_t pin = (uint8_t)(src - PIN_SOURCE);
          halClaim(pin);
          halAnalogBegin(pin, false);
          continue;
        }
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

  // One analog reading per scan keeps every scan short, even with multi-sensor shifters.
  void readAnalog(uint16_t nowMs) {
    for (uint8_t n = 0; n < MAX_CONTROLS * 4; n++) {
      const uint8_t idx = nextAnalog_;
      const uint8_t sub = nextSub_;
      const Control& c = list_[idx];
      if (!c.hasAnalog()) {
        nextSub_ = 0;
        nextAnalog_ = (uint8_t)((idx + 1) % MAX_CONTROLS);
        continue;
      }
      if (++nextSub_ >= 4) {
        nextSub_ = 0;
        nextAnalog_ = (uint8_t)((idx + 1) % MAX_CONTROLS);
      }
      State& s = state_[idx];
      if (c.pedalHx711()) {
        if (sub != 0) continue;
        const uint8_t dt = (uint8_t)(c.src[0] - PIN_SOURCE);
        const uint8_t sck = (uint8_t)(c.src[1] - PIN_SOURCE);
        int32_t raw24 = 0;
        if (hx711Read(dt, sck, raw24)) {
          s.arrived = nowMs;
          pedalSample(c, s, hx711Pack(raw24), nowMs);
        } else if (s.phase && (uint16_t)(nowMs - s.arrived) >= 600) {
          // Stuck HX711 auto-recovery (from HeelToe): never freezes other sensors.
          hx711Reset(sck);
          s.arrived = nowMs;
        }
        return;
      }
      if (c.analog()) {
        if (sub != 0) continue;
        s.reading = halAnalogRead((uint8_t)(c.src[0] - PIN_SOURCE));
        if (c.type == CONTROL_AXIS)
          axis(c, s);
        else if (c.type == CONTROL_PEDAL)
          pedalSample(c, s, s.reading, nowMs);
        else
          ladder(c, s, nowMs);
        return;
      }
      if (c.type == CONTROL_SHIFTER_XY) {
        if (sub == 0) {
          s.reading = halAnalogRead((uint8_t)(c.src[0] - PIN_SOURCE));
          return;
        }
        if (sub == 1) {
          s.reading2 = halAnalogRead((uint8_t)(c.src[1] - PIN_SOURCE));
          return;
        }
        if (sub == 2 && c.shifterPushAnalog()) {
          s.reading3 = halAnalogRead((uint8_t)(c.src[2] - PIN_SOURCE));
          return;
        }
        if (sub == 3 && c.shifterModeAnalog()) {
          s.reading4 = halAnalogRead((uint8_t)(c.src[3] - PIN_SOURCE));
          return;
        }
      } else if (c.type == CONTROL_SHIFTER_BTN) {
        if (sub == 0 && c.shifterPushAnalog()) {
          s.reading3 = halAnalogRead((uint8_t)(c.src[0] - PIN_SOURCE));
          return;
        }
        if (sub == 1 && c.shifterModeAnalog()) {
          s.reading4 = halAnalogRead((uint8_t)(c.src[1] - PIN_SOURCE));
          return;
        }
      }
    }
  }

  void update(const Bits& raw, const Bits& settled, uint16_t nowMs, uint8_t tapMs, Buttons& out) {
    out.clear();
    for (uint8_t k = 0; k < sizeof(claimed_); k++)
      out.b[k] |= (uint8_t)(settled.b[k] & ~claimed_[k] & (k == 7 ? 0x0F : 0xFF));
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
        case CONTROL_SHIFTER_XY:
          shifterXY(c, s, settled, nowMs, tapMs, out);
          continue;
        case CONTROL_SHIFTER_BTN:
          shifterBtn(c, s, settled, nowMs, tapMs, out);
          continue;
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
  uint16_t readingX(uint8_t i) const { return state_[i].reading2; }

  // Returns live pedal percentage (0..100) for a given role (1=Throttle, 2=Brake, 3=Clutch), or -1 if unassigned.
  int8_t pedalPercent(uint8_t role) const {
    if (!list_) return -1;
    for (uint8_t i = 0; i < MAX_CONTROLS; i++) {
      const Control& c = list_[i];
      if (c.type == CONTROL_PEDAL && c.mid == role) {
        return (int8_t)(((uint32_t)axes[c.out] * 100u + 2047u) / AXIS_MAX);
      }
    }
    return -1;
  }

 private:
  static const int8_t MAX_QUEUE = 10;
  static const uint8_t LADDER_SETTLE_MS = 15;
  static const uint8_t SHIFTER_XY_SETTLE_MS = 12;
  static const int16_t HALL_ON_DELTA = 240;
  static const int16_t HALL_OFF_DELTA = 160;

  struct State {
    uint8_t in[MAX_POSITIONS];
    uint8_t position;   // switch position, encoder contacts, toggle state, or settled shifter gear
    uint8_t candidate;  // ladder/shifter: position waiting to settle
    uint8_t next;       // one button to tap, NONE for none
    uint8_t button;     // the one being tapped
    int8_t queue;       // taps still to do: positive on out, negative on out+1
    int8_t counts;
    uint8_t phase;      // 0 idle, 1 pressed, 2 released (for taps); 1 = axis initialised
    uint8_t shiftFlags; // bit0: Y row latched front/rear, bit1: push-down analog state, bit2: mode analog state, bit3: push latched in gear, bit4: seq tap armed
    uint16_t since;
    uint16_t arrived;
    uint16_t reading;
    uint16_t reading2;  // SHIFTER_XY: X raw
    uint16_t reading3;  // Shifter: analog Push-Down raw
    uint16_t reading4;  // Shifter: analog Mode SEQ raw
    float filtered;
    float zeroShift;    // Pedal auto-zero load-cell drift compensation
  };

  static bool readModifier(const Control& c, State& s, const Bits& settled, bool isMode) {
    const uint8_t wire = isMode ? c.shifterModeWire() : c.shifterPushWire();
    if (wire == UNUSED) return false;
    const bool isAn = isMode ? c.shifterModeAnalog() : c.shifterPushAnalog();
    if (!isAn) {
      const uint8_t slot = c.type == CONTROL_SHIFTER_XY ? (isMode ? 3 : 2) : (isMode ? 1 : 0);
      return settled.get(s.in[slot]);
    }
    const uint8_t bit = isMode ? 0x04 : 0x02;
    const uint16_t raw = isMode ? s.reading4 : s.reading3;
    const uint16_t rest = isMode ? c.shifterModeRest() : c.shifterPushRest();
    int16_t d = (int16_t)(raw - rest);
    if (d < 0) d = (int16_t)-d;
    bool on = (s.shiftFlags & bit) != 0;
    if (!on && d >= HALL_ON_DELTA) on = true;
    else if (on && d < HALL_OFF_DELTA) on = false;
    if (on) s.shiftFlags |= bit;
    else s.shiftFlags &= (uint8_t)~bit;
    return on;
  }

  static void emitShifter(const Control& c, State& s, uint8_t settledGear, int8_t seqDir, bool seqMode, bool pushedNow,
                          uint16_t nowMs, uint8_t tapMs, Buttons& out) {
    const uint8_t pm = c.pushMode();
    const uint8_t gears = c.shifterGears();
    const uint8_t hBtns = c.shifterHButtons();

    // Update push-down layer state (SMART LATCH keeps lower layer locked until Neutral!).
    const bool inAny = seqMode ? (seqDir >= 0) : (settledGear != NONE);
    if (!inAny) {
      if (pushedNow) s.shiftFlags |= 0x08;
      else s.shiftFlags &= (uint8_t)~0x08;
    } else if (pm == SHIFT_PUSH_LATCH) {
      if (pushedNow) s.shiftFlags |= 0x08;
    } else {
      if (pushedNow) s.shiftFlags |= 0x08;
      else s.shiftFlags &= (uint8_t)~0x08;
    }
    const bool latchedDown = (s.shiftFlags & 0x08) != 0;

    if (seqMode && c.shifterHasSeq()) {
      int8_t dir = seqDir;
      if (dir >= 0 && (c.option & SHIFT_SEQ_SWAP)) dir = (int8_t)(1 - dir);
      const uint8_t bonus = (pm >= SHIFT_PUSH_DOUBLE && latchedDown) ? 2 : 0;
      if (c.option & SHIFT_SEQ_TAP) {
        if (dir < 0) {
          s.shiftFlags &= (uint8_t)~0x10;
        } else if (!(s.shiftFlags & 0x10)) {
          s.shiftFlags |= 0x10;
          s.next = (uint8_t)(hBtns + bonus + dir);
        }
        tap(c, s, nowMs, tapMs, out);
      } else if (dir >= 0) {
        out.press((uint8_t)(c.out + hBtns + bonus + dir));
      }
      return;
    }

    // H-Pattern Mode
    if (settledGear == NONE) return;
    uint8_t idx = settledGear;
    if (pm == SHIFT_PUSH_REV) {
      if (latchedDown && settledGear == gears - 1) idx = gears;
    } else if (pm == SHIFT_PUSH_DOUBLE || pm == SHIFT_PUSH_LATCH) {
      if (latchedDown) idx = (uint8_t)(gears + settledGear);
    }
    out.press((uint8_t)(c.out + idx));
  }

  static void shifterXY(const Control& c, State& s, const Bits& settled, uint16_t nowMs, uint8_t tapMs, Buttons& out) {
    const bool pushedNow = readModifier(c, s, settled, false);
    const bool seqMode = ((c.option & SHIFT_SEQ_SOFT) != 0) || readModifier(c, s, settled, true);

    // 1. Classify Y axis (Front = +1, Rear = -1, Neutral = 0) with 8% hysteresis, polarity-independent.
    const int16_t dF = (int16_t)c.hi - (int16_t)c.mid;
    const int16_t dR = (int16_t)c.lo - (int16_t)c.mid;
    const int16_t dy = (int16_t)s.reading - (int16_t)c.mid;
    const bool engagedBefore = (s.shiftFlags & 0x01) != 0;
    const uint8_t pct = engagedBefore && c.deadzone > 10 ? (uint8_t)(c.deadzone - 8) : c.deadzone;
    const int16_t thF = (int16_t)((int32_t)(dF < 0 ? -dF : dF) * pct / 100);
    const int16_t thR = (int16_t)((int32_t)(dR < 0 ? -dR : dR) * pct / 100);

    int8_t row = 0;
    if (dF > 0) {
      if (dy >= thF) row = +1;
      else if (dy <= -thR) row = -1;
    } else {
      if (dy <= -thF) row = +1;
      else if (dy >= thR) row = -1;
    }
    if (row != 0) s.shiftFlags |= 0x01;
    else s.shiftFlags &= (uint8_t)~0x01;

    // 2. Determine raw candidate gear from nearest calibrated X column.
    uint8_t rawGear = NONE;
    if (row != 0) {
      const uint8_t cols = c.shifterCols();
      uint8_t bestCol = 0;
      uint16_t bestDist = 0xFFFF;
      for (uint8_t k = 0; k < cols; k++) {
        const int16_t target = (int16_t)(c.src[4 + k] * 16 + 8);
        int16_t d = (int16_t)s.reading2 - target;
        const uint16_t dist = (uint16_t)(d < 0 ? -d : d);
        if (dist < bestDist) {
          bestDist = dist;
          bestCol = k;
        }
      }
      rawGear = (uint8_t)(bestCol * 2 + (row > 0 ? 0 : 1));
    }

    // 3. Anti-misshift settle filter on gear entry (returning to Neutral is immediate).
    if (rawGear == NONE) {
      s.position = s.candidate = NONE;
    } else {
      if (rawGear != s.candidate) {
        s.candidate = rawGear;
        s.arrived = nowMs;
      }
      if (rawGear != s.position && (uint16_t)(nowMs - s.arrived) >= SHIFTER_XY_SETTLE_MS) s.position = rawGear;
    }

    const int8_t seqDir = s.position == NONE ? -1 : (int8_t)(s.position & 1);
    emitShifter(c, s, s.position, seqDir, seqMode, pushedNow, nowMs, tapMs, out);
  }

  static void shifterBtn(const Control& c, State& s, const Bits& settled, uint16_t nowMs, uint8_t tapMs, Buttons& out) {
    const bool pushedNow = readModifier(c, s, settled, false);
    const bool seqMode = ((c.option & SHIFT_SEQ_SOFT) != 0) || readModifier(c, s, settled, true);

    const uint8_t gears = c.shifterGears();
    uint8_t found = NONE;
    uint8_t countOn = 0;
    for (uint8_t k = 0; k < gears; k++) {
      if (settled.get(s.in[2 + k])) {
        found = k;
        countOn++;
      }
    }
    const uint8_t rawGear = countOn == 1 ? found : (countOn == 0 ? NONE : s.position);

    if (rawGear == NONE) {
      s.position = s.candidate = NONE;
    } else if (c.deadzone == 0) {
      s.position = s.candidate = rawGear;
    } else {
      if (rawGear != s.candidate) {
        s.candidate = rawGear;
        s.arrived = nowMs;
      }
      if (rawGear != s.position && (uint16_t)(nowMs - s.arrived) >= c.deadzone) s.position = rawGear;
    }

    int8_t seqDir = -1;
    if (s.position != NONE) {
      if (s.position == (uint8_t)(c.option & 7)) seqDir = 0;
      else if (s.position == (uint8_t)c.lo) seqDir = 1;
    }
    emitShifter(c, s, s.position, seqDir, seqMode, pushedNow, nowMs, tapMs, out);
  }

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

  // Ported from HeelToe: spike filter + adaptive steady-hold/fast-stab smoothing + auto-zero drift + 6 curves!
  void pedalSample(const Control& c, State& s, uint16_t x, uint16_t nowMs) {
    const float span = (float)c.hi - (float)c.lo;
    const float absSpan = span < 0 ? -span : span;
    if (absSpan < 1.0f) return;

    // 1. Load-cell glitch spike rejection: wait one sample if a jump exceeds 50% of travel.
    if (c.pedalHx711() && s.phase && !(s.shiftFlags & 1)) {
      const float jump = (float)x - (float)s.reading;
      if ((jump < 0 ? -jump : jump) > absSpan * 0.5f) {
        s.shiftFlags |= 1;
        return;
      }
    }
    s.shiftFlags &= (uint8_t)~1;
    s.reading = x;

    // 2. Adaptive steady-hold / fast-stab filter (smooth while resting, zero lag on sharp stab).
    if (!s.phase) {
      s.phase = 1;
      s.filtered = (float)x;
      s.zeroShift = 0.0f;
      s.since = nowMs;
    } else {
      const uint8_t sm = (uint8_t)((c.option >> 5) & 3);  // 0=off, 1=light, 2=med, 3=heavy
      static const float BASE_A[4] = {1.0f, 0.28f, 0.12f, 0.05f};
      const float err = (float)x - s.filtered;
      const float band = absSpan * 0.02f;
      float e = band > 0 ? (err < 0 ? -err : err) / band : 1.0f;
      if (e > 1.0f) e = 1.0f;
      const float a = BASE_A[sm];
      s.filtered += (a + (1.0f - a) * e * e) * err;
    }

    // 3. Optional load-cell auto-zero drift trim (within 3% of zero after 2 s rest).
    if (c.option & 0x10) {
      const float off = s.filtered - (float)c.lo - s.zeroShift;
      if ((off < 0 ? -off : off) < absSpan * 0.03f) {
        if ((uint16_t)(nowMs - s.since) >= 2000) {
          s.zeroShift += off * 0.01f;
          const float lim = absSpan * 0.05f;
          if (s.zeroShift > lim) s.zeroShift = lim;
          if (s.zeroShift < -lim) s.zeroShift = -lim;
        }
      } else {
        s.since = nowMs;
      }
    } else {
      s.zeroShift = 0.0f;
    }

    // 4. Normalize + deadzone + fast curve (no heavy powf() on AVR!).
    const float edge = c.deadzone * 0.01f;
    float v = (s.filtered - s.zeroShift - (float)c.lo) / span;
    v = (v - edge) / (1.0f - 2.0f * edge);
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;

    const uint8_t curve = (uint8_t)((c.option >> 1) & 7);
    if (curve == 1) v = 0.65f * v + 0.35f * v * v;                       // Soft progressive
    else if (curve == 2) v = 0.30f * v + 0.70f * v * v;                  // Hydraulic progressive
    else if (curve == 3) v = 0.50f * v * v + 0.50f * v * v * v;          // Deep trail-brake
    else if (curve == 4) { const float inv = 1.0f - v; v = 1.0f - inv * inv; }  // Quick-bite digressive
    else if (curve == 5) v = v * v * (3.0f - 2.0f * v);                  // S-curve

    const uint16_t outVal = (uint16_t)(v * AXIS_MAX + 0.5f);
    axes[c.out] = outVal;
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
  uint8_t nextSub_ = 0;
};

}  // namespace fs165
