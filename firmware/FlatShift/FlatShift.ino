// SPDX-License-Identifier: GPL-3.0-or-later
// FlatShift: steering wheel buttons over Bluetooth or USB.
// https://github.com/GameRiot6408/FlatShift
//
// There is nothing to edit here. Pins are found automatically, or set from the
// web page. See the README for board settings.
#include "src/app.h"

static fs165::App app;

void setup() { app.setup(); }
void loop() { app.loop(); }
