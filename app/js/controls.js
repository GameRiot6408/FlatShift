// SPDX-License-Identifier: GPL-3.0-or-later
// The kinds of control, how they are learned by moving them, and which buttons
// they get. No page code here: tests/controls.test.mjs runs this in Node.

export const TYPE = { BUTTON: 1, TOGGLE: 2, ENCODER: 3, SWITCH: 4, LADDER: 5, AXIS: 6, HAT: 7 };
export const AXIS_NAMES = ['X', 'Y', 'Z', 'Rx', 'Ry', 'Rz', 'Slider', 'Dial'];
export const BUTTONS = 60;
const PIN = 128;

export const isPin = (src) => src >= PIN;
export const pinOf = (src) => src - PIN;
export const analog = (c) => c.type === TYPE.AXIS || c.type === TYPE.LADDER;
export const wires = (c) => (analog(c) ? c.src.slice(0, 1) : c.src);
export const positions = (c) => (c.type === TYPE.LADDER ? c.src.length - 1 : c.src.length);

export function outputs(c) {
  switch (c.type) {
    case TYPE.BUTTON: return 1;
    case TYPE.TOGGLE: return c.option ? 2 : 1;
    case TYPE.ENCODER: return 2;
    case TYPE.SWITCH:
    case TYPE.LADDER: return c.option === 1 ? 2 : positions(c);
    default: return 0;
  }
}

// Shift register inputs that are still plain buttons, as 0-based numbers.
export function plainButtons(chips, controls) {
  const used = new Set(controls.filter(Boolean).flatMap(wires));
  return Array.from({ length: Math.min(chips * 8, BUTTONS) }, (_, i) => i).filter((i) => !used.has(i));
}

export function usedButtons(chips, controls) {
  const list = new Set(plainButtons(chips, controls));
  for (const c of controls.filter(Boolean)) for (let k = 0; k < outputs(c); k++) list.add(c.out + k);
  return list;
}

// The lowest run of free buttons, treating this control's own wires as taken by
// it. Returns -1 when there is no room.
export function freeButtons(count, chips, controls, control) {
  const others = controls.filter((c) => c && c.i !== control.i);
  const taken = usedButtons(chips, [...others, { ...control, type: TYPE.HAT }]);
  for (let at = 0; at + count <= BUTTONS; at++) {
    let k = 0;
    while (k < count && !taken.has(at + k)) k++;
    if (k === count) return at;
    at += k;
  }
  return -1;
}

export function freeAxis(controls) {
  const taken = new Set(controls.filter((c) => c?.type === TYPE.AXIS).map((c) => c.out));
  return AXIS_NAMES.findIndex((_, i) => !taken.has(i));
}

export function command(slot, c) {
  return `control ${slot} ${c.type} ${c.out} ${c.option ?? 0} ${c.deadzone ?? 0} ${c.lo ?? 0} ${c.mid ?? 0} ${c.hi ?? 0} ${c.src.join(' ')}`;
}

// ---- learning --------------------------------------------------------------

// One moment, from the board's 's' and 'l' lines, as sets of sources.
export function snapshot(live, learn, hello, controls) {
  const used = new Set(controls.filter(Boolean).flatMap(wires));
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
      // A switch only ever shows the two ends. A pot stops in between.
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

const count = (n, one, many = `${one}s`) => `${n} ${n === 1 ? one : many}`;

// Each kind: name, what to do, and a learner. A learner's see() is given every
// snapshot. It sets `done` when it is sure, or `enough` when the person may
// stop, and `result` holds the controls.
export const KINDS = [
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
export function place(found, hello, chips, controls) {
  const all = controls.slice();
  return found.map((c) => {
    let i = 0;
    while (all[i]) i++;
    if (i >= hello.controls) throw new Error(`This board holds ${hello.controls} controls, and all are used.`);
    const control = { deadzone: 0, lo: 0, mid: 0, hi: 0, option: 0, out: 0, ...c, i };
    if (c.type === TYPE.AXIS) {
      control.out = freeAxis(all);
      if (control.out < 0) throw new Error('All 8 axes are in use.');
    } else if (c.type !== TYPE.HAT) {
      control.out = freeButtons(outputs(control), chips, all, control);
      if (control.out < 0) throw new Error('There are not enough free button numbers left.');
    }
    all[i] = control;
    return control;
  });
}
