// SPDX-License-Identifier: GPL-3.0-or-later
// The real firmware as a process: serial on stdin/stdout, a simulated button
// board on GPIO 3 (data), 10 (clock) and 1 (load). Lines starting with '!'
// control it:  !press <hex mask>   !wire <0|1>   !ground <pin> <0|1>   !pot <pin> <0..4095>
#include <fcntl.h>
#include <unistd.h>

#include <chrono>

#include "Arduino.h"
#include "app.h"

int main() {
  sim::board.data = 3;
  sim::board.clk = 10;
  sim::board.load = 1;
  for (auto& v : sim::pot) v = -1;
  sim::hiss = [] { return rand() % 31 - 15; };
  static fs165::App app;
  app.setup();
  Serial.room = 4096;
  fcntl(STDIN_FILENO, F_SETFL, fcntl(STDIN_FILENO, F_GETFL) | O_NONBLOCK);
  const auto start = std::chrono::steady_clock::now();
  std::string incoming;
  for (;;) {
    char buf[512];
    const ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
    if (n == 0) return 0;
    if (n > 0) incoming.append(buf, (size_t)n);
    size_t end;
    while ((end = incoming.find('\n')) != std::string::npos) {
      const std::string line = incoming.substr(0, end);
      incoming.erase(0, end + 1);
      unsigned v, pin;
      unsigned long long mask;
      if (sscanf(line.c_str(), "!press %llx", &mask) == 1) sim::board.pressed = mask;
      else if (sscanf(line.c_str(), "!ground %u %u", &pin, &v) == 2 && pin < 64) sim::grounded[pin] = v;
      else if (sscanf(line.c_str(), "!pot %u %u", &pin, &v) == 2 && pin < 64) sim::pot[pin] = (int)v;
      else if (sscanf(line.c_str(), "!wire %u", &v) == 1) sim::board.dataWire = v;
      else Serial.rx += line + "\n";
    }
    const uint64_t target = (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - start).count();
    while (sim::nowUs < target) {
      app.loop();
      sim::nowUs += 100;
    }
    if (!Serial.tx.empty()) {
      const ssize_t w = write(STDOUT_FILENO, Serial.tx.data(), Serial.tx.size());
      if (w < 0) return 1;
      Serial.tx.erase(0, (size_t)w);
    }
    usleep(1000);
  }
}
