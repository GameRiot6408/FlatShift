// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the real firmware against simulated shift registers. See tests/run.sh.
#include <random>

#include "Arduino.h"
#include "app.h"

static int failures = 0, checks = 0;
#define CHECK(cond)                                            \
  do {                                                         \
    checks++;                                                  \
    if (!(cond)) {                                             \
      failures++;                                              \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                          \
  } while (0)

static std::mt19937 rng(99);

struct Rig {
  fs165::App* app;
  explicit Rig(bool known = true, sim::Board b = sim::Board()) {
    sim::nowUs = 1000;
    sim::board = b;
    sim::fights = 0;
    for (auto& p : sim::pins) p = sim::Pin();
    for (auto& g : sim::grounded) g = false;
    for (auto& v : sim::pot) v = -1;
    for (auto& h : sim::hx711) h = 0;
    for (auto& hr : sim::hx711Ready) hr = false;
    sim::hiss = [] { return 0; };
    Serial = MockSerial();
    Serial1 = MockSerial();
    memset(&fs165::hostStore, 0, sizeof(fs165::hostStore));
    if (known) {
      fs165::Config c;
      fs165::defaultConfig(c);
      c.pins = {(uint8_t)b.data, (uint8_t)b.clk, (uint8_t)b.load};
      c.chips = (uint8_t)b.chips;
      c.pinsKnown = 1;
      fs165::saveConfig(c);
    }
    boot();
  }
  void boot() {
    app = new fs165::App();
    app->setup();
  }
  void reboot() {
    delete app;
    boot();
  }
  ~Rig() { delete app; }
  void run(uint32_t us) {
    const uint64_t end = sim::nowUs + us;
    while (sim::nowUs < end) {
      app->loop();
      sim::nowUs += 50;
    }
  }
  void ms(uint32_t n) { run(n * 1000); }
  std::string send(const std::string& line) {
    Serial.tx.clear();
    Serial.rx += line + "\n";
    ms(30);
    return Serial.tx;
  }
  std::vector<uint32_t>& got() { return app->host.got; }
  // What the PC sees, decoded from the last report as the PC would.
  const uint8_t* last() { return app->host.reports.back().bytes; }
  uint64_t buttons() {
    uint64_t v;
    memcpy(&v, last(), 8);
    return v & ((1ull << 60) - 1);
  }
  int hat() { return last()[7] >> 4; }
  int axis(int i) {
    const uint8_t* p = last() + 8 + i * 12 / 8;
    return i % 2 ? p[0] >> 4 | p[1] << 4 : p[0] | (p[1] & 15) << 8;
  }
  // Presses of button b (0-based) since report number `from`.
  int presses(int b, size_t from) {
    int n = 0;
    bool was = false;
    for (size_t k = from; k < app->host.reports.size(); k++) {
      const bool now = app->host.reports[k].bytes[b / 8] >> (b % 8) & 1;
      n += now && !was;
      was = now;
    }
    return n;
  }
  size_t mark() { return app->host.reports.size(); }
  bool control(const std::string& args) { return send("control " + args).find("\"ok\"") != std::string::npos; }
};
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

static void multiPress() {
  for (bool low : {true, false}) {
    sim::Board b;
    b.activeLow = low;
    Rig r(true, b);
    r.ms(20);
    CHECK(r.buttons() == 0);
    // Every pair, then random handfuls, then all 24 at once.
    for (int i = 0; i < 24; i++)
      for (int j = 0; j < i; j++) {
        sim::board.pressed = 1u << i | 1u << j;
        r.ms(6);
        CHECK(r.got().back() == sim::board.pressed);
      }
    for (int n = 0; n < 200; n++) {
      sim::board.pressed = rng() & 0xFFFFFF;
      r.ms(6);
      CHECK(r.got().back() == sim::board.pressed);
    }
    sim::board.pressed = 0xFFFFFF;
    r.ms(6);
    CHECK(r.got().back() == 0xFFFFFF);
    sim::board.pressed = 0;
    r.ms(6);
    CHECK(r.got().back() == 0);
  }
}

static void pressIsImmediate() {
  Rig r;
  r.ms(20);
  uint32_t worst = 0;
  for (int n = 0; n < 200; n++) {
    r.run(rng() % 700);
    const uint32_t want = (uint32_t)r.buttons() ^ (1u << (n % 24));
    sim::board.pressed = want;
    const uint64_t t = sim::nowUs;
    while (r.got().back() != want && sim::nowUs - t < 20000) r.run(50);
    worst = std::max(worst, (uint32_t)(sim::nowUs - t));
    r.ms(8);
  }
  printf("  contact to report, worst: %u us\n", worst);
  CHECK(worst <= 600);
}

static void bounceGivesOneReport() {
  Rig r;
  r.ms(20);
  for (int n = 0; n < 50; n++) {
    const size_t before = r.got().size();
    for (int half = 0; half < 2; half++) {
      const uint32_t final = half ? 0 : 1u << 3;
      for (int k = 0; k < 20; k++) {  // 4 ms of chatter
        sim::board.pressed = k % 2 ? final ^ (1u << 3) : final;
        r.run(200);
      }
      sim::board.pressed = final;
      r.ms(30);
    }
    CHECK(r.got().size() == before + 2);
  }
}

static void bounceDoesNotDelayOthers() {
  Rig r;
  r.ms(20);
  sim::board.pressed = 1;
  r.ms(1);
  sim::board.pressed = 1 | 1u << 20;  // while button 1 is still settling
  r.ms(1);
  CHECK(r.got().back() == (1 | 1u << 20));
}

static void spikesIgnored() {
  sim::Board b;
  b.noise = [] { return rng() % 5 == 0 ? 1ull << (rng() % 24) : 0ull; };
  Rig r(true, b);
  r.ms(20);
  const size_t before = r.got().size();
  r.ms(200);  // 400 scans with a spike in one read out of five
  // Two reads hit in the same bit back to back is 1 in 600.
  CHECK(r.got().size() - before <= 8);
  sim::board.noise = [] { return 0ull; };
  r.ms(20);
  CHECK(r.got().back() == 0);
}

static void quickTapSurvivesBusyRadio() {
  Rig r;
  r.ms(20);
  const size_t before = r.got().size();
  r.app->host.refuse = 60;  // the radio takes nothing for 30 ms
  sim::board.pressed = 2;
  r.ms(8);
  sim::board.pressed = 0;
  r.ms(8);
  sim::board.pressed = 4;
  r.ms(40);
  const std::vector<uint32_t> tail(r.got().begin() + before, r.got().end());
  CHECK((tail == std::vector<uint32_t>{2, 0, 4}));
}

static void longStallEndsRight() {
  Rig r;
  r.ms(20);
  r.app->host.refuse = 2000;
  for (int n = 0; n < 60; n++) {
    sim::board.pressed ^= 1u << (n % 24);
    r.ms(7);
  }
  r.ms(1200);
  CHECK(r.got().back() == sim::board.pressed);
}

static void reconnectSendsPresentOnly() {
  Rig r;
  r.ms(20);
  r.app->host.up = false;
  sim::board.pressed = 1;
  r.ms(50);
  sim::board.pressed = 0;
  r.ms(50);
  sim::board.pressed = 0x800;
  r.ms(50);
  const size_t before = r.got().size();
  r.app->host.up = true;
  r.ms(5);
  CHECK(r.got().size() == before + 1);
  CHECK(r.got().back() == 0x800);
}

static void looseWireReleasesEverything() {
  Rig r;
  r.ms(20);
  sim::board.pressed = 0xF0;
  r.ms(20);
  CHECK(r.got().back() == 0xF0);
  sim::board.dataWire = false;
  r.ms(700);
  CHECK(r.app->fault());
  CHECK(r.got().back() == 0);
  sim::board.dataWire = true;
  r.ms(400);
  CHECK(!r.app->fault());
  CHECK(r.got().back() == 0xF0);
}

// Every possible wiring of the three signals, found by tapping one button.
static void findsEveryWiring() {
  int tried = 0, wrong = 0;
  uint32_t slowest = 0;
  for (uint8_t d : fs165::PINS)
    for (uint8_t c : fs165::PINS)
      for (uint8_t l : fs165::PINS) {
        if (d == c || d == l || c == l) continue;
        if (d == 8 || d == 9) continue;  // the sim cannot model a chip fighting the board's pull-up there
        sim::Board b;
        b.data = d;
        b.clk = c;
        b.load = l;
        b.activeLow = tried % 2;
        b.ser = tried % 3 == 0;
        Rig r(false, b);
        r.ms(1500);
        if (r.app->config().pinsKnown) wrong++;  // nothing pressed yet
        const uint64_t t = sim::nowUs;
        sim::board.pressed = 1u << (tried % 24);
        while (!r.app->config().pinsKnown && sim::nowUs - t < 3000000) r.ms(5);
        slowest = std::max(slowest, (uint32_t)((sim::nowUs - t) / 1000));
        const auto& cfg = r.app->config();
        bool ok = cfg.pinsKnown && cfg.pins.data == d && cfg.pins.clk == c && cfg.pins.load == l && cfg.chips == 3;
        r.ms(20);
        ok = ok && (sim::fights == 0 || d == 2) && r.got().back() == sim::board.pressed && fs165::hostStore.pinsKnown;
        if (!ok && wrong < 5)
          printf("  data %d clk %d load %d btn %d low %d ser %d: known %d got %d %d %d chips %d\n", d, c, l, tried % 24,
                 b.activeLow, b.ser, cfg.pinsKnown, cfg.pins.data, cfg.pins.clk, cfg.pins.load, cfg.chips);
        if (!ok) wrong++;
        tried++;
      }
  printf("  %d wirings, slowest found %u ms after the press\n", tried, slowest);
  CHECK(tried > 1000);
  CHECK(wrong == 0);
}

static void findsOnRelease() {
  sim::Board b;
  b.pressed = 1u << 9;  // held since power-on
  Rig r(false, b);
  r.ms(2000);
  CHECK(!r.app->config().pinsKnown);
  sim::board.pressed = 0;
  r.ms(1000);
  CHECK(r.app->config().pinsKnown);
  r.ms(20);
  CHECK(r.got().back() == 0);
}

static void findWaitsForPower() {
  sim::Board b;
  b.powered = false;
  Rig r(false, b);
  r.ms(2000);
  CHECK(!r.app->config().pinsKnown);
  sim::board.powered = true;
  r.ms(3000);
  sim::board.pressed = 4;
  r.ms(1000);
  CHECK(r.app->config().pinsKnown);
}

static void settingsPersist() {
  Rig r;
  r.ms(20);
  CHECK(has(r.send("?"), "\"fw\":\"FlatShift\""));
  CHECK(has(r.send("?"), "\"data\":5,\"clk\":4,\"load\":7,\"chips\":3"));
  CHECK(has(r.send("set debounce 12"), "\"debounce\":12"));
  r.reboot();
  CHECK(r.app->config().debounceMs == 12);
  for (const char* bad : {"set debounce 0", "set debounce 99", "set chips 9", "set chips -1", "set tap 0", "set pins 5 5 7",
                          "set pins 5 4 18", "set pins 5 4", "set pins -1 4 7", "set power 20", "set power 300",
                          "set debounce 257", "set nope 1", "set", "bogus"})
    CHECK(has(r.send(bad), "\"err\""));
  CHECK(r.app->config().debounceMs == 12);
  CHECK(r.app->config().pins.data == 5);
  fs165::hostStore.chips ^= 4;  // damaged memory falls back to defaults
  r.reboot();
  CHECK(r.app->config().debounceMs == 5);
}

static void webPageNeverBlocksButtons() {
  Rig r;
  r.ms(20);
  r.send("stream 100");
  Serial.room = 0;  // the page froze
  r.ms(500);
  sim::board.pressed = 1;
  r.ms(2);
  CHECK(r.got().back() == 1);
  Serial.room = 64;
  Serial.tx.clear();
  r.ms(100);
  CHECK(has(Serial.tx, "\ns "));
  r.ms(6000);
  Serial.tx.clear();
  r.ms(300);
  CHECK(Serial.tx.empty());  // stops without a ping
}

static void garbageInput() {
  Rig r;
  for (int n = 0; n < 60000; n++) {
    Serial.rx.push_back((char)(rng() % 5 ? 32 + rng() % 95 : '\n'));
    if (n % 40 == 0) r.ms(2);
  }
  Serial.rx += "\n";
  while (!Serial.rx.empty()) r.ms(10);
  CHECK(has(r.send("?"), "\"t\":\"cfg\""));
}

// ---- controls --------------------------------------------------------------

// Moves two contacts through one quarter step at a time.
struct Knob {
  std::function<void(bool, bool)> contacts;
  int phase = 0;
  void go(Rig& r, int quarters, uint32_t us, bool bounce) {
    for (int n = 0; n < abs(quarters); n++) {
      const int before = phase;
      phase = (phase + (quarters > 0 ? 1 : 3)) % 4;
      if (bounce)
        for (int k = 0; k < 6; k++) {
          show(k % 2 ? before : phase);
          r.run(us / 20);
        }
      show(phase);
      r.run(us);
    }
  }
  void show(int p) { contacts(p == 1 || p == 2, p == 2 || p == 3); }
};

static void encoders() {
  for (int place = 0; place < 2; place++)  // on the shift registers, then on two pins
    for (int perClick : {4, 2, 1})
      for (bool bounce : {false, true}) {
        Rig r;
        r.ms(20);
        const std::string wires = place ? " 128 129" : " 8 9";
        CHECK(r.control("0 3 30 " + std::to_string(perClick) + " 0 0 0 0" + wires));
        Knob k;
        k.contacts = [&](bool a, bool b) {
          if (place) {
            sim::grounded[0] = a;
            sim::grounded[1] = b;
          } else {
            sim::board.pressed = (uint64_t)a << 8 | (uint64_t)b << 9;
          }
        };
        size_t from = r.mark();
        for (int n = 0; n < 8; n++) {
          k.go(r, perClick, 3000, bounce);
          r.ms(45);
        }
        r.ms(300);
        CHECK(r.presses(30, from) == 8);
        CHECK(r.presses(31, from) == 0);
        CHECK(r.presses(8, from) == 0 && r.presses(9, from) == 0);  // no longer plain buttons
        from = r.mark();
        for (int n = 0; n < 5; n++) {
          k.go(r, -perClick, 3000, bounce);
          r.ms(45);
        }
        r.ms(300);
        CHECK(r.presses(31, from) == 5);
        CHECK(r.presses(30, from) == 0);
      }
}

static void encoderSpunFast() {
  Rig r;
  r.ms(20);
  CHECK(r.control("0 3 0 4 0 0 0 0 128 129"));
  Knob k;
  k.contacts = [](bool a, bool b) { sim::grounded[0] = a, sim::grounded[1] = b; };
  const size_t from = r.mark();
  k.go(r, 40, 1000, false);  // 10 clicks in 40 ms
  r.ms(1000);
  CHECK(r.presses(0, from) == 10);
  // Turning back stops what is still queued.
  k.go(r, 40, 1000, false);
  const size_t turn = r.mark();
  k.go(r, -4, 1000, false);
  const size_t back = r.mark();
  r.ms(1000);
  CHECK(r.presses(0, back) <= 1);
  CHECK(r.presses(1, turn) == 1);
  CHECK(r.buttons() == 0);
}

static void rotarySwitch() {
  for (int option : {0, 1, 2}) {
    Rig r;
    sim::board.pressed = 1u << 10;  // standing on the first of six positions
    r.ms(20);
    CHECK(r.control("2 4 40 " + std::to_string(option) + " 0 0 0 0 10 12 14 11 13 15"));
    const int order[6] = {10, 12, 14, 11, 13, 15};
    const size_t from = r.mark();
    r.ms(100);
    if (option == 0) CHECK(r.buttons() == 1ull << 40);
    if (option != 0) CHECK(r.buttons() == 0);
    for (int n = 1; n < 6; n++) {
      sim::board.pressed = 0;  // nothing connected in between
      r.ms(4);
      CHECK(option != 0 || r.buttons() == 1ull << (39 + n));
      sim::board.pressed = 1ull << order[n];
      r.ms(80);
      if (option == 0) CHECK(r.buttons() == 1ull << (40 + n));
    }
    if (option == 1) CHECK(r.presses(40, from) == 5 && r.presses(41, from) == 0);
    if (option == 2)
      for (int n = 0; n < 6; n++) CHECK(r.presses(40 + n, from) == (n > 0));
    const size_t back = r.mark();
    sim::board.pressed = 1ull << order[3];  // a quick twist back over two positions
    r.ms(150);
    if (option == 1) CHECK(r.presses(41, back) == 2);
    if (option == 2) CHECK(r.presses(43, back) == 1);
  }
}

static void ladderSwitch() {
  Rig r;
  sim::pot[0] = 0;
  sim::hiss = [] { return (int)(rng() % 61) - 30; };
  // Six equal resistors: levels 0, 819, 1638 ... stored as value / 16.
  CHECK(r.control("0 5 20 0 0 0 0 0 128 0 51 102 153 204 254"));
  for (int n : {0, 1, 2, 3, 4, 5, 2, 0, 5}) {
    sim::pot[0] = n * 819;
    r.ms(40);
    CHECK(r.buttons() == 1ull << (20 + n));
  }
  CHECK(r.control("0 5 20 1 0 0 0 0 128 0 51 102 153 204 254"));
  r.ms(50);
  const size_t from = r.mark();
  sim::pot[0] = 2000;  // brushing past a level is not a stop
  r.ms(5);
  sim::pot[0] = 4 * 819;
  r.ms(200);
  CHECK(r.presses(21, from) == 1);
  CHECK(r.presses(20, from) == 0);
}

static void toggles() {
  Rig r;
  r.ms(20);
  CHECK(r.control("0 2 5 0 0 0 0 0 20"));
  CHECK(r.control("1 2 6 1 0 0 0 0 21"));
  const size_t from = r.mark();
  for (int n = 0; n < 4; n++) {
    sim::board.pressed ^= 1u << 20 | 1u << 21;
    r.ms(100);
    CHECK(r.buttons() == 0);
  }
  CHECK(r.presses(5, from) == 4);
  CHECK(r.presses(6, from) == 2);
  CHECK(r.presses(7, from) == 2);
}

static void dpad() {
  Rig r;
  r.ms(20);
  CHECK(r.control("0 7 0 0 0 0 0 0 0 1 2 3"));
  const int want[16] = {8, 0, 2, 1, 4, 8, 3, 2, 6, 7, 8, 0, 5, 6, 4, 8};
  for (int m = 0; m < 16; m++) {
    sim::board.pressed = m;
    r.ms(10);
    CHECK(r.hat() == want[m]);
    CHECK(r.buttons() == 0);
  }
}

static void potsAndSticks() {
  Rig r;
  sim::hiss = [] { return (int)(rng() % 41) - 20; };
  sim::pot[0] = 2000, sim::pot[1] = 2100, sim::pot[2] = 300;
  CHECK(r.control("0 6 0 1 5 200 2000 3900 128"));   // stick on X
  CHECK(r.control("1 6 1 1 5 3900 2100 200 129"));   // stick on Y, mounted backwards
  CHECK(r.control("2 6 6 0 2 300 0 3500 130"));      // pot on the slider
  r.ms(200);
  CHECK(r.axis(0) == 2048 && r.axis(1) == 2048 && r.axis(6) == 0);
  CHECK(r.axis(2) == 2048 && r.axis(7) == 2048);  // unused axes rest in the middle
  sim::pot[0] = 3950, sim::pot[1] = 3950, sim::pot[2] = 3550;
  r.ms(60);
  CHECK(r.axis(0) == 4095 && r.axis(1) == 0 && r.axis(6) == 4095);
  sim::pot[0] = 150, sim::pot[1] = 150, sim::pot[2] = 1900;
  r.ms(60);
  CHECK(r.axis(0) == 0 && r.axis(1) == 4095);
  CHECK(abs(r.axis(6) - 2048) < 60);
  // Held still, a noisy pot hardly sends anything.
  r.ms(500);
  const size_t from = r.mark();
  r.ms(1000);
  printf("  reports in a second from three noisy but still axes: %d\n", (int)(r.mark() - from));
  CHECK(r.mark() - from < 150);
}

static void axesNeverDelayButtons() {
  Rig r;
  for (int i = 0; i < 4; i++) {
    sim::pot[i] = 2000;
    CHECK(r.control(std::to_string(i) + " 6 " + std::to_string(i) + " 0 0 0 0 4095 " + std::to_string(128 + i)));
  }
  sim::hiss = [] { return (int)(rng() % 3000) - 1500; };  // everything shaking
  r.ms(50);
  uint32_t worst = 0;
  for (int n = 0; n < 200; n++) {
    r.run(rng() % 700);
    sim::board.pressed ^= 1u << (n % 24);
    const uint64_t t = sim::nowUs;
    while ((uint32_t)r.buttons() != sim::board.pressed && sim::nowUs - t < 20000) r.run(50);
    worst = std::max(worst, (uint32_t)(sim::nowUs - t));
    r.ms(8);
  }
  printf("  worst press with four shaking axes: %u us\n", worst);
  CHECK(worst <= 800);
}

static void eightChips() {
  sim::Board b;
  b.chips = 8;
  Rig r(true, b);
  r.ms(20);
  for (int i = 0; i < 64; i++) {
    sim::board.pressed = 1ull << i | 1ull << ((i + 31) % 64);
    r.ms(7);
    CHECK(r.buttons() == (sim::board.pressed & ((1ull << 60) - 1)));
    CHECK(r.hat() == 8);  // inputs past button 60 must not leak into the D-pad
  }
}

static void withoutShiftRegisters() {
  sim::Board b;
  b.powered = false;
  Rig r(false, b);
  r.ms(20);
  CHECK(has(r.send("set chips 0"), "\"known\":1"));
  CHECK(r.control("0 1 0 0 0 0 0 0 132"));  // the freed clock pin works as a button
  sim::grounded[4] = true;
  r.ms(5);
  CHECK(r.buttons() == 1);
  CHECK(!r.app->fault());
  r.reboot();
  r.ms(20);
  CHECK(r.buttons() == 1);  // kept over a restart
}

static void badControlsRefused() {
  Rig r;
  r.ms(20);
  CHECK(r.control("0 3 0 4 0 0 0 0 128 129"));
  for (const char* bad : {
           "1 1 0 0 0 0 0 0 128",         // wire already used
           "1 1 0 0 0 0 0 0 133",         // the shift registers' data pin
           "1 1 0 0 0 0 0 0 146",         // a USB pin
           "1 1 0 0 0 0 0 0 70",          // no such input
           "1 1 60 0 0 0 0 0 4",          // no such button
           "1 3 0 4 0 0 0 0 4",           // one wire missing
           "1 3 0 3 0 0 0 0 4 5",         // odd counts per click
           "1 3 59 4 0 0 0 0 4 5",        // second button would not exist
           "1 4 55 0 0 0 0 0 1 2 3 4 5 6",
           "1 4 0 0 0 0 0 0 1",           // one position
           "1 6 8 0 0 0 0 4095 130",      // no such axis
           "1 6 0 0 0 0 0 4095 3",        // analog on a shift register
           "1 6 0 0 0 0 0 4095 138",      // pin cannot read analog
           "1 6 0 0 0 9 0 9 130",         // no travel
           "1 10 0 0 0 0 0 0 4", "24 1 0 0 0 0 0 0 4", "1", "1 1", "x",
           "1 8 0 1 58 700 2048 3400 128 129 254 254 200 150 254 254 254 254 254 254",   // cols < 2
           "1 8 0 4 58 3400 2048 3500 128 129 254 254 200 150 100 50 254 254 254 254",   // lo & hi same side of mid
           "1 8 0 4 58 700 2048 3400 128 128 254 254 200 150 100 50 254 254 254 254",    // duplicate X/Y pin
           "1 9 0 0 10 1 4096 4096 254 254 10",                                           // only 1 gear
           "1 4 0 0 0 0 0 0 1 2 3 4 5 6 7 8 9 10 11 12 13"})
    CHECK(!r.control(bad));
  CHECK(!has(r.send("set pins 0 4 7"), "\"ok\""));  // an encoder is on 0
  CHECK(r.app->config().controls[1].type == 0);
  CHECK(r.control("0 0"));  // removed: the wire is free again
  CHECK(r.control("1 1 0 0 0 0 0 0 128"));
}

static void shifterXY() {
  Rig r;
  r.send("set chips 0");
  sim::hiss = [] { return (int)(rng() % 21) - 10; };
  // 4 cols (7+R) on Y=pin 1 (129), X=pin 2 (130), analog SS49E Push-Down=pin 3 (131), analog SS49E Mode=pin 4 (132)
  // Plus analog Handbrake pot on pin 0 (128) running simultaneously!
  // option: cols=4 | (SHIFT_PUSH_LATCH=3 << 3) = 4 | 24 = 28 -> 20 buttons (0..19)
  sim::pot[0] = 500;   // handbrake rest
  sim::pot[1] = 2048;  // Y neutral
  sim::pot[2] = 2408;  // X col 1 (3/4)
  sim::pot[3] = 2056;  // push-down SS49E rest
  sim::pot[4] = 2056;  // mode SS49E rest
  CHECK(r.control("0 6 2 0 2 500 0 3600 128"));  // Handbrake on Z axis (2)
  // src: Y=129, X=130, Push=131, Mode=132, cols=[205(3288), 150(2408), 100(1608), 50(808), 254, 254], pushRest=128(2056), modeRest=128(2056)
  CHECK(r.control("1 8 0 28 58 700 2048 3400 129 130 131 132 205 150 100 50 254 254 128 128"));
  r.ms(40);
  CHECK(r.buttons() == 0);
  CHECK(r.axis(2) == 0);

  // Test all 8 normal H-pattern gears (Buttons 1..8 -> bit 0..7)
  const int colX[4] = {3288, 2408, 1608, 808};
  for (int col = 0; col < 4; col++) {
    sim::pot[2] = colX[col];
    sim::pot[1] = 3350;  // Front (1, 3, 5, 7)
    r.ms(30);
    CHECK(r.buttons() == (1ull << (col * 2)));
    sim::pot[1] = 2048;  // Neutral
    r.ms(15);
    CHECK(r.buttons() == 0);
    sim::pot[1] = 750;   // Rear (2, 4, 6, R)
    r.ms(30);
    CHECK(r.buttons() == (1ull << (col * 2 + 1)));
    sim::pot[1] = 2048;
    r.ms(15);
  }

  // Test ETS2 Hands-Free Push-Down Latch: push down in Neutral -> engage Gear 1 -> release Push-Down while STILL in gear!
  sim::pot[3] = 3100;  // Push-Down magnet engaged (North pole)
  sim::pot[2] = colX[0];
  r.ms(20);
  sim::pot[1] = 3350;  // Shift into Gear 1 while pushed down -> Button 9 (bit 8)
  r.ms(30);
  CHECK(r.buttons() == (1ull << 8));
  sim::pot[3] = 2056;  // Release push-down sensor while STILL engaged in gear -> MUST stay latched on Button 9!
  r.ms(40);
  CHECK(r.buttons() == (1ull << 8));
  sim::pot[1] = 2048;  // Return to Neutral -> clears latch!
  r.ms(20);
  CHECK(r.buttons() == 0);
  sim::pot[1] = 3350;  // Re-engage Gear 1 normally -> back to Button 1 (bit 0)!
  r.ms(30);
  CHECK(r.buttons() == (1ull << 0));
  sim::pot[1] = 2048;
  r.ms(15);

  // Test Auto Sequential Mode via SS49E Mode slider (South pole = 1100!) + simultaneous analog Handbrake pull!
  sim::pot[4] = 1100;  // SEQ mode engaged (opposite pole works too!)
  sim::pot[0] = 3600;  // Pull Handbrake to 100%!
  r.ms(40);
  CHECK(r.axis(2) == 4095);
  sim::pot[1] = 3350;  // Front = Seq Down (Btn 17 -> bit 16)
  r.ms(30);
  CHECK(r.buttons() == (1ull << 16));
  sim::pot[1] = 750;   // Rear = Seq Up (Btn 18 -> bit 17)
  r.ms(30);
  CHECK(r.buttons() == (1ull << 17));
  sim::pot[1] = 2048;
  r.ms(15);

  // Test Bonus Push-Down + Sequential (Buttons 19 & 20 -> bits 18 & 19)
  sim::pot[3] = 1000;  // Push-Down South pole
  r.ms(15);
  sim::pot[1] = 750;
  r.ms(30);
  CHECK(r.buttons() == (1ull << 19));
  sim::pot[1] = 2048;
  sim::pot[3] = 2056;
  sim::pot[4] = 2056;
  r.ms(20);

  // Test Sequential Timed Tap + Swap Direction (option |= 0x60 -> 28 | 96 = 124)
  CHECK(r.control("1 8 0 124 58 700 2048 3400 129 130 131 132 205 150 100 50 254 254 128 128"));
  sim::pot[4] = 3100;  // SEQ mode on
  r.ms(20);
  const size_t from = r.mark();
  sim::pot[1] = 3350;  // Front with SWAP -> fires ONE timed tap of Seq Up (bit 17), then releases while still held!
  r.ms(120);
  CHECK(r.presses(17, from) == 1);
  CHECK(r.buttons() == 0);

  // Test Logitech G29 Reverse-Only mode (3 cols = 6 gates, SHIFT_PUSH_REV=1 << 3 -> option = 11 -> 7 buttons) + Inverted Y (lo=3400 > hi=700)
  sim::pot[1] = 2048;
  sim::pot[3] = 2056;
  CHECK(r.control("1 8 0 11 58 3400 2048 700 129 130 131 254 205 150 50 254 254 254 128 254"));
  r.ms(30);
  sim::pot[2] = 808;   // Col 2 (5/6)
  sim::pot[1] = 3350;  // Inverted Rear -> Gear 6 (bit 5)
  r.ms(30);
  CHECK(r.buttons() == (1ull << 5));
  sim::pot[3] = 3200;  // Push-Down in Gear 6 -> Reverse (bit 6)!
  r.ms(30);
  CHECK(r.buttons() == (1ull << 6));
}

static void shifterBtn() {
  Rig r;
  r.ms(20);
  // 8 switch gears on 74HC165 inputs 0..7, digital Push-Down on input 8, digital Mode on input 9
  // option: seqDownIdx=2 (Gear 3) | (SHIFT_PUSH_LATCH=3 << 3) = 26, deadzone=12ms settle, seqUpIdx=lo=3 (Gear 4)
  CHECK(r.control("0 9 20 26 12 3 4096 4096 8 9 0 1 2 3 4 5 6 7"));
  r.ms(20);
  CHECK(r.buttons() == 0);

  // Normal Gear 5 (input 4 -> out 20 + 4 = 24)
  sim::board.pressed = 1u << 4;
  r.ms(25);
  CHECK(r.buttons() == (1ull << 24));
  sim::board.pressed = 0;
  r.ms(15);

  // Push-Down (input 8) + Gear 2 (input 1) -> out 20 + 8 + 1 = 29, stays latched when input 8 releases!
  sim::board.pressed = (1u << 8) | (1u << 1);
  r.ms(25);
  CHECK(r.buttons() == (1ull << 29));
  sim::board.pressed = 1u << 1;
  r.ms(30);
  CHECK(r.buttons() == (1ull << 29));
  sim::board.pressed = 0;
  r.ms(15);
  CHECK(r.buttons() == 0);

  // Sequential Mode (input 9): Gear 3 (input 2) -> Seq Down (20+16=36), Gear 4 (input 3) -> Seq Up (37)
  sim::board.pressed = (1u << 9) | (1u << 2);
  r.ms(25);
  CHECK(r.buttons() == (1ull << 36));
  sim::board.pressed = (1u << 9) | (1u << 3);
  r.ms(25);
  CHECK(r.buttons() == (1ull << 37));
}

static void learnSeesNewControls() {
  Rig r;
  sim::pot[1] = 2500;           // a pot
  sim::board.pressed = 1u << 12;  // a rotary switch already on a position
  r.ms(50);
  CHECK(has(r.send("learn 1"), "\"ok\""));
  r.send("stream 50");
  r.ms(200);
  // The newest line of one kind, with "touched" collected over all of them.
  auto line = [&](char kind) {
    Serial.tx = "\n";
    r.ms(60);
    std::vector<uint64_t> f;
    uint64_t touched = 0;
    const size_t t = kind == 's' ? 3 : 1;
    const std::string mark = std::string("\n") + kind + " ";
    for (size_t at = Serial.tx.find(mark); at != std::string::npos; at = Serial.tx.find(mark, at + 1)) {
      const size_t stop = Serial.tx.find('\n', at + 1);
      if (stop == std::string::npos) break;
      f.clear();
      const char* p = Serial.tx.c_str() + at + 2;
      char* end;
      while (*p == ' ') {
        f.push_back(strtoull(p, &end, 16));
        p = end;
      }
      touched |= f[t];
    }
    if (!f.empty()) f[t] = touched;
    return f;
  };
  auto s = line('s');
  CHECK(s.size() == 11 && s[2] == 1u << 12 && s[3] == 0);  // standing still is not a move
  auto l = line('l');
  CHECK(l.size() == 7 && l[0] == 0 && l[1] == 0 && l[3] > 2300 && l[2] > 4000);
  sim::grounded[10] = true;  // a switch on a plain pin, index 10 in the list
  auto l2 = line('l');
  CHECK(l2[0] == 1u << 10 && l2[1] == 1u << 10);
  sim::board.pressed = 1u << 13;
  s = line('s');
  CHECK(s[2] == 1u << 13 && s[3] == (1u << 12 | 1u << 13));
  // Closing the page ends learning by itself.
  r.ms(6000);
  sim::board.pressed = 1;
  r.ms(5);
  CHECK(r.buttons() == 1);
}

static void schemaDescribesFirmware() {
  Rig r;
  r.ms(20);
  CHECK(has(r.send("?"), "\"schema\":1"));
  std::string out = r.send("schema");
  for (int i = 0; i < 20 && !has(out, "\"t\":\"schema_end\""); i++) {
    Serial.tx.clear();
    r.ms(5);
    out += Serial.tx;
  }
  CHECK(has(out, "\"t\":\"sdef\",\"k\":\"chips\""));
  CHECK(has(out, "\"t\":\"sdef\",\"k\":\"debounce\""));
  CHECK(has(out, "\"t\":\"sdef\",\"k\":\"tap\""));
  CHECK(has(out, "\"t\":\"sdef\",\"k\":\"ffb_en\""));
  CHECK(!has(out, "\"t\":\"sdef\",\"k\":\"ffb_prof\""));  // Dormant FFB hides FFB sliders until enabled!
  CHECK(has(out, "\"t\":\"cdefs\",\"types\":[10,8,9,"));
  CHECK(has(out, "\"t\":\"schema_end\""));
  // Streaming schema must never delay button reports.
  sim::board.pressed = 1u << 3;
  r.ms(2);
  CHECK(r.got().back() == (1u << 3));
}

static void hx711LoadCellPedalAndRigLink() {
  Rig r(true);
  r.ms(20);
  // Multi-device custom board naming persists across reboots!
  CHECK(has(r.send("set name Pedals"), "\"ok\""));
  r.reboot();
  CHECK(has(r.send("?"), "\"name\":\"Pedals\""));

  // Add HX711 Load-Cell Brake Pedal on DT=GPIO 20 (148), SCK=GPIO 21 (149), Axis Z (out=2), Hydraulic curve (curve=2 -> opt = 1 | (2<<1) = 5), role=Brake (mid=2)
  // Packed rest=16384 (raw=0), full=18384 (raw=1024000)
  CHECK(r.control("0 10 2 5 0 16384 2 18384 148 149"));
  // Add ADC Clutch Pedal on GPIO 1 (129), Axis Rx (out=3), Linear (opt=0), role=Clutch (mid=3), lo=200, hi=3800
  CHECK(r.control("1 10 3 0 0 200 3 3800 129"));
  // Add ADC Throttle Pedal on GPIO 2 (130), Axis Ry (out=4), Linear (opt=0), role=Throttle (mid=1), lo=200, hi=3800
  CHECK(r.control("2 10 4 0 0 200 1 3800 130"));

  // Feed 50% load on HX711 (raw = 512000 -> packed 17384); hydraulic curve: 0.3*0.5 + 0.7*0.25 = 0.325 (~1331/4095!)
  sim::hx711[20] = 512000;
  sim::hx711Ready[20] = true;
  r.ms(15);
  CHECK(r.axis(2) > 1200 && r.axis(2) < 1460);

  // Glitch spike rejection (>50% jump in 1 sample is ignored!)
  sim::hx711[20] = 3000000;
  sim::hx711Ready[20] = true;
  r.ms(10);
  CHECK(r.axis(2) < 1600);

  // Hardware Rig Link TX: enable on Pedals board -> streams live Clutch% & Throttle% out Serial1!
  sim::pot[1] = 2000;  // Clutch 50%
  sim::pot[2] = 3800;  // Throttle 100%
  CHECK(has(r.send("set rig_link 1"), "\"ok\""));
  Serial1.tx.clear();
  r.ms(60);
  CHECK(has(Serial1.tx, "sim 2000 7000 50 100 40 1 0\n"));

  // Live Tare zeroes HX711 rest reading cleanly!
  sim::hx711[20] = 102400;  // packed 16584
  sim::hx711Ready[20] = true;
  r.ms(15);
  CHECK(has(r.send("tare 0"), "\"ok\""));
  CHECK(r.app->config().controls[0].lo == 16584);
}

#if FS_HAS_FFB
static uint16_t ffbRaw(float deg) {
  int32_t c = 2048 + (int32_t)(deg * 8.0f * (4096.0f / 360.0f));
  return (uint16_t)((c % 4096 + 4096) % 4096);
}

static void activeForceFeedbackEngine() {
  Rig r(true);
  r.ms(20);
  // 0. Starts completely DORMANT (0 pins claimed, ffb=0, ffb_cap=1, rejects ffb commands until enabled!)
  CHECK(has(r.send("?"), "\"ffb_cap\":1,\"ffb\":0"));
  CHECK(has(r.send("ffb test"), "\"err\""));
  CHECK(!r.app->ffb().enabled());

  // Conflict protection: shift registers currently use GPIO 5/4/7 (FFB pins!) -> enabling FFB must cleanly fail until chips=0 or pins moved!
  CHECK(has(r.send("set ffb_en 1"), "\"err\""));
  CHECK(has(r.send("set chips 0"), "\"ok\""));
  CHECK(has(r.send("set ffb_en 1"), "\"ok\""));
  CHECK(r.app->ffb().enabled());
  CHECK(has(r.send("?"), "\"ffb\":1"));
  // Once enabled, schema dynamically reveals FFB sliders!
  std::string ffbSchema = r.send("schema");
  for (int i = 0; i < 30 && !has(ffbSchema, "\"t\":\"schema_end\""); i++) {
    Serial.tx.clear();
    r.ms(5);
    ffbSchema += Serial.tx;
  }
  CHECK(has(ffbSchema, "\"t\":\"sdef\",\"k\":\"ffb_prof\""));

  auto& ffb = r.app->ffb();
  auto tick = [&](float yDeg, float xDeg, bool push) {
    r.ms(1);
    ffb.step(millis(), ffbRaw(yDeg), ffbRaw(xDeg), push);
  };

  // 1. Racecar Dogbox THONK + strict zero-fighting X-motor cutout inside |Y| > 5 deg
  CHECK(has(r.send("set ffb_prof 2"), "\"ok\""));
  CHECK(has(r.send("set ffb_gain 100"), "\"ok\""));
  CHECK(has(r.send("set ffb_vib 0"), "\"ok\""));
  tick(0.0f, 0.0f, false);
  tick(6.0f, 0.0f, false);
  CHECK(ffb.snapshot().pwmY < -200);
  CHECK(ffb.snapshot().pwmX == 0);
  tick(10.5f, 0.0f, false);
  CHECK(ffb.snapshot().pwmY > 300);

  // 2. Neutral X-centering when |Y| <= 5 deg
  tick(0.0f, 14.0f, false);
  CHECK(ffb.snapshot().pwmX < 0);

  // 3. Clutch Lockout + 40 Hz Gear Grinding + HID suppression + Missed-Shift Kick-Out!
  r.send("sim 4500 7000 0 20 80 2 0");
  tick(0.0f, 0.0f, false);
  tick(9.0f, 0.0f, false);
  CHECK(ffb.snapshot().lockedOut);
  CHECK(ffb.snapshot().grinding);
  CHECK(ffb.snapshot().gear == -1);
  const uint32_t tAlign = millis() - (millis() % 25) + 25;
  ffb.step(tAlign + 5, ffbRaw(9.0f), ffbRaw(0.0f), false);
  const int16_t pA = ffb.snapshot().pwmY;
  ffb.step(tAlign + 18, ffbRaw(9.0f), ffbRaw(0.0f), false);
  const int16_t pB = ffb.snapshot().pwmY;
  CHECK(pA != pB);
  tick(12.5f, 0.0f, false);
  CHECK(ffb.snapshot().kickingOut);
  CHECK(ffb.snapshot().pwmY < -400);
  CHECK(ffb.snapshot().gear == -1);

  // 4. Press Clutch (100%) -> engages Gear 3 + Layer 2 Hands-Free Latch!
  r.ms(130);
  r.send("sim 4500 7000 100 0 80 2 0");
  tick(0.0f, 0.0f, true);
  tick(13.0f, 0.0f, true);
  tick(13.0f, 0.0f, false);
  CHECK(ffb.snapshot().gear == 2);
  CHECK(ffb.snapshot().pushLatched);
  r.ms(5);
  CHECK(r.buttons() == (1ull << 10));

  // 5. PLA-Safe Thermal Stall Taper
  CHECK(has(r.send("set ffb_max 35"), "\"ok\""));
  r.send("sim 4500 7000 0 20 80 2 0");
  tick(0.0f, 0.0f, false);
  const uint32_t tHeat0 = millis();
  for (uint32_t dt = 1; dt <= 1000; dt++) {
    ffb.step(tHeat0 + dt, ffbRaw(8.5f), ffbRaw(0.0f), false);
  }
  CHECK(ffb.snapshot().heat >= 800);
  CHECK(abs(ffb.snapshot().pwmY) <= 400);

  // 6. Software Sequential + clean disable back to dormant
  CHECK(has(r.send("set ffb_seq 1"), "\"ok\""));
  tick(0.0f, 10.0f, false);
  CHECK(ffb.snapshot().pwmX < -50);
  tick(-12.0f, 0.0f, false);
  CHECK(ffb.snapshot().gear == 101);
  CHECK(has(r.send("set ffb_en 0"), "\"ok\""));
  CHECK(!r.app->ffb().enabled());
}
#endif

int main() {
  struct {
    const char* name;
    void (*fn)();
  } tests[] = {
      {"any buttons together", multiPress},
      {"press is reported at once", pressIsImmediate},
      {"contact bounce", bounceGivesOneReport},
      {"one button never delays another", bounceDoesNotDelayOthers},
      {"electrical spikes", spikesIgnored},
      {"quick taps while the radio is busy", quickTapSurvivesBusyRadio},
      {"long radio stall", longStallEndsRight},
      {"reconnect", reconnectSendsPresentOnly},
      {"loose wire", looseWireReleasesEverything},
      {"finds every wiring", findsEveryWiring},
      {"finds pins on release", findsOnRelease},
      {"finds pins after late power", findWaitsForPower},
      {"settings", settingsPersist},
      {"firmware UI schema", schemaDescribesFirmware},
      {"HX711 load-cell pedal, naming & Rig Link", hx711LoadCellPedalAndRigLink},
#if FS_HAS_FFB
      {"dormant-to-active racecar FFB engine", activeForceFeedbackEngine},
#endif
      {"frozen web page", webPageNeverBlocksButtons},
      {"encoders", encoders},
      {"encoder spun fast", encoderSpunFast},
      {"rotary switch, one wire per position", rotarySwitch},
      {"rotary switch with resistors", ladderSwitch},
      {"toggles", toggles},
      {"D-pad", dpad},
      {"pots and joysticks", potsAndSticks},
      {"2-axis analog Hall/pot shifter + handbrake", shifterXY},
      {"button/switch H & sequential shifter", shifterBtn},
      {"axes never delay buttons", axesNeverDelayButtons},
      {"eight chips", eightChips},
      {"no shift registers", withoutShiftRegisters},
      {"bad controls refused", badControlsRefused},
      {"learning", learnSeesNewControls},
      {"garbage input", garbageInput},
  };
  for (auto& t : tests) {
    printf("- %s\n", t.name);
    t.fn();
  }
  printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
