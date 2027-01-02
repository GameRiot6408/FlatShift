// SPDX-License-Identifier: GPL-3.0-or-later
// How controls are recognised by moving them.  node --test tests/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  DIGITAL_MOD, KINDS, SHIFT_FLAGS, SHIFT_PUSH, TYPE, UNUSED,
  applyShifterModifier, freeButtons, kindsFor, learnModifier, outputs, place, plainButtons, readingOffset, shifterLabels, wires,
} from '../app/js/controls.js';
import { Board, isPrerelease, supportedProtocol, supportsShifter } from '../app/js/board.js';
import { fileFor, normalizeManifest } from '../app/js/installer.js';

const learner = (id) => { const k = KINDS.find((x) => x.id === id); return Object.assign(k.learner(), { ask0: k.ask }); };
const frame = (on = [], touched = [], levels = {}) => ({
  on: new Set(on), touched: new Set(touched), levels: new Map(Object.entries(levels).map(([k, v]) => [Number(k), v])),
});
const hold = (l, n, ...args) => { for (let i = 0; i < n && !l.done; i++) l.see(frame(...args)); };

test('encoder: finds both wires and the steps per click', () => {
  for (const [option, rests] of [[4, [[]]], [4, [[8, 9]]], [2, [[], [8, 9]]], [1, [[], [8], [8, 9], [9]]]]) {
    const l = learner('encoder');
    for (let n = 1; n < 12 && !l.done; n++) {
      l.see(frame([8], [8, 9]));
      hold(l, 6, rests[n % rests.length]);
    }
    assert.ok(l.done);
    l.result[0].src.sort();
    assert.deepEqual(l.result, [{ type: TYPE.ENCODER, option, src: [8, 9] }]);
  }
});

test('rotary switch: keeps the order, even when two moves share a frame', () => {
  const l = learner('switch');
  l.see(frame([5]));
  l.see(frame([3], [5, 3])); // left 5, arrived on 3
  l.see(frame([], [3]));
  l.see(frame([7], [7]));
  l.see(frame([7]));
  assert.ok(l.enough);
  assert.deepEqual(l.result[0].src, [5, 3, 7]);
});

test('ladder switch: learns levels and ignores the way between them', () => {
  const l = learner('ladder');
  for (const v of [0, 820, 1640, 2460, 3280, 4095]) {
    l.see(frame([], [], { 128: v + 200, 129: 4095 }));
    for (let i = 0; i < 14; i++) l.see(frame([], [], { 128: v + (i % 3) * 10, 129: 4095 }));
  }
  assert.equal(l.result[0].src[0], 128);
  assert.equal(l.result[0].src.length, 7);
  assert.ok(l.result[0].src.every((v) => v <= 254));
});

test('joystick: one axis after the other', () => {
  const l = learner('stick');
  const sweep = (pin, other) => {
    for (const v of [2000, 1000, 100, 1000, 2050, 3000, 3990, 3000, ...Array(12).fill(2010)]) {
      l.see(frame([], [], { [pin]: v, [other]: 2100 + (v % 7) * 90 }));
    }
  };
  sweep(130, 131);
  assert.match(l.ask, /up/);
  assert.ok(!l.done);
  sweep(131, 130);
  assert.ok(l.done);
  assert.deepEqual(l.result.map((c) => [c.src[0], c.lo, c.hi, c.option]), [[130, 100, 3990, 1], [131, 100, 3990, 1]]);
  assert.ok(Math.abs(l.result[0].mid - 2010) < 5);
});

test('pot: the end it is left on is zero, and switches are not pots', () => {
  for (const [end, lo, hi] of [[50, 50, 4000], [4000, 4000, 50]]) {
    const l = learner('pot');
    for (const v of [900, 50, 900, 2000, 3000, 4000, 3000, 2000, 900, end, end]) l.see(frame([], [], { 129: v, 128: v > 2000 ? 4095 : 0 }));
    assert.ok(l.enough);
    assert.deepEqual([l.result[0].src[0], l.result[0].lo, l.result[0].hi], [129, lo, hi]);
  }
});

test('D-pad: four presses in order, one frame of bounce each', () => {
  const l = learner('hat');
  for (const s of [4, 6, 5, 7]) {
    l.see(frame([s], [s]));
    l.see(frame([s], [s]));
    l.see(frame([], [s]));
    l.see(frame());
  }
  assert.ok(l.done);
  assert.deepEqual(l.result[0].src, [4, 6, 5, 7]);
});

test('a button on its own pin ignores the shift registers', () => {
  const l = learner('button');
  l.see(frame([3], [3]));
  assert.ok(!l.done);
  l.see(frame([138], [138]));
  assert.deepEqual(l.result[0].src, [138]);
});

test('buttons: reuses the numbers its own wires gave up', () => {
  const hello = { controls: 3 };
  const [a] = place([{ type: TYPE.ENCODER, option: 4, src: [8, 9] }], hello, 3, []);
  assert.deepEqual([a.i, a.out], [0, 8]);
  const [b] = place([{ type: TYPE.SWITCH, src: [0, 2, 4] }], hello, 3, [a]);
  assert.deepEqual([b.i, b.out], [1, 24]); // 0, 2 and 4 are not in a row
  assert.deepEqual(plainButtons(1, [b]), [1, 3, 5, 6, 7]);
  const stick = place([{ type: TYPE.AXIS, src: [128] }], hello, 3, [a, b]);
  assert.equal(stick[0].out, 0);
  assert.throws(() => place([{ type: TYPE.BUTTON, src: [130] }], hello, 3, [a, b, stick[0]]), /all are used/);
  assert.equal(freeButtons(61, 0, [], { i: 0, type: TYPE.SWITCH, src: [] }), -1);
});

test('shifter_xy: learns Y front/rear then 4 X columns (7+R) and modifiers', () => {
  const l = learner('shifter_xy');
  // Phase 1: sweep Y (pin 129) front -> neutral -> rear -> neutral while holding X (pin 130) near middle
  for (const vy of [2050, 2600, 3400, 2600, 2050, 1400, 700, 1400, ...Array(12).fill(2040)]) {
    l.see(frame([], [], { 129: vy, 130: 2100 + (vy % 5) * 15 }));
  }
  assert.match(l.ask, /column/i);
  assert.ok(!l.enough);
  // Phase 2: pause in 4 distinct X columns (1/2, 3/4, 5/6, 7/R)
  for (const vx of [3300, 2450, 1650, 820]) {
    for (let i = 0; i < 12; i++) l.see(frame([], [], { 129: 2040, 130: vx + (i % 3) * 8 }));
  }
  assert.ok(l.enough);
  const c = l.result[0];
  assert.equal(c.type, TYPE.SHIFTER_XY);
  assert.equal(c.option, 4); // 4 columns -> 8 base gears
  assert.equal(c.src.length, 12);
  assert.equal(c.src[0], 129);
  assert.equal(c.src[1], 130);
  assert.equal(c.src[2], UNUSED);
  assert.equal(c.src[3], UNUSED);
  assert.equal(outputs(c), 8);
  assert.deepEqual(wires(c), [129, 130]);

  // Learn analog SS49E Push-Down on pin 131 (rest ~2048 -> magnet pulls to ~3100)
  const mp = learnModifier('Push-Down');
  for (let i = 0; i < 6; i++) mp.see(frame([], [], { 131: 2050, 132: 2040 }));
  mp.see(frame([], [], { 131: 3150, 132: 2040 }));
  assert.ok(mp.done);
  assert.equal(mp.mod.wire, 131);
  assert.equal(mp.mod.analog, true);

  // Learn digital Mode switch on shift register input 7
  const mm = learnModifier('Mode');
  mm.see(frame([], [], { 132: 4095 }));
  mm.see(frame([7], [7], { 132: 4095 }));
  assert.ok(mm.done);
  assert.equal(mm.mod.wire, 7);
  assert.equal(mm.mod.analog, false);

  const c2 = applyShifterModifier(applyShifterModifier(c, 'push', mp.mod), 'mode', mm.mod);
  assert.equal(outputs(c2), 20); // 8 normal + 8 push-down + 2 seq + 2 PD seq
  assert.deepEqual(wires(c2), [129, 130, 131, 7]);
  assert.equal(shifterLabels(c2).length, 20);
  assert.equal(shifterLabels(c2)[7], 'R');
  assert.equal(shifterLabels(c2)[15], 'R2');
  assert.equal(shifterLabels(c2)[16], 'Seq −');
  assert.equal(shifterLabels(c2)[17], 'Seq +');

  // Handbrake pot in slot 0 (1 reading) + shifter_xy in slot 1 (2 readings)
  const hb = { i: 0, type: TYPE.AXIS, out: 0, src: [128] };
  const sh = { ...c2, i: 1, out: 0 };
  assert.equal(readingOffset([hb, sh], 1), 1);
});

test('shifter_btn: learns switch/A3144 gears and supports G29 Reverse + software Seq', () => {
  const l = learner('shifter_btn');
  for (const s of [10, 11, 12, 13, 14, 15]) {
    l.see(frame([s], [s]));
    l.see(frame([], [s]));
  }
  assert.ok(l.enough);
  const c = l.result[0];
  assert.equal(c.type, TYPE.SHIFTER_BTN);
  assert.equal(c.src[0], UNUSED);
  assert.equal(c.src[1], UNUSED);
  assert.deepEqual(c.src.slice(2), [10, 11, 12, 13, 14, 15]);
  assert.equal(c.mid, DIGITAL_MOD);
  assert.equal(outputs(c), 6);

  // Switch to G29 Reverse-Only + software Sequential -> 6 + 1 + 2 = 9 outputs
  const g29 = { ...c, option: (c.option & ~0x18) | (SHIFT_PUSH.REV << 3) | SHIFT_FLAGS.SOFT };
  assert.equal(outputs(g29), 9);
  const placed = place([g29], { controls: 10 }, 0, []);
  assert.equal(placed[0].out, 0);
});

test('shifter_xy: learns compact 1-magnet coaxial edge-rocking Hall sensors', () => {
  const l = learner('shifter_xy');
  // Realistic 1-magnet 6x2mm coaxial dipole counts at r = 4.65 mm:
  // Y (+/-16 deg): 1708 <-> 2048 <-> 2388 (~680 counts total)
  for (const vy of [2048, 2220, 2388, 2220, 2048, 1875, 1708, 1875, ...Array(12).fill(2048)]) {
    l.see(frame([], [], { 129: vy, 130: 2048 + (vy % 4) * 5 }));
  }
  assert.match(l.ask, /column/i);
  // X (-14, 0, +14, +26.5 deg): 1750, 2048, 2345, 2597 (~250-300 counts per column)
  for (const vx of [1750, 2048, 2345, 2597]) {
    for (let i = 0; i < 12; i++) l.see(frame([], [], { 129: 2048, 130: vx + (i % 3) * 4 }));
  }
  assert.ok(l.enough);
  const c = l.result[0];
  assert.equal(c.option, 4);
  assert.equal(c.src[0], 129);
  assert.equal(c.src[1], 130);
  assert.deepEqual(c.src.slice(4, 8), [109, 128, 146, 162]);

  // Softer SS49E Push-Down excursion (+280 counts) also auto-detects cleanly
  const mp = learnModifier('Push-Down');
  for (let i = 0; i < 6; i++) mp.see(frame([], [], { 131: 2048 }));
  mp.see(frame([], [], { 131: 2330 }));
  assert.ok(mp.done);
  assert.equal(mp.mod.wire, 131);
  assert.equal(mp.mod.analog, true);
});

test('auto-detect protocol & dual-channel manifest', () => {
  assert.equal(supportedProtocol(1), false);
  assert.equal(supportedProtocol(2), true);
  assert.equal(supportedProtocol(3), true);
  assert.equal(supportedProtocol(4), false);
  assert.equal(supportsShifter({ proto: 2 }), false);
  assert.equal(supportsShifter({ proto: 3 }), true);
  assert.equal(isPrerelease('0.10.0'), false);
  assert.equal(isPrerelease('0.11.0-beta.1'), true);

  // Protocol 2 (Stable v0.10) hides shifter kinds; Protocol 3 (Beta v0.11) shows them
  assert.equal(kindsFor(2).some((k) => k.id === 'shifter_xy'), false);
  assert.equal(kindsFor(2).some((k) => k.id === 'shifter_btn'), false);
  assert.equal(kindsFor(3).some((k) => k.id === 'shifter_xy'), true);
  assert.equal(kindsFor(3).some((k) => k.id === 'shifter_btn'), true);

  // Dual-channel manifest & legacy manifest fallback
  const dual = normalizeManifest({
    default: 'stable',
    channels: {
      stable: { version: 'v0.10.0', path: 'firmware/stable', files: ['flatshift-esp32c3.bin'] },
      beta: { version: 'v0.11.0-beta.1', path: 'firmware/beta', files: ['flatshift-esp32c3.bin'] },
    },
  });
  assert.equal(dual.default, 'stable');
  assert.equal(dual.channels.stable.version, 'v0.10.0');
  assert.equal(dual.channels.beta.path, 'firmware/beta');

  const stableOnly = normalizeManifest({
    default: 'stable',
    channels: { stable: { version: 'v0.11.0', path: 'firmware/stable', files: ['flatshift-esp32c3.bin'] } },
  });
  assert.equal(stableOnly.default, 'stable');
  assert.equal(stableOnly.channels.beta, undefined);

  const legacy = normalizeManifest({ files: [] });
  assert.deepEqual(legacy.channels, {});
});

test('firmware-driven schema: renders future settings & new control types without configurator edits', () => {
  const b = new Board();
  b.receive('{"t":"hello","fw":"FlatShift","ver":"0.15.0","proto":5,"schema":1,"controls":16,"pins":[0,1,2,3],"adc":[0,1],"prefix":"GPIO"}');
  assert.equal(supportedProtocol(b.hello), true); // Future proto 5 accepted automatically via schema: 1!

  b.receive('{"t":"sdef","k":"sleep","l":"Auto sleep","u":" min","v":[0,5,15,30]}');
  b.receive('{"t":"cdefs","types":[8,9,6,1]}');
  b.receive('{"t":"cdef","id":10,"n":"Dual clutch","a":"Two paddles with bite point","lr":"analog_one","v":"axis","out":"axis","o":[{"l":"Bite point","f":"deadzone","r":[0,80,5],"u":"%"}]}');
  assert.equal(b.receive('{"t":"schema_end"}'), 'schema');
  assert.equal(b.schema.done, true);
  assert.equal(b.schema.settings.length, 1);
  assert.equal(b.schema.settings[0].k, 'sleep');

  // kindsFor automatically picks up future control type 10 alongside declared built-ins
  const ks = kindsFor(b.hello, b.schema);
  const clutchKind = ks.find((k) => k.id === 'cdef_10');
  assert.ok(clutchKind);
  assert.equal(clutchKind.name, 'Dual clutch');

  // Generic analog_one learner works out of the box for brand-new control type 10!
  const l = clutchKind.learner();
  for (const v of [100, 1200, 2500, 3900, 2000, 100, 100]) l.see(frame([], [], { 128: v }));
  assert.ok(l.enough);
  assert.equal(l.result[0].type, 10);
  const placed = place(l.result, b.hello, 0, [], b.schema);
  assert.equal(placed[0].out, 0); // Allocated Axis X cleanly
  assert.equal(outputs(placed[0], b.schema), 0); // Uses axis, not buttons

  // Dual-analog custom control (id 11) reports both pins via wires()
  b.receive('{"t":"cdef","id":11,"n":"Dual paddle","lr":"analog_two","v":"axis","out":"axis"}');
  assert.deepEqual(wires({ type: 11, src: [128, 129] }, b.schema), [128, 129]);

  // Force Feedback install toggle selects ESP32-S3 FFB binary and rejects non-S3 chips
  assert.equal(fileFor('ESP32-S3', false), 'flatshift-esp32s3.bin');
  assert.equal(fileFor('ESP32-S3', true), 'flatshift-esp32s3-ffb.bin');
  assert.equal(fileFor('ESP32-C3', true), undefined);
});
