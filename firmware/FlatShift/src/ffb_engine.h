// SPDX-License-Identifier: GPL-3.0-or-later
// Active Racecar Dual-775 Force-Feedback Shifter Engine (8.0:1 Mod 1.5 Herringbone
// + dual AS5600 12-bit magnetic encoders + dual BTS7960 43A H-bridges on ESP32-S3).
//
// Dormant-until-enabled isolation: compiled on ESP32-S3 & Host when FS_HAS_FFB == 1.
// Runs at 1 kHz on Core 0 on ESP32-S3 (and steps deterministically on FLATSHIFT_HOST).
#pragma once

#include "config.h"

#if FS_HAS_FFB

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(FS_PLATFORM_ESP32)
#include <Wire.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

namespace fs165 {

// Hardware pin allocation on ESP32-S3 (reserved out of PINS[] in board.h)
static const uint8_t FFB_Y_RPWM = 4;
static const uint8_t FFB_Y_LPWM = 5;
static const uint8_t FFB_Y_EN   = 6;
static const uint8_t FFB_X_RPWM = 7;
static const uint8_t FFB_X_LPWM = 15;
static const uint8_t FFB_X_EN   = 16;
static const uint8_t FFB_Y_SDA  = 8;
static const uint8_t FFB_Y_SCL  = 9;
static const uint8_t FFB_X_SDA  = 10;
static const uint8_t FFB_X_SCL  = 11;
static const uint8_t FFB_PUSH_PIN = 12;
static const uint8_t FFB_SIM_RX = 17;
static const uint8_t FFB_SIM_TX = 18;

static const float FFB_GEAR_RATIO = 8.0f;       // 12T:96T Mod 1.5 herringbone
static const float FFB_Y_MAX_DEG  = 16.5f;      // +/-16.5 deg -> 264 deg motor (< 360)
static const float FFB_COL_DEG[4] = {-14.0f, 0.0f, 14.0f, 28.0f};  // 42 deg -> 336 deg motor (< 360)

enum FfbProfile : uint8_t {
  FFB_DAILY   = 0,  // Light city daily driver (~0.5-0.7 kgf, damped soft stop)
  FFB_SPORT   = 1,  // Crisp sports car (~1.5 kgf, firm mechanical notch)
  FFB_RACECAR = 2,  // Heavy dogbox racecar (~2.8-4.2 kgf, active over-center THONK slam!)
  FFB_TRUCK   = 3,  // Heavy ETS2/ATS truck (weighted throw + diesel rumble + pneumatic latch pulse)
};

struct FfbTelemetry {
  uint16_t rpm = 0;
  uint16_t redline = 7000;
  uint8_t clutchPct = 100;   // 100 = fully pressed (safe default when no sim connected)
  uint8_t throttlePct = 0;
  uint16_t speedKmh = 0;
  int8_t simGear = 0;        // -1=R, 0=N, 1..16
  uint8_t flags = 0;         // bit 0: dogbox (no clutch needed on lift), bit 1: force seq
  uint32_t lastMs = 0;
};

struct FfbSnapshot {
  float yDeg = 0.0f;
  float xDeg = 0.0f;
  float velY = 0.0f;
  float velX = 0.0f;
  int16_t pwmY = 0;          // -1023..+1023 (signed motor command)
  int16_t pwmX = 0;          // -1023..+1023 (0 inside physical gear lanes |Y| > 5 deg!)
  uint16_t rawY = 2048;
  uint16_t rawX = 2048;
  uint16_t heat = 0;         // 0..1000 virtual thermal accumulator (tapers > 3 s stall)
  int8_t gear = -1;          // -1=Neutral, 0..7=H-gears (1..7, R), 100=Seq-, 101=Seq+
  bool pushDown = false;
  bool pushLatched = false;
  bool lockedOut = false;
  bool grinding = false;
  bool kickingOut = false;
  bool sensorsOk = false;
};

class FfbEngine {
 public:
  void begin(const Config& cfg) {
    cfg_ = cfg;
    resetRuntime();
    syncEnabled(cfg);
  }

  // Dormant-until-enabled: touches ZERO hardware pins, ZERO I2C, ZERO PWM, and spawns
  // ZERO Core 0 task until cfg.ffbEnable == 1! Disabling immediately cuts motor EN low.
  void syncEnabled(const Config& cfg) {
    cfg_ = cfg;
    const bool want = cfg.ffbEnable != 0;
    if (!want) {
      enabled_ = false;
      resetRuntime();
#if defined(FS_PLATFORM_ESP32)
      if (hwInit_) {
        writePwm(FFB_Y_RPWM, FFB_Y_LPWM, 0, 1, 0);
        writePwm(FFB_X_RPWM, FFB_X_LPWM, 2, 3, 0);
        digitalWrite(FFB_Y_EN, LOW);
        digitalWrite(FFB_X_EN, LOW);
      }
#endif
      return;
    }
#if defined(FS_PLATFORM_ESP32)
    if (!hwInit_) {
      pinMode(FFB_Y_EN, OUTPUT);
      pinMode(FFB_X_EN, OUTPUT);
      digitalWrite(FFB_Y_EN, LOW);
      digitalWrite(FFB_X_EN, LOW);
      pinMode(FFB_PUSH_PIN, INPUT_PULLUP);
      setupPwmPin(FFB_Y_RPWM, 0);
      setupPwmPin(FFB_Y_LPWM, 1);
      setupPwmPin(FFB_X_RPWM, 2);
      setupPwmPin(FFB_X_LPWM, 3);
      Wire.begin(FFB_Y_SDA, FFB_Y_SCL, 400000);
      Wire1.begin(FFB_X_SDA, FFB_X_SCL, 400000);
      Wire.setTimeOut(5);
      Wire1.setTimeOut(5);
      Serial1.begin(115200, SERIAL_8N1, FFB_SIM_RX, FFB_SIM_TX);
      hwInit_ = true;
    }
    digitalWrite(FFB_Y_EN, HIGH);
    digitalWrite(FFB_X_EN, HIGH);
    enabled_ = true;
    if (!task_) {
      xTaskCreatePinnedToCore(taskEntry, "ffb1k", 4096, this, 3, &task_, 0);
    }
#else
    enabled_ = true;
#endif
  }

  void applyConfig(const Config& cfg) { syncEnabled(cfg); }
  bool enabled() const { return enabled_; }
  bool simLive(uint32_t nowMs) const { return tel_.lastMs != 0 && (uint32_t)(nowMs - tel_.lastMs) < 2500; }

  void setTelemetry(uint16_t rpm, uint16_t redline, uint8_t clutchPct, uint8_t throttlePct,
                    uint16_t speedKmh, int8_t simGear, uint8_t flags, uint32_t nowMs) {
    tel_.rpm = rpm;
    tel_.redline = redline < 1000 ? 7000 : redline;
    tel_.clutchPct = clutchPct > 100 ? 100 : clutchPct;
    tel_.throttlePct = throttlePct > 100 ? 100 : throttlePct;
    tel_.speedKmh = speedKmh;
    tel_.simGear = simGear;
    tel_.flags = flags;
    tel_.lastMs = nowMs;
  }

  void triggerTestPulse(uint32_t nowMs) { testUntilMs_ = nowMs + 110; }

  void captureNeutral(Config& cfg) {
    cfg.ffbZeroY = snap_.rawY;
    cfg.ffbZeroX = snap_.rawX;
    cfg_ = cfg;
  }

  // Deterministic 1 ms physics tick (called from Core 0 task on ESP32-S3 or directly in host tests).
  void step(uint32_t nowMs, uint16_t rawY, uint16_t rawX, bool pushDown, bool sensorsOk = true) {
    snap_.rawY = rawY & 0x0FFF;
    snap_.rawX = rawX & 0x0FFF;
    snap_.sensorsOk = sensorsOk;
    snap_.pushDown = pushDown;

    if (!sensorsOk) {
      snap_.pwmY = 0;
      snap_.pwmX = 0;
      snap_.gear = -1;
      snap_.lockedOut = false;
      snap_.grinding = false;
      snap_.kickingOut = false;
      return;
    }

    // 1. Convert 12-bit AS5600 motor angle to shifter stick angle via 8.0:1 ratio (no homing needed!)
    const float yDeg = wrapDelta12(snap_.rawY, cfg_.ffbZeroY) * (360.0f / 4096.0f) / FFB_GEAR_RATIO;
    const float xDeg = wrapDelta12(snap_.rawX, cfg_.ffbZeroX) * (360.0f / 4096.0f) / FFB_GEAR_RATIO;
    const float dtS = 0.001f;
    snap_.velY = 0.78f * snap_.velY + 0.22f * ((yDeg - prevY_) / dtS);
    snap_.velX = 0.78f * snap_.velX + 0.22f * ((xDeg - prevX_) / dtS);
    prevY_ = yDeg;
    prevX_ = xDeg;
    snap_.yDeg = yDeg;
    snap_.xDeg = xDeg;

    const float absY = fabsf(yDeg);
    const float signY = yDeg >= 0.0f ? 1.0f : -1.0f;
    const bool seqMode = (cfg_.ffbSeq != 0) || ((tel_.flags & 2) != 0);
    const bool simLive = (tel_.lastMs != 0) && ((uint32_t)(nowMs - tel_.lastMs) < 2500);

    // 2. Pneumatic truck range-latch pulse on push-down edge in Neutral
    if (pushDown && !prevPush_ && absY < 5.0f && cfg_.ffbProfile == FFB_TRUCK) {
      pneumaticUntilMs_ = nowMs + 25;
    }
    prevPush_ = pushDown;

    // 3. Determine active column (0..3) and Layer 2 hands-free latch
    int8_t col = 1;
    float bestDist = 1e9f;
    for (int8_t c = 0; c < 4; c++) {
      const float d = fabsf(xDeg - FFB_COL_DEG[c]);
      if (d < bestDist) { bestDist = d; col = c; }
    }
    if (absY < 4.5f) {
      snap_.pushLatched = false;
      inGear_ = -1;
    } else if (absY >= 6.5f && pushDown && cfg_.ffbPushMode == 3) {
      snap_.pushLatched = true;
    }

    // 4. Check real gearbox clutch lockout / synchro mismatch (only in H-pattern when sim is live)
    const bool dogboxCar = (tel_.flags & 1) != 0;
    const bool clutchClosed = simLive && (tel_.clutchPct < 45) && (tel_.speedKmh > 3 || tel_.rpm > 600);
    const bool synchroBad = clutchClosed && !dogboxCar && (cfg_.ffbLockout != 0);
    const bool tryingEnter = !seqMode && (inGear_ < 0) && (absY > 5.5f) && (signY * snap_.velY > -15.0f);
    snap_.lockedOut = synchroBad && tryingEnter;
    snap_.grinding = snap_.lockedOut && (absY > 7.0f);

    // Trigger missed-shift active kick-out if forced past detent while locked out!
    if (snap_.lockedOut && absY > 11.0f && nowMs >= kickUntilMs_) {
      kickUntilMs_ = nowMs + 110;
      kickDir_ = -signY;
    }
    snap_.kickingOut = (nowMs < kickUntilMs_) && (absY > 2.5f);

    // 5. Compute Y-axis normalized force (-1.0..+1.0)
    float forceY = 0.0f;
    bool allowBurst = false;

    if (nowMs < testUntilMs_) {
      // Interactive "Test FFB thonk" pulse from configurator (brief crisp kick + return)
      forceY = ((nowMs % 60) < 30) ? 0.65f : -0.65f;
      allowBurst = true;
    } else if (snap_.kickingOut) {
      // Active missed-shift ejection back toward neutral!
      forceY = kickDir_ * 0.92f;
      allowBurst = true;
    } else if (seqMode) {
      // Crisp symmetric spring-return sequential detent (push/pull)
      const float peakDeg = 7.5f;
      if (absY < peakDeg) {
        forceY = -signY * (0.18f + 0.65f * (absY / peakDeg));
      } else {
        forceY = -signY * (0.45f + 0.35f * ((absY - peakDeg) / 9.0f));
      }
      forceY -= clampf(snap_.velY * 0.0022f, -0.25f, 0.25f);
    } else {
      // H-Pattern 4-Profile Tactile Feel Curve
      float wallPeak = 0.55f, detentDeg = 7.5f, pullIn = 0.35f, dampEnd = 0.0025f;
      if (cfg_.ffbProfile == FFB_DAILY) {
        wallPeak = 0.24f; detentDeg = 6.5f; pullIn = 0.14f; dampEnd = 0.0065f;
      } else if (cfg_.ffbProfile == FFB_SPORT) {
        wallPeak = 0.54f; detentDeg = 7.5f; pullIn = 0.38f; dampEnd = 0.0030f;
      } else if (cfg_.ffbProfile == FFB_RACECAR) {
        wallPeak = 0.92f; detentDeg = 8.0f; pullIn = 0.85f; dampEnd = 0.0006f;  // True racecar THONK slam!
      } else {  // FFB_TRUCK
        wallPeak = 0.48f; detentDeg = 8.5f; pullIn = 0.32f; dampEnd = 0.0045f;
      }

      if (absY < 2.0f) {
        // Light neutral centering
        forceY = -yDeg * 0.06f;
      } else if (absY < detentDeg) {
        // Steep breakaway resistance rising to detent crest
        const float u = (absY - 2.0f) / (detentDeg - 2.0f);
        forceY = -signY * wallPeak * (0.25f + 0.75f * u * u);
        if (cfg_.ffbProfile == FFB_RACECAR && u > 0.65f) allowBurst = true;
      } else {
        // Past detent crest: active over-center pull-in toward physical slot stop!
        const float past = clampf((absY - detentDeg) / (FFB_Y_MAX_DEG - detentDeg), 0.0f, 1.0f);
        forceY = +signY * pullIn * (1.0f - 0.55f * past);
        if (cfg_.ffbProfile == FFB_RACECAR && past < 0.75f) allowBurst = true;
        // City Daily soft-stop damping in final 3 deg so stick glides quietly without banging
        if (absY > (FFB_Y_MAX_DEG - 3.5f)) {
          forceY -= clampf(snap_.velY * dampEnd, -0.35f, 0.35f);
        }
      }

      // Clutch lockout barrier + 40 Hz bipolar gear grind + synchro drag
      if (snap_.lockedOut) {
        forceY = -signY * 0.92f;
        allowBurst = true;
        if (snap_.grinding && cfg_.ffbGrind > 0) {
          // 40 Hz crisp square/sawtooth grind chatter (25 ms period)
          const float gAmp = (cfg_.ffbGrind / 100.0f) * 0.55f;
          forceY += ((nowMs % 25) < 12) ? gAmp : -gAmp;
        }
      } else if (simLive && tryingEnter && tel_.rpm > 1200 && tel_.clutchPct < 80) {
        // Synchro drag proportional to shift velocity when rev-match/clutch is borderline
        forceY -= clampf(snap_.velY * 0.0045f, -0.45f, 0.45f);
      }

      // Engine-load exit lock: hard to pull out of gear under heavy WOT throttle!
      if (simLive && inGear_ >= 0 && absY > 10.0f && tel_.throttlePct > 65 && tel_.clutchPct < 30) {
        const float loadFactor = (tel_.throttlePct - 65) / 35.0f;
        forceY += signY * (0.28f + 0.38f * loadFactor);
      }

      // Pneumatic range-latch "ka-thump" in Truck mode
      if (nowMs < pneumaticUntilMs_) {
        forceY += 0.50f;
        allowBurst = true;
      }

      // Subtle engine RPM / diesel idle vibration
      if (cfg_.ffbVib > 0 && (simLive || cfg_.ffbProfile == FFB_TRUCK)) {
        const float rpmFrac = simLive ? clampf((float)tel_.rpm / (float)tel_.redline, 0.0f, 1.1f) : 0.25f;
        const uint32_t periodMs = (uint32_t)clampf(48.0f - 30.0f * rpmFrac, 14.0f, 50.0f);
        const float vibAmp = (cfg_.ffbVib / 100.0f) * (0.04f + 0.09f * rpmFrac);
        forceY += ((nowMs % periodMs) < (periodMs / 2)) ? vibAmp : -vibAmp;
      }
    }

    // 6. Compute X-axis normalized force — STRICT ZERO-FIGHTING RULE inside gear lanes (|Y| > 5 deg)!
    float forceX = 0.0f;
    if (absY <= 5.0f) {
      if (seqMode) {
        // Firm centering wall holding stick cleanly on Column 2 (0 deg) in Sequential mode
        forceX = clampf(-xDeg * 0.09f - snap_.velX * 0.003f, -0.75f, 0.75f);
      } else {
        // Smooth neutral centering spring toward Column 2 (0 deg) + subtle column notches
        const float spring = -xDeg * 0.022f;
        const float nearest = FFB_COL_DEG[col];
        const float notch = -(xDeg - nearest) * 0.030f;
        forceX = clampf(spring + notch - snap_.velX * 0.002f, -0.55f, 0.55f);
      }
    } else {
      forceX = 0.0f;  // Physical gate walls guide X inside gear slots — NEVER fight the plate!
    }

    // 7. Apply global FFB gain + 3-second stall thermal taper safety
    const float gain = cfg_.ffbGain / 100.0f;
    float cmdY = clampf(forceY * gain, -1.0f, 1.0f);
    float cmdX = clampf(forceX * gain, -1.0f, 1.0f);

    const float maxCont = clampf(cfg_.ffbMaxPwm / 100.0f, 0.15f, 0.95f);
    const float peakCap = allowBurst ? 0.92f : maxCont;
    const float peakMag = fmaxf(fabsf(cmdY), fabsf(cmdX));

    // Virtual thermal accumulator: ~2500 ms of sustained > maxCont stall ramps heat_ -> 1000 (PLA-safe < 45 C!)
    if (peakMag > maxCont * 0.85f) {
      if (heat_ < 1000) heat_ = (uint16_t)(heat_ + (peakMag > maxCont ? 1 : 0) + (peakMag > 0.30f ? 1 : 0));
      if (heat_ > 1000) heat_ = 1000;
    } else if (heat_ > 0) {
      heat_ = heat_ > 2 ? (uint16_t)(heat_ - 2) : 0;
    }
    snap_.heat = heat_;

    // Taper smoothly down to ~15% duty if stalled > ~2.5 s (heat_ > 500) so PLA motor mounts never soften!
    float thermalScale = 1.0f;
    if (heat_ > 500) {
      thermalScale = 1.0f - 0.72f * ((float)(heat_ - 500) / 500.0f);
    }
    const float finalCap = fminf(peakCap, maxCont * thermalScale + (allowBurst && heat_ < 500 ? 0.50f : 0.0f));
    cmdY = clampf(cmdY, -finalCap, finalCap);
    cmdX = clampf(cmdX, -finalCap, finalCap);

    snap_.pwmY = (int16_t)(cmdY * 1023.0f);
    snap_.pwmX = (int16_t)(cmdX * 1023.0f);

    // 8. Compute validated HID gear state (suppresses locked-out / kicking-out gears!)
    if (snap_.lockedOut || snap_.kickingOut) {
      snap_.gear = -1;
    } else if (seqMode) {
      if (yDeg >= 10.5f) snap_.gear = 100;       // Seq Down (Forward)
      else if (yDeg <= -10.5f) snap_.gear = 101; // Seq Up (Pull Back)
      else snap_.gear = -1;
    } else {
      if (absY >= 11.5f) {
        inGear_ = (int8_t)(col * 2 + (yDeg >= 0.0f ? 0 : 1));  // 0..7 = Gears 1..7, R
        snap_.gear = inGear_;
      } else if (absY < 7.5f) {
        inGear_ = -1;
        snap_.gear = -1;
      } else {
        snap_.gear = inGear_;
      }
    }
  }

  // Writes validated FFB shifter buttons directly into FlatShift's HID report (no-op when dormant!).
  void applyHidButtons(Buttons& out) const {
    if (!enabled_ || snap_.gear < 0) return;
    const uint8_t base = cfg_.ffbOut;
    const uint8_t pm = cfg_.ffbPushMode;
    const bool pd = (pm == 3) ? (snap_.pushDown || snap_.pushLatched) : snap_.pushDown;
    uint8_t idx = 255;
    if (snap_.gear >= 100) {
      // Sequential buttons sit right after the H-pattern block
      const uint8_t hBtns = (pm == 0) ? 8 : (pm == 1 ? 9 : 16);
      idx = (uint8_t)(hBtns + (snap_.gear - 100) + ((pm >= 2 && pd) ? 2 : 0));
    } else {
      const uint8_t g = (uint8_t)snap_.gear;  // 0..7
      if (pm == 1 && pd && g == 7) idx = 8;
      else if (pm >= 2 && pd) idx = (uint8_t)(8 + g);
      else idx = g;
    }
    const uint8_t btn = (uint8_t)(base + idx);
    out.press(btn);
  }

  const FfbSnapshot& snapshot() const { return snap_; }

 private:
  static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

  static inline float wrapDelta12(uint16_t cur, uint16_t zero) {
    int16_t d = (int16_t)cur - (int16_t)zero;
    if (d > 2048) d -= 4096;
    if (d < -2048) d += 4096;
    return (float)d;
  }

  void resetRuntime() {
    prevY_ = prevX_ = 0.0f;
    prevPush_ = false;
    heat_ = 0;
    inGear_ = -1;
    kickUntilMs_ = 0;
    testUntilMs_ = 0;
    pneumaticUntilMs_ = 0;
    snap_ = FfbSnapshot();
  }

#if defined(FS_PLATFORM_ESP32)
  static void setupPwmPin(uint8_t pin, uint8_t ch) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    (void)ch;
    ledcAttach(pin, 20000, 10);
    ledcWrite(pin, 0);
#else
    ledcSetup(ch, 20000, 10);
    ledcAttachPin(pin, ch);
    ledcWrite(ch, 0);
#endif
  }

  static void writePwm(uint8_t rpin, uint8_t lpin, uint8_t rch, uint8_t lch, int16_t val) {
    const uint16_t mag = (uint16_t)(val < 0 ? -val : val);
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    (void)rch; (void)lch;
    ledcWrite(rpin, val > 0 ? mag : 0);
    ledcWrite(lpin, val < 0 ? mag : 0);
#else
    (void)rpin; (void)lpin;
    ledcWrite(rch, val > 0 ? mag : 0);
    ledcWrite(lch, val < 0 ? mag : 0);
#endif
  }

  static bool readAS5600(TwoWire& bus, uint16_t& out) {
    bus.beginTransmission(0x36);
    bus.write(0x0C);
    if (bus.endTransmission(false) != 0) return false;
    if (bus.requestFrom((uint8_t)0x36, (uint8_t)2) != 2) return false;
    const uint8_t hi = bus.read();
    const uint8_t lo = bus.read();
    out = (uint16_t)(((hi & 0x0F) << 8) | lo);
    return true;
  }

  void pollSimUart(uint32_t nowMs) {
    while (Serial1.available() > 0) {
      const char ch = (char)Serial1.read();
      if (ch == '\n' || ch == '\r') {
        if (simLen_ > 0) {
          simBuf_[simLen_] = 0;
          parseSimLine(simBuf_, nowMs);
          simLen_ = 0;
        }
      } else if (simLen_ < sizeof(simBuf_) - 1) {
        simBuf_[simLen_++] = ch;
      } else {
        simLen_ = 0;
      }
    }
  }

  void parseSimLine(char* s, uint32_t nowMs) {
    // Format: "sim <rpm> <redline> <clutch> <throttle> <speed> <gear> [flags]"
    if (strncmp(s, "sim ", 4) != 0) return;
    char* p = s + 4;
    long v[7] = {0, 7000, 100, 0, 0, 0, 0};
    for (uint8_t i = 0; i < 7; i++) {
      while (*p == ' ') p++;
      if (!*p) break;
      char* end = nullptr;
      v[i] = strtol(p, &end, 10);
      if (end == p) break;
      p = end;
    }
    setTelemetry((uint16_t)v[0], (uint16_t)v[1], (uint8_t)v[2], (uint8_t)v[3],
                 (uint16_t)v[4], (int8_t)v[5], (uint8_t)v[6], nowMs);
  }

  static void taskEntry(void* arg) {
    auto* self = static_cast<FfbEngine*>(arg);
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
      if (!self->enabled_) {
        vTaskDelay(pdMS_TO_TICKS(50));
        lastWake = xTaskGetTickCount();
        continue;
      }
      const uint32_t nowMs = millis();
      self->pollSimUart(nowMs);
      uint16_t ry = self->snap_.rawY, rx = self->snap_.rawX;
      const bool okY = readAS5600(Wire, ry);
      const bool okX = readAS5600(Wire1, rx);
      const bool pushDown = (digitalRead(FFB_PUSH_PIN) == LOW);
      self->step(nowMs, ry, rx, pushDown, okY && okX);
      writePwm(FFB_Y_RPWM, FFB_Y_LPWM, 0, 1, self->snap_.pwmY);
      writePwm(FFB_X_RPWM, FFB_X_LPWM, 2, 3, self->snap_.pwmX);
      vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(1));
    }
  }

  TaskHandle_t task_ = nullptr;
  bool hwInit_ = false;
  char simBuf_[80] = {0};
  uint8_t simLen_ = 0;
#endif

  volatile bool enabled_ = false;
  Config cfg_;
  FfbTelemetry tel_;
  FfbSnapshot snap_;
  float prevY_ = 0.0f;
  float prevX_ = 0.0f;
  bool prevPush_ = false;
  uint16_t heat_ = 0;
  int8_t inGear_ = -1;
  uint32_t kickUntilMs_ = 0;
  float kickDir_ = 0.0f;
  uint32_t testUntilMs_ = 0;
  uint32_t pneumaticUntilMs_ = 0;
};

}  // namespace fs165

#endif  // FS_HAS_FFB
