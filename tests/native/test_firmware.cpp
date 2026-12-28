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
    Serial = MockSerial();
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
};
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

static void multiPress() {
  for (bool low : {true, false}) {
    sim::Board b;
    b.activeLow = low;
    Rig r(true, b);
    r.ms(20);
    CHECK(r.app->buttons() == 0);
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
    const uint32_t want = r.app->buttons() ^ (1u << (n % 24));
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
  b.noise = [] { return rng() % 5 == 0 ? 1u << (rng() % 24) : 0u; };
  Rig r(true, b);
  r.ms(20);
  const size_t before = r.got().size();
  r.ms(200);  // 400 scans with a spike in one read out of five
  // Two reads hit in the same bit back to back is 1 in 600.
  CHECK(r.got().size() - before <= 8);
  sim::board.noise = [] { return 0u; };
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
  for (const char* bad : {"set debounce 0", "set debounce 99", "set chips 5", "set chips 0", "set pins 5 5 7",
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
      {"frozen web page", webPageNeverBlocksButtons},
      {"garbage input", garbageInput},
  };
  for (auto& t : tests) {
    printf("- %s\n", t.name);
    t.fn();
  }
  printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
