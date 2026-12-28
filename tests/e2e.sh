#!/bin/sh
# The web page against the firmware running on this PC (needs g++, Node, Playwright).
set -e
cd "$(dirname "$0")/.."
mkdir -p tests/build
g++ -std=c++17 -O1 -Wall -Wextra -Wno-unused-function -DFLATSHIFT_HOST -Itests/native/mock -Ifirmware/FlatShift/src \
  tests/native/sim_device.cpp -o tests/build/sim_device
node tests/app.e2e.mjs
