// SPDX-License-Identifier: GPL-3.0-or-later
// The kinds of control, how they are learned by moving them, and which buttons
// they get. No page code here: tests/controls.test.mjs runs this in Node.

export const TYPE = {
  BUTTON: 1, TOGGLE: 2, ENCODER: 3, SWITCH: 4, LADDER: 5, AXIS: 6, HAT: 7,
  SHIFTER_XY: 8, SHIFTER_BTN: 9, PEDAL: 10,
};
export const PEDAL_ROLES = ['Handbrake / Generic', 'Throttle', 'Brake', 'Clutch'];
export const PEDAL_CURVES = ['Linear', 'Soft progressive', 'Hydraulic brake', 'Deep trail-brake', 'Quick bite', 'S-curve'];
export const AXIS_NAMES = ['X', 'Y', 'Z', 'Rx', 'Ry', 'Rz', 'Slider', 'Dial'];
export const BUTTONS = 60;
export const UNUSED = 254;
export const DIGITAL_MOD = 4096;
export const SHIFT_PUSH = { OFF: 0, REV: 1, DOUBLE: 2, LATCH: 3 };
export const SHIFT_FLAGS = { SWAP: 0x20, TAP: 0x40, SOFT: 0x80 };
const PIN = 128;

export const isPin = (src) => src >= PIN && src < UNUSED;
export const pinOf = (src) => src - PIN;
export const analog = (c, schema) => c.type === TYPE.AXIS || c.type === TYPE.LADDER || (c.type === TYPE.PEDAL && !(c.option & 1)) || schema?.controls?.get(c.type)?.out === 'axis';
export const isPedal = (c) => c.type === TYPE.PEDAL;
export const isPedalHx711 = (c) => c.type === TYPE.PEDAL && !!(c.option & 1);
export const isShifter = (c) => c.type === TYPE.SHIFTER_XY || c.type === TYPE.SHIFTER_BTN;

export const shifterCols = (c) => c.option & 7;
export const shifterPushMode = (c) => (c.option >> 3) & 3;
export const shifterGears = (c) => (c.type === TYPE.SHIFTER_XY ? shifterCols(c) * 2
  : c.type === TYPE.SHIFTER_BTN ? Math.max(0, c.src.length - 2) : 0);
export const shifterPushWire = (c) => (c.type === TYPE.SHIFTER_XY ? c.src[2] : c.type === TYPE.SHIFTER_BTN ? c.src[0] : UNUSED);
export const shifterModeWire = (c) => (c.type === TYPE.SHIFTER_XY ? c.src[3] : c.type === TYPE.SHIFTER_BTN ? c.src[1] : UNUSED);
export const shifterPushAnalog = (c) => shifterPushWire(c) !== UNUSED && (c.type === TYPE.SHIFTER_XY ? c.src[10] < UNUSED : c.mid <= 4095);
export const shifterModeAnalog = (c) => shifterModeWire(c) !== UNUSED && (c.type === TYPE.SHIFTER_XY ? c.src[11] < UNUSED : c.hi <= 4095);
export const shifterHasSeq = (c) => isShifter(c) && (shifterModeWire(c) !== UNUSED || !!(c.option & SHIFT_FLAGS.SOFT));
export const shifterHButtons = (c) => {
  const g = shifterGears(c);
  const pm = shifterPushMode(c);
  return pm === SHIFT_PUSH.OFF ? g : pm === SHIFT_PUSH.REV ? g + 1 : g * 2;
};

export const wires = (c, schema) => {
  if (c.type === TYPE.AXIS || c.type === TYPE.LADDER || (c.type === TYPE.PEDAL && !(c.option & 1))) return c.src.slice(0, 1);
  if (isPedalHx711(c)) return c.src.slice(0, 2);
  if (c.type === TYPE.SHIFTER_XY) return c.src.slice(0, 4).filter((s) => s !== UNUSED);
  if (c.type === TYPE.SHIFTER_BTN) return c.src.filter((s) => s !== UNUSED);
  const def = schema?.controls?.get(c.type);
  if (typeof def?.nw === 'number') return c.src.slice(0, def.nw).filter((s) => s !== UNUSED);
  if (def?.lr === 'ladder') return c.src.slice(0, 1);
  return c.src.filter((s) => s !== UNUSED);
};
export const positions = (c) => (c.type === TYPE.LADDER ? c.src.length - 1 : c.src.length);

export function outputs(c, schema) {
  switch (c.type) {
    case TYPE.BUTTON: return 1;
    case TYPE.TOGGLE: return c.option ? 2 : 1;
    case TYPE.ENCODER: return 2;
    case TYPE.SWITCH:
    case TYPE.LADDER: return c.option === 1 ? 2 : positions(c);
    case TYPE.SHIFTER_XY:
    case TYPE.SHIFTER_BTN: {
      let n = shifterHButtons(c);
      if (shifterHasSeq(c)) n += shifterPushMode(c) >= SHIFT_PUSH.DOUBLE ? 4 : 2;
      return n;
    }
    case TYPE.PEDAL: return 0;
    default: {
      const def = schema?.controls?.get(c.type);
      if (!def || def.out === 'axis' || def.out === 'hat') return 0;
      if (typeof def.out === 'number') return def.out;
      if (def.out === 'src') return wires(c, schema).length;
      return 1;
    }
  }
}

// Offset of slot `targetSlot`'s raw reading(s) in the board's `a` status line.
export function readingOffset(controls, targetSlot) {
  let off = 0;
  for (let i = 0; i < targetSlot; i++) {
    const c = controls[i];
    if (!c) continue;
    if (analog(c) || isPedalHx711(c)) off += 1;
    else if (c.type === TYPE.SHIFTER_XY) off += 2;
  }
  return off;
}

// Human-friendly labels for each output offset of a shifter.
export function shifterLabels(c) {
  const g = shifterGears(c);
  const pm = shifterPushMode(c);
  const base = Array.from({ length: g }, (_, i) => (i === g - 1 && g >= 4 && pm !== SHIFT_PUSH.REV ? 'R' : String(i + 1)));
  const out = [...base];
  if (pm === SHIFT_PUSH.REV) out.push('R');
  else if (pm >= SHIFT_PUSH.DOUBLE) {
    for (let i = 0; i < g; i++) out.push(i === g - 1 && g >= 4 ? 'R2' : String(g + i));
  }
  if (shifterHasSeq(c)) {
    out.push('Seq −', 'Seq +');
    if (pm >= SHIFT_PUSH.DOUBLE) out.push('PD Seq −', 'PD Seq +');
  }
  return out;
}

// Shift register inputs that are still plain buttons, as 0-based numbers.
export function plainButtons(chips, controls, schema = null) {
  const used = new Set(controls.filter(Boolean).flatMap((c) => wires(c, schema)));
  return Array.from({ length: Math.min(chips * 8, BUTTONS) }, (_, i) => i).filter((i) => !used.has(i));
}

export function usedButtons(chips, controls, schema = null) {
  const list = new Set(plainButtons(chips, controls, schema));
  for (const c of controls.filter(Boolean)) for (let k = 0; k < outputs(c, schema); k++) list.add(c.out + k);
  return list;
}

// The lowest run of free buttons, treating this control's own wires as taken by
// it. Returns -1 when there is no room.
export function freeButtons(count, chips, controls, control, schema) {
  const others = controls.filter((c) => c && c.i !== control.i);
  const taken = usedButtons(chips, [...others, { ...control, type: TYPE.HAT, src: wires(control, schema) }], schema);
  for (let at = 0; at + count <= BUTTONS; at++) {
    let k = 0;
    while (k < count && !taken.has(at + k)) k++;
    if (k === count) return at;
    at += k;
  }
  return -1;
}

export function freeAxis(controls, schema) {
  const taken = new Set(controls.filter((c) => c && (c.type === TYPE.AXIS || c.type === TYPE.PEDAL || schema?.controls?.get(c.type)?.out === 'axis')).map((c) => c.out));
  return AXIS_NAMES.findIndex((_, i) => !taken.has(i));
}

export function command(slot, c) {
  return `control ${slot} ${c.type} ${c.out} ${c.option ?? 0} ${c.deadzone ?? 0} ${c.lo ?? 0} ${c.mid ?? 0} ${c.hi ?? 0} ${c.src.join(' ')}`;
}

// ---- learning --------------------------------------------------------------

// One moment, from the board's 's' and 'l' lines, as sets of sources.
export function snapshot(live, learn, hello, controls, schema = null) {
  const used = new Set(controls.filter(Boolean).flatMap((c) => wires(c, schema)));
  const on = new Set();
  const touched = new Set();
  for (let i = 0; i < 64; i++) {
    if (used.has(i)) continue;
    if (live.raw >> BigInt(i) & 1n) on.add(i);
    if (live.touched >> BigInt(i) & 1n) touched.add(i);
  }
  hello.pins.forEach((p, i) => {
    if (learn.low >>> i & 1) on.add(PIN + p);
    if (learn.touched >>> i & 1) touched.add(PIN + p);
  });
  const levels = new Map();
  hello.adc.forEach((p, i) => { if (learn.analog[i] !== 0xffff && learn.analog[i] !== undefined) levels.set(PIN + p, learn.analog[i]); });
  return { on, touched, levels };
}

// Follows analog pins and tells which one is being moved.
class Analog {
  constructor() { this.pins = new Map(); }
  see(levels) {
    for (const [src, v] of levels) {
      const p = this.pins.get(src) ?? { src, first: v, min: v, max: v, between: 0, recent: [] };
      p.min = Math.min(p.min, v);
      p.max = Math.max(p.max, v);
      p.now = v;
      // A switch only ever shows the two ends. A pot or Hall sensor stops in between.
      if (v > 400 && v < 3700) p.between++;
      p.recent.push(v);
      if (p.recent.length > 10) p.recent.shift();
      this.pins.set(src, p);
    }
  }
  moving(range, except = []) {
    return [...this.pins.values()]
      .filter((p) => p.max - p.min >= range && p.between >= 3 && !except.includes(p.src))
      .sort((a, b) => (b.max - b.min) - (a.max - a.min))[0];
  }
  static still(p) { return p.recent.length === 10 && Math.max(...p.recent) - Math.min(...p.recent) < 70; }
  static mean(p) { return Math.round(p.recent.reduce((a, b) => a + b, 0) / p.recent.length); }
}

// Collects on/off inputs in the order they first moved.
class Order {
  constructor() { this.list = []; }
  see(now, limit = 12) {
    const fresh = [...now.touched].filter((s) => !this.list.includes(s));
    // Several in one frame: the one left behind came first.
    fresh.sort((a, b) => now.on.has(a) - now.on.has(b));
    for (const s of fresh) if (this.list.length < limit) this.list.push(s);
    return fresh.length;
  }
}

// Learns a single modifier wire (Push-Down or Sequential Mode) — auto-detects
// digital switch / A3144 / 74HC165 OR analog SS49E Hall sensor (either pole!).
export function learnModifier(label) {
  const pins = new Analog();
  const baseRest = new Map();
  return {
    ask: `Activate the ${label} switch or Hall sensor once (press down / flip mode).`,
    found: '',
    done: false,
    enough: false,
    mod: null, // { wire, analog, rest }
    see(now) {
      pins.see(now.levels);
      for (const [src, v] of now.levels) {
        const p = pins.pins.get(src);
        if (!baseRest.has(src) && p && p.recent.length >= 4) baseRest.set(src, Analog.mean(p));
      }
      // 1. Check for digital switch / A3144 / 74HC165 trigger first (excludes analog-hovering pins).
      const dig = [...now.touched].find((s) => {
        const p = pins.pins.get(s);
        return !p || p.between < 3;
      });
      if (dig !== undefined) {
        this.mod = { wire: dig, analog: false, rest: DIGITAL_MOD };
        this.found = 'Detected digital switch / Hall switch.';
        this.done = true;
        return;
      }
      // 2. Check for analog SS49E Hall sensor excursion (>= 260 counts away from rest).
      for (const [src, rest] of baseRest) {
        const p = pins.pins.get(src);
        if (!p || p.between < 3) continue;
        if (Math.abs(p.now - rest) >= 260) {
          this.mod = { wire: src, analog: true, rest };
          this.found = 'Detected linear Hall sensor (SS49E).';
          this.done = true;
          return;
        }
      }
    },
  };
}

// Applies a learned modifier `{ wire, analog, rest }` to a shifter control object (returns new copy).
export function applyShifterModifier(c, which, mod) {
  const src = c.src.slice();
  const next = { ...c, src };
  const wire = mod ? mod.wire : UNUSED;
  if (c.type === TYPE.SHIFTER_XY) {
    if (which === 'push') {
      src[2] = wire;
      src[10] = mod?.analog ? Math.min(253, Math.floor(mod.rest / 16)) : UNUSED;
      if (mod && shifterPushMode(c) === SHIFT_PUSH.OFF) next.option = (c.option & ~0x18) | (SHIFT_PUSH.LATCH << 3);
      if (!mod) next.option = c.option & ~0x18;
    } else {
      src[3] = wire;
      src[11] = mod?.analog ? Math.min(253, Math.floor(mod.rest / 16)) : UNUSED;
    }
  } else if (c.type === TYPE.SHIFTER_BTN) {
    if (which === 'push') {
      src[0] = wire;
      next.mid = mod?.analog ? mod.rest : DIGITAL_MOD;
      if (mod && shifterPushMode(c) === SHIFT_PUSH.OFF) next.option = (c.option & ~0x18) | (SHIFT_PUSH.LATCH << 3);
      if (!mod) next.option = c.option & ~0x18;
    } else {
      src[1] = wire;
      next.hi = mod?.analog ? mod.rest : DIGITAL_MOD;
    }
  }
  return next;
}

const count = (n, one, many = `${one}s`) => `${n} ${n === 1 ? one : many}`;

// Each kind: name, what to do, and a learner. A learner's see() is given every
// snapshot. It sets `done` when it is sure, or `enough` when the person may
// stop, and `result` holds the controls.
export const KINDS = [
  {
    id: 'shifter_xy', minProto: 3, name: 'H / Sequential shifter (2 analog sensors)',
    about: 'Two Hall sensors or pots (4+R to 12+R), optional push-down & sequential',
    ask: 'Start in Neutral (stick up, H-mode). Push into a front gear, pull into a rear gear, then return to Neutral.',
    learner() {
      const pins = new Analog();
      let yAxis = null; // { src, lo, mid, hi }
      let yFirstSide = 0; // +1 if first excursion went above mid, -1 if below
      const stops = new Map(); // src -> [mean values in visit order]
      return {
        see(now) {
          pins.see(now.levels);
          if (!yAxis) {
            const p = pins.moving(380);
            if (!p) return;
            // Remember which side was visited first (front gear!)
            if (!yFirstSide) {
              if (p.max - p.first > 160) yFirstSide = +1;
              else if (p.first - p.min > 160) yFirstSide = -1;
            }
            const reachedBoth = p.max - p.first > 160 && p.first - p.min > 160;
            if (!reachedBoth || !Analog.still(p) || Math.abs(p.now - p.first) > 140) {
              this.found = reachedBoth ? 'Return to Neutral and hold still for a moment.' : 'Moving front/back detected. Push both front and rear, then Neutral.';
              return;
            }
            const mid = Analog.mean(p);
            const hi = yFirstSide >= 0 ? p.max : p.min;
            const lo = yFirstSide >= 0 ? p.min : p.max;
            yAxis = { src: p.src, lo, mid, hi };
            for (const q of pins.pins.values()) Object.assign(q, { min: q.now, max: q.now, first: q.now, between: 0, recent: [] });
            this.ask = 'Now move left-to-right across every H-gate column, pausing briefly in each lane (e.g. 1/2 → 3/4 → 5/6 → 7/R), then press Done.';
            this.found = 'Front/back sensor found. Waiting for left/right columns…';
            return;
          }
          // Phase 2: Learn 2..6 X-axis column centers in order!
          for (const p of pins.pins.values()) {
            if (p.src === yAxis.src || !Analog.still(p)) continue;
            const list = stops.get(p.src) ?? stops.set(p.src, []).get(p.src);
            const v = Analog.mean(p);
            const same = list.findIndex((x) => Math.abs(x - v) < 100);
            if (same < 0) list.push(v);
            else list[same] = v;
          }
          const px = pins.moving(260, [yAxis.src]);
          const cols = px ? (stops.get(px.src) ?? []).slice(0, 6) : [];
          this.enough = cols.length >= 2;
          if (px && cols.length >= 2) {
            const packed = Array(6).fill(UNUSED);
            cols.forEach((v, idx) => { packed[idx] = Math.min(253, Math.floor(v / 16)); });
            this.found = `Found ${count(cols.length, 'column')} (${cols.length * 2} base gears). You can add Push-Down & Sequential right after clicking Done.`;
            this.result = [{
              type: TYPE.SHIFTER_XY,
              option: cols.length, // push=OFF, seqSoft=0 until configured
              deadzone: 58,
              lo: yAxis.lo,
              mid: yAxis.mid,
              hi: yAxis.hi,
              src: [yAxis.src, px.src, UNUSED, UNUSED, ...packed, UNUSED, UNUSED],
            }];
          } else if (px) {
            this.found = `Left/right sensor found — pause in each column (${cols.length} so far).`;
          }
        },
      };
    },
  },
  {
    id: 'shifter_btn', minProto: 3, name: 'H / Sequential shifter (switches / Hall per gear)',
    about: 'Microswitches, A3144 Hall sensors or shift-register inputs, optional push-down & sequential',
    ask: 'Shift into each gear in order (1 → 2 → 3 → … → R), returning to Neutral between gears, then press Done.',
    learner() {
      const order = new Order();
      return {
        see(now) {
          order.see(now, 10);
          const n = order.list.length;
          this.found = n ? `${count(n, 'gear')} learned so far. You can add Push-Down & Sequential right after clicking Done.` : '';
          this.enough = n >= 2;
          if (n >= 2) {
            const seqDn = n >= 4 ? 2 : 0;
            const seqUp = n >= 4 ? 3 : 1;
            this.result = [{
              type: TYPE.SHIFTER_BTN,
              option: seqDn,
              deadzone: 10,
              lo: seqUp,
              mid: DIGITAL_MOD,
              hi: DIGITAL_MOD,
              src: [UNUSED, UNUSED, ...order.list],
            }];
          }
        },
      };
    },
  },
  {
    id: 'encoder', name: 'Rotary encoder', about: 'Turns forever, with clicks',
    ask: 'Turn it slowly in one direction, one click at a time.',
    learner() {
      const order = new Order();
      const rests = new Set();
      let moved = false;
      let quiet = 0;
      let clicks = 0;
      return {
        see(now) {
          order.see(now, 2);
          const [a, b] = order.list;
          if (b === undefined) { this.found = order.list.length ? 'Found one wire of it. Keep turning.' : ''; return; }
          if (now.touched.has(a) || now.touched.has(b)) { moved = true; quiet = 0; return; }
          if (++quiet >= 4 && moved) {
            moved = false;
            clicks++;
            rests.add(now.on.has(a) * 1 + now.on.has(b) * 2);
          }
          this.found = `${count(Math.min(clicks, 6), 'click')} of 6`;
          if (clicks < 6) return;
          // Where it comes to rest tells how many steps make one click.
          const option = rests.has(1) || rests.has(2) ? (rests.size === 1 ? 4 : 1) : rests.size === 2 ? 2 : 4;
          this.result = [{ type: TYPE.ENCODER, option, src: [a, b] }];
          this.done = true;
        },
      };
    },
  },
  {
    id: 'switch', name: 'Rotary switch, one wire per position', about: 'Such as a 6 or 12 position switch',
    ask: 'Turn it to the first position. Then turn it slowly through every position to the last, and press Done.',
    learner() {
      const order = new Order();
      return {
        see(now) {
          order.see(now);
          this.found = order.list.length ? `${count(order.list.length, 'position')} so far` : '';
          this.enough = order.list.length >= 2;
          this.result = [{ type: TYPE.SWITCH, option: 0, src: order.list.slice() }];
        },
      };
    },
  },
  {
    id: 'ladder', name: 'Rotary switch with resistors', about: 'Many positions on one analog wire',
    ask: 'Turn it to the first position. Then turn it slowly to the last, stopping a second on each, and press Done.',
    learner() {
      const pins = new Analog();
      const stops = new Map();
      return {
        see(now) {
          pins.see(now.levels);
          for (const p of pins.pins.values()) {
            const list = stops.get(p.src) ?? stops.set(p.src, []).get(p.src);
            if (!Analog.still(p)) continue;
            const v = Analog.mean(p);
            const same = list.findIndex((x) => Math.abs(x - v) < 110);
            if (same < 0) list.push(v);
            else list[same] = v;
          }
          const p = pins.moving(300);
          const list = p ? stops.get(p.src).slice(0, 11) : [];
          this.found = list.length > 1 ? `${count(list.length, 'position')} so far` : '';
          this.enough = list.length >= 2;
          if (p) this.result = [{ type: TYPE.LADDER, option: 0, src: [p.src, ...list.map((v) => Math.min(254, Math.floor(v / 16)))] }];
        },
      };
    },
  },
  {
    id: 'stick', name: 'Joystick', about: 'Two analog wires, springs back to the middle',
    ask: 'Push it all the way left, all the way right, and let go.',
    learner() {
      const pins = new Analog();
      const got = [];
      return {
        see(now) {
          pins.see(now.levels);
          const p = pins.moving(1800, got.map((g) => g.src));
          this.found = got.length ? 'Left and right found.' : '';
          if (!p) return;
          // Both sides visited, and back where it started.
          const reached = p.max - p.first > 600 && p.first - p.min > 600;
          if (!reached || !Analog.still(p) || Math.abs(p.now - p.first) > 350) return;
          got.push({ type: TYPE.AXIS, option: 1, deadzone: 5, src: [p.src], lo: p.min, mid: Analog.mean(p), hi: p.max });
          // Pushing one way nudges the other, so start afresh for the second.
          for (const q of pins.pins.values()) Object.assign(q, { min: q.now, max: q.now, first: q.now, between: 0 });
          this.ask = 'Now push it all the way up, all the way down, and let go.';
          if (got.length === 2) { this.result = got; this.done = true; }
        },
      };
    },
  },
  {
    id: 'pedal_adc', minProto: 3, name: 'Pedal / Handbrake (Hall or pot)', about: 'One analog wire with adaptive smoothing, deadzones & response curve',
    ask: 'Press the pedal all the way down, let it return fully to rest, then press Done.',
    learner() {
      const pins = new Analog();
      return {
        see(now) {
          pins.see(now.levels);
          const p = pins.moving(450);
          if (!p) return;
          this.found = `Moved through ${Math.round((p.max - p.min) / 40.95)} % of its range`;
          this.enough = true;
          const highRest = p.now - p.min > p.max - p.now;
          // Default: ADC (0), Linear (0), AutoZero off (0), Medium smoothing (2 << 5 = 64)
          this.result = [{ type: TYPE.PEDAL, option: 64, deadzone: 2, src: [p.src], mid: 0, lo: highRest ? p.max : p.min, hi: highRest ? p.min : p.max }];
        },
      };
    },
  },
  {
    id: 'pedal_hx711', minProto: 3, name: 'Load-cell Pedal (HX711)', about: 'Two digital wires (DT + SCK) with spike filter, auto-zero & hydraulic curve',
    ask: 'Pick the DT and SCK pins wired to your HX711 module, then press Add.',
    hx711Picker: true,
    learner() {
      return { see() {}, enough: false };
    },
  },
  {
    id: 'pot', name: 'Pot, slider or analog paddle', about: 'One analog wire',
    ask: 'Move it all the way to both ends. Leave it at the end that should be zero, and press Done.',
    learner() {
      const pins = new Analog();
      return {
        see(now) {
          pins.see(now.levels);
          const p = pins.moving(500);
          if (!p) return;
          this.found = `Moved through ${Math.round((p.max - p.min) / 40.95)} % of its range`;
          this.enough = true;
          const high = p.now - p.min > p.max - p.now;
          this.result = [{ type: TYPE.AXIS, option: 0, deadzone: 2, src: [p.src], mid: 0, lo: high ? p.max : p.min, hi: high ? p.min : p.max }];
        },
      };
    },
  },
  {
    id: 'hat', name: 'D-pad or 5-way switch', about: 'Four directions; its push button stays a normal button',
    ask: 'Press up and let go.',
    learner() {
      const list = [];
      const names = ['up', 'right', 'down', 'left'];
      let waiting = null;
      return {
        see(now) {
          if (waiting !== null) {
            if (now.on.has(waiting) || now.touched.has(waiting)) return;
            waiting = null;
          }
          const next = [...now.on].find((s) => now.touched.has(s) && !list.includes(s));
          if (next === undefined) return;
          list.push(next);
          waiting = next;
          this.found = `${names.slice(0, list.length).join(', ')} found`;
          this.ask = list.length < 4 ? `Press ${names[list.length]} and let go.` : '';
          if (list.length === 4) { this.result = [{ type: TYPE.HAT, src: list }]; this.done = true; }
        },
      };
    },
  },
  {
    id: 'toggle', name: 'Toggle switch', about: 'Stays on or off; each flip taps a button',
    ask: 'Flip it once.',
    learner: () => single(TYPE.TOGGLE, () => true),
  },
  {
    id: 'button', name: 'Button on its own pin', about: 'Buttons on the shift registers already work',
    ask: 'Press it.',
    learner: () => single(TYPE.BUTTON, isPin),
  },
];

const KIND_TYPE = {
  pedal_adc: TYPE.PEDAL, pedal_hx711: TYPE.PEDAL,
  shifter_xy: TYPE.SHIFTER_XY, shifter_btn: TYPE.SHIFTER_BTN, encoder: TYPE.ENCODER,
  switch: TYPE.SWITCH, ladder: TYPE.LADDER, stick: TYPE.AXIS, pot: TYPE.AXIS,
  hat: TYPE.HAT, toggle: TYPE.TOGGLE, button: TYPE.BUTTON,
};

// Generic learners used by future firmware-defined control types (`cdef`, id >= 10).
function genericLearner(def) {
  const lr = def.lr || 'pin_one';
  const base = { type: def.id, option: def.dopt ?? 0, deadzone: def.ddz ?? 0 };
  if (lr === 'pin_one') {
    return {
      see(now) {
        const src = [...now.touched][0];
        if (src === undefined) return;
        this.result = [{ ...base, src: [src] }];
        this.done = true;
      },
    };
  }
  if (lr === 'pin_order') {
    const order = new Order();
    return {
      see(now) {
        order.see(now, def.max ?? 12);
        this.found = order.list.length ? `${count(order.list.length, 'input')} so far` : '';
        this.enough = order.list.length >= (def.min ?? 2);
        this.result = [{ ...base, src: order.list.slice() }];
      },
    };
  }
  if (lr === 'analog_one') {
    const pins = new Analog();
    return {
      see(now) {
        pins.see(now.levels);
        const p = pins.moving(450);
        if (!p) return;
        this.found = `Moved through ${Math.round((p.max - p.min) / 40.95)} % of its range`;
        this.enough = true;
        const high = p.now - p.min > p.max - p.now;
        this.result = [{ ...base, src: [p.src], mid: Math.round((p.min + p.max) / 2), lo: high ? p.max : p.min, hi: high ? p.min : p.max }];
      },
    };
  }
  if (lr === 'analog_two') {
    const pins = new Analog();
    const got = [];
    return {
      see(now) {
        pins.see(now.levels);
        const p = pins.moving(450, got.map((g) => g.src));
        if (!p || !Analog.still(p)) return;
        got.push({ src: p.src, min: p.min, max: p.max });
        for (const q of pins.pins.values()) Object.assign(q, { min: q.now, max: q.now, first: q.now, between: 0, recent: [] });
        this.found = got.length === 1 ? 'First analog input found. Move the second one.' : 'Both analog inputs found.';
        if (got.length >= 2) {
          this.result = [{ ...base, src: [got[0].src, got[1].src], lo: got[0].min, mid: Math.round((got[0].min + got[0].max) / 2), hi: got[0].max }];
          this.done = true;
        }
      },
    };
  }
  const built = KINDS.find((k) => k.id === lr);
  if (built) {
    const inner = built.learner();
    return {
      see(now) {
        inner.see.call(this, now);
        if (this.result) this.result = this.result.map((r) => ({ ...r, type: def.id }));
      },
    };
  }
  return single(def.id, () => true);
}

const GENERIC_ASK = {
  pin_one: 'Press or activate it once.',
  pin_order: 'Activate each input in order, then press Done.',
  analog_one: 'Move it all the way through its range, leave it at rest, and press Done.',
  analog_two: 'Move the first analog input through its range and pause, then move the second.',
};

// Returns control kinds available for the connected firmware (firmware schema first, protocol fallback for older boards).
export function kindsFor(helloOrProto = 3, schema = null) {
  const proto = typeof helloOrProto === 'number' ? helloOrProto : (helloOrProto?.proto ?? 2);
  let base;
  if (Array.isArray(schema?.types)) {
    const allowed = new Set(schema.types);
    base = KINDS.filter((k) => allowed.has(KIND_TYPE[k.id]));
  } else {
    base = KINDS.filter((k) => (k.minProto ?? 2) <= proto);
  }
  const custom = [];
  if (schema?.controls) {
    for (const def of schema.controls.values()) {
      if (def.id < 11) continue;
      custom.push({
        id: `cdef_${def.id}`,
        cdef: def,
        name: def.n || `Control #${def.id}`,
        about: def.a || 'Firmware-defined control',
        ask: def.ask || GENERIC_ASK[def.lr] || GENERIC_ASK.pin_one,
        learner: () => genericLearner(def),
      });
    }
  }
  return [...base, ...custom];
}

function single(type, allowed) {
  return {
    see(now) {
      const src = [...now.touched].find(allowed);
      if (src === undefined) return;
      this.result = [{ type, option: 0, src: [src] }];
      this.done = true;
    },
  };
}

// Gives new controls their slots, buttons and axes. Throws when full.
export function place(found, hello, chips, controls, schema = null) {
  const all = controls.slice();
  return found.map((c) => {
    let i = 0;
    while (all[i]) i++;
    if (i >= hello.controls) throw new Error(`This board holds ${hello.controls} controls, and all are used.`);
    const control = { deadzone: 0, lo: 0, mid: 0, hi: 0, option: 0, out: 0, ...c, i };
    const def = schema?.controls?.get(c.type);
    const isAxisOut = c.type === TYPE.AXIS || c.type === TYPE.PEDAL || def?.out === 'axis';
    const isHatOut = c.type === TYPE.HAT || def?.out === 'hat';
    if (isAxisOut) {
      control.out = freeAxis(all, schema);
      if (control.out < 0) throw new Error('All 8 axes are in use.');
    } else if (!isHatOut) {
      const need = outputs(control, schema);
      if (need > 0) {
        control.out = freeButtons(need, chips, all, control, schema);
        if (control.out < 0) throw new Error('There are not enough free button numbers left.');
      }
    }
    all[i] = control;
    return control;
  });
}
