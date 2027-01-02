// SPDX-License-Identifier: GPL-3.0-or-later
// The list of controls, live shifter gate visualizer, and adding one by moving it.
import {
  AXIS_NAMES, BUTTONS, PEDAL_CURVES, PEDAL_ROLES, SHIFT_FLAGS, SHIFT_PUSH, TYPE, UNUSED,
  applyShifterModifier, command, freeButtons, isPedal, isPedalHx711, isPin, isShifter, kindsFor, learnModifier,
  outputs, pinOf, place, readingOffset, shifterCols, shifterGears, shifterHButtons,
  shifterHasSeq, shifterLabels, shifterModeAnalog, shifterModeWire, shifterPushAnalog,
  shifterPushMode, shifterPushWire, snapshot, wires,
} from './controls.js';
import { STATUS, supportsShifter } from './board.js';
import { h, setText, toast } from './util.js';

const NAMES = {
  [TYPE.BUTTON]: 'Button', [TYPE.TOGGLE]: 'Toggle switch', [TYPE.ENCODER]: 'Encoder',
  [TYPE.SWITCH]: 'Rotary switch', [TYPE.LADDER]: 'Rotary switch', [TYPE.AXIS]: 'Pot', [TYPE.HAT]: 'D-pad',
  [TYPE.SHIFTER_XY]: 'H / Sequential shifter (2-axis)',
  [TYPE.SHIFTER_BTN]: 'H / Sequential shifter (switches)',
  [TYPE.PEDAL]: 'Pedal / Handbrake',
};
const HAT = ['Up', 'Up right', 'Right', 'Down right', 'Down', 'Down left', 'Left', 'Up left', ''];

export function createControls(root, board, send) {
  let learning = null; // { kind, learner, modTarget?: { control, which } }
  let choosing = false;
  let key = '';
  let shown = false;
  let rows = [];

  const list = () => board.controls.filter(Boolean);
  const pinName = (p) => `${board.hello.prefix}${board.hello.prefix === 'D' ? '' : ' '}${p}`;
  const srcName = (s) => (s === UNUSED ? 'none' : isPin(s) ? pinName(pinOf(s)) : `input ${s + 1}`);
  const wireNames = (all) => {
    const inputs = all.filter((s) => !isPin(s)).map((s) => s + 1);
    const inOrder = inputs.length > 2 && inputs.every((n, i) => !i || n === inputs[i - 1] + 1);
    return [
      ...(inputs.length ? [`input${inputs.length > 1 ? 's' : ''} ${inOrder ? `${inputs[0]} to ${inputs.at(-1)}` : inputs.join(', ')}`] : []),
      ...all.filter(isPin).map((s) => pinName(pinOf(s))),
    ].join(', ');
  };
  // Analog pins nothing else is using.
  const freePins = (onlyAdc = false) => {
    const taken = new Set(list().flatMap((c) => wires(c, board.schema)).filter(isPin).map(pinOf));
    if (board.cfg.chips) for (const p of [board.cfg.data, board.cfg.clk, board.cfg.load]) taken.add(p);
    if (board.cfg.ffb_en) for (const p of [4, 5, 6, 7, 8, 9, 10, 11, 12, 15, 16, 17, 18]) taken.add(p);
    const pool = onlyAdc ? board.hello.adc : board.hello.pins;
    return pool.filter((p) => !taken.has(p));
  };
  const freeAnalog = () => freePins(true).map(pinName);

  function change(c, patch) {
    const next = { ...c, ...patch };
    // A different option can need more buttons than there is room for here.
    if (outputs(next, board.schema) > outputs(c, board.schema) || next.out + outputs(next, board.schema) > BUTTONS) {
      const at = freeButtons(outputs(next, board.schema), board.cfg.chips, board.controls, next, board.schema);
      if (at < 0) return toast('There are not enough free button numbers for that.', 'bad');
      next.out = at;
    }
    send(command(c.i, next));
  }

  function schemaOptionWidgets(c, defs) {
    if (!Array.isArray(defs) || !defs.length) return [];
    const out = [];
    for (const d of defs) {
      if (d.act === 'swap_lohi') {
        out.push(h('button', { class: 'btn', text: d.l || 'Reverse', onclick: () => change(c, { lo: c.hi, hi: c.lo }) }));
        continue;
      }
      if (d.act === 'swap_src' && c.src.length >= 2) {
        out.push(h('button', { class: 'btn', text: d.l || 'Swap', onclick: () => change(c, { src: [c.src[1], c.src[0], ...c.src.slice(2)] }) }));
        continue;
      }
      if (d.act === 'rev_src') {
        out.push(h('button', { class: 'btn', text: d.l || 'Reverse order', onclick: () => change(c, { src: c.src.slice().reverse() }) }));
        continue;
      }
      const f = d.f || 'opt';
      const shift = d.s ?? 0;
      const mask = d.m ?? (d.c ? (1 << Math.ceil(Math.log2(Math.max(2, d.c.length)))) - 1 : 1);
      const cur = f === 'opt' ? ((c.option >> shift) & mask) : (c[f] ?? 0);
      const applyVal = (v) => {
        if (f === 'opt') change(c, { option: (c.option & ~(mask << shift)) | ((v & mask) << shift) });
        else change(c, { [f]: v });
      };
      if (Array.isArray(d.c)) {
        out.push(select(d.l || 'Mode', d.c.map((t, i) => [i, t]), cur, applyVal));
      } else if (d.b) {
        out.push(select(d.l || 'Option', [[0, 'Off'], [1, 'On']], cur ? 1 : 0, applyVal));
      } else if (Array.isArray(d.v)) {
        const u = d.u || '';
        const vals = [...new Set([...d.v, cur])].sort((a, b) => a - b);
        out.push(select(d.l || f, vals.map((n) => [n, `${n}${u}`]), cur, applyVal));
      } else if (Array.isArray(d.r) && d.r.length >= 2) {
        const [min, max, step = 1] = d.r;
        const u = d.u || '';
        const readout = h('span', { class: 'range-val', text: `${cur}${u}` });
        const inp = h('input', { type: 'range', min, max, step, value: cur });
        inp.addEventListener('input', () => setText(readout, `${inp.value}${u}`));
        inp.addEventListener('change', () => applyVal(Number(inp.value)));
        out.push(h('label', { class: 'range-label' }, h('span', {}, d.l || f, ' ', readout), inp));
      }
    }
    return out;
  }

  function select(label, options, value, onchange) {
    const node = h('select', {}, options.map(([v, text]) => h('option', { value: v, selected: v === value, text })));
    node.addEventListener('change', () => onchange(Number(node.value)));
    return h('label', {}, label, node);
  }

  function beginModifierLearn(c, which) {
    const label = which === 'push' ? 'Push-Down' : 'Sequential Mode';
    const currentWire = which === 'push' ? shifterPushWire(c) : shifterModeWire(c);
    let target = c;
    if (currentWire !== UNUSED) {
      target = applyShifterModifier(c, which, null);
      send(command(c.i, target));
    }
    learning = {
      kind: { id: 'modifier', name: `${label} sensor` },
      learner: learnModifier(label),
      modTarget: { control: target, which },
    };
    choosing = false;
    send('learn 1');
    draw();
  }

  function shifterOptions(c) {
    const flip = (text, patch) => h('button', { class: 'btn', text, onclick: () => change(c, patch) });
    const pm = shifterPushMode(c);
    const hasPush = shifterPushWire(c) !== UNUSED;
    const hasMode = shifterModeWire(c) !== UNUSED;
    const softSeq = !!(c.option & SHIFT_FLAGS.SOFT);
    const hasSeq = shifterHasSeq(c);
    const seqSwap = !!(c.option & SHIFT_FLAGS.SWAP);
    const seqTap = !!(c.option & SHIFT_FLAGS.TAP);
    const parts = [];

    parts.push(
      select('Push-Down layer', [
        [SHIFT_PUSH.OFF, 'Off (single layer)'],
        [SHIFT_PUSH.REV, 'Reverse only (G29 style)'],
        [SHIFT_PUSH.DOUBLE, 'All gears double (live)'],
        [SHIFT_PUSH.LATCH, 'All gears double (hands-free latch)'],
      ], pm, (v) => change(c, { option: (c.option & ~0x18) | (v << 3) })),
      h('button', {
        class: 'btn',
        text: hasPush ? `Re-learn Push-Down (${srcName(shifterPushWire(c))}${shifterPushAnalog(c) ? ' Hall' : ''})` : 'Learn Push-Down sensor',
        onclick: () => beginModifierLearn(c, 'push'),
      }),
      hasPush && h('button', { class: 'btn', text: 'Clear Push-Down', onclick: () => change(c, applyShifterModifier(c, 'push', null)) }),
      select('Mode switch', [
        [0, hasMode ? `Hardware sensor (${srcName(shifterModeWire(c))}${shifterModeAnalog(c) ? ' Hall' : ''})` : 'H-pattern only'],
        [1, 'Force Sequential (software)'],
      ], softSeq ? 1 : 0, (v) => change(c, { option: v ? (c.option | SHIFT_FLAGS.SOFT) : (c.option & ~SHIFT_FLAGS.SOFT) })),
      h('button', {
        class: 'btn',
        text: hasMode ? 'Re-learn Mode sensor' : 'Learn Mode (H↔Seq) sensor',
        onclick: () => beginModifierLearn(c, 'mode'),
      }),
      hasMode && h('button', { class: 'btn', text: 'Clear Mode', onclick: () => change(c, applyShifterModifier(c, 'mode', null)) }),
    );

    if (hasSeq) {
      parts.push(
        select('Sequential output', [[0, 'Hold while pushed'], [1, 'Timed tap (prevents double shift)']], seqTap ? 1 : 0,
          (v) => change(c, { option: v ? (c.option | SHIFT_FLAGS.TAP) : (c.option & ~SHIFT_FLAGS.TAP) })),
        flip(seqSwap ? 'Seq dir: Forward = Up' : 'Seq dir: Pull Back = Up', {
          option: seqSwap ? (c.option & ~SHIFT_FLAGS.SWAP) : (c.option | SHIFT_FLAGS.SWAP),
        }),
      );
    }

    if (c.type === TYPE.SHIFTER_XY) {
      const cols = shifterCols(c);
      const revCols = c.src.slice();
      const activeCols = revCols.slice(4, 4 + cols).reverse();
      activeCols.forEach((v, i) => { revCols[4 + i] = v; });
      parts.push(
        select('Y engage', [...new Set([35, 45, 55, 58, 65, 75, c.deadzone])].sort((a, b) => a - b).map((n) => [n, `${n} %`]),
          c.deadzone, (deadzone) => change(c, { deadzone })),
        flip('Invert Y', { lo: c.hi, hi: c.lo }),
        flip('Reverse columns', { src: revCols }),
      );
    } else {
      const g = shifterGears(c);
      const gearChoices = Array.from({ length: g }, (_, i) => [i, i === g - 1 && g >= 4 ? 'Reverse' : `Gear ${i + 1}`]);
      const revGears = [c.src[0], c.src[1], ...c.src.slice(2).reverse()];
      parts.push(
        select('Misshift filter', [...new Set([0, 5, 10, 15, 25, 40, c.deadzone])].sort((a, b) => a - b).map((n) => [n, `${n} ms`]),
          c.deadzone, (deadzone) => change(c, { deadzone })),
        hasSeq && select('Seq Down gate', gearChoices.slice(0, Math.min(8, g)), c.option & 7,
          (v) => v !== c.lo && change(c, { option: (c.option & ~7) | v })),
        hasSeq && select('Seq Up gate', gearChoices, c.lo,
          (v) => v !== (c.option & 7) && change(c, { lo: v })),
        flip('Reverse gear order', { src: revGears }),
      );
    }
    return parts.filter(Boolean);
  }

  function options(c) {
    const flip = (text, patch) => h('button', { class: 'btn', text, onclick: () => change(c, patch) });
    const parts = [];
    if (isShifter(c)) parts.push(...shifterOptions(c));
    if (c.type === TYPE.ENCODER) {
      parts.push(
        select('One click is', [[4, '4 steps (most encoders)'], [2, '2 steps'], [1, '1 step']], c.option, (option) => change(c, { option })),
        flip('Swap direction', { src: [c.src[1], c.src[0]] }));
    }
    if (c.type === TYPE.SWITCH || c.type === TYPE.LADDER) {
      const src = c.type === TYPE.SWITCH ? c.src.slice().reverse() : [c.src[0], ...c.src.slice(1).reverse()];
      parts.push(
        select('Turning it', [[0, 'holds one button per position'], [2, 'taps one button per position'], [1, 'taps up or down']], c.option, (option) => change(c, { option })),
        flip('Reverse order', { src }));
    }
    if (c.type === TYPE.TOGGLE) {
      parts.push(select('Flipping it taps', [[0, 'the same button both ways'], [1, 'one button for on, one for off']], c.option, (option) => change(c, { option })));
    }
    if (isPedal(c)) {
      const curve = (c.option >> 1) & 7;
      const autoZero = (c.option >> 4) & 1;
      const smooth = (c.option >> 5) & 3;
      const liveRaw = () => board.readings[readingOffset(board.controls, c.i)];
      parts.push(
        select('Role', PEDAL_ROLES.map((t, i) => [i, t]), c.mid ?? 0, (mid) => change(c, { mid })),
        select('Curve', PEDAL_CURVES.map((t, i) => [i, t]), curve, (v) => change(c, { option: (c.option & ~0x0E) | (v << 1) })),
        select('Smoothing', [[0, 'Off'], [1, 'Light'], [2, 'Medium'], [3, 'Heavy']], smooth, (v) => change(c, { option: (c.option & ~0x60) | (v << 5) })),
        select('Auto-zero drift', [[0, 'Off'], [1, 'On']], autoZero, (v) => change(c, { option: v ? (c.option | 0x10) : (c.option & ~0x10) })),
        select('Dead zone', [...new Set([0, 2, 5, 8, 12, 20, c.deadzone])].sort((a, b) => a - b).map((n) => [n, `${n} %`]), c.deadzone, (deadzone) => change(c, { deadzone })),
        h('button', { class: 'btn', text: 'Set rest (0%)', onclick: () => send(`tare ${c.i}`) }),
        h('button', { class: 'btn', text: 'Set max (100%)', onclick: () => {
          const r = liveRaw();
          if (r !== undefined && r !== c.lo) change(c, { hi: r });
          else toast('Press the pedal firmly before clicking Set max.', 'bad');
        } }),
        flip('Reverse', { lo: c.hi, hi: c.lo }),
      );
    }
    const def = board.schema?.controls?.get(c.type);
    if (def?.ext) parts.push(...schemaOptionWidgets(c, def.ext));
    if (c.type >= 11 && def?.o) parts.push(...schemaOptionWidgets(c, def.o));
    const isAxisOut = c.type === TYPE.AXIS || isPedal(c) || def?.out === 'axis';
    const isHatOut = c.type === TYPE.HAT || def?.out === 'hat';
    if (c.type === TYPE.AXIS) {
      parts.push(
        select('Axis', AXIS_NAMES.map((n, i) => [i, n]), c.out, (out) => change(c, { out })),
        select('Dead zone', [...new Set([0, 2, 5, 8, 12, 20, c.deadzone])].sort((a, b) => a - b).map((n) => [n, `${n} %`]), c.deadzone, (deadzone) => change(c, { deadzone })),
        flip('Reverse', { lo: c.hi, hi: c.lo }));
    } else if (isAxisOut) {
      parts.push(select('Axis', AXIS_NAMES.map((n, i) => [i, n]), c.out, (out) => change(c, { out })));
    } else if (!isHatOut) {
      const n = outputs(c, board.schema);
      if (n > 0) parts.push(select(n > 1 ? 'First button' : 'Button', Array.from({ length: BUTTONS + 1 - n }, (_, i) => [i, String(i + 1)]), c.out, (out) => change(c, { out })));
    }
    parts.push(h('button', { class: 'btn danger', text: 'Remove', onclick: () => send(`control ${c.i} 0`) }));
    return parts;
  }

  function buildGateViz(c) {
    const g = shifterGears(c);
    const cols = c.type === TYPE.SHIFTER_XY ? shifterCols(c) : Math.ceil(g / 2);
    const labels = shifterLabels(c);
    const pm = shifterPushMode(c);
    const hBtns = shifterHButtons(c);
    const tiles = [];
    const topRow = [];
    const botRow = [];
    for (let col = 0; col < cols; col++) {
      const topIdx = col * 2;
      const botIdx = col * 2 + 1;
      const makeTile = (idx) => {
        if (idx >= g) return h('span', { class: 'gate-cell empty' });
        const sub = pm >= SHIFT_PUSH.DOUBLE ? ` / ${labels[g + idx]}` : (pm === SHIFT_PUSH.REV && idx === g - 1 ? ' / R' : '');
        const el = h('span', { class: 'gate-cell', text: `${labels[idx]}${sub}` });
        tiles.push({ idx, el });
        return el;
      };
      topRow.push(makeTile(topIdx));
      botRow.push(makeTile(botIdx));
    }
    const dot = c.type === TYPE.SHIFTER_XY ? h('i', { class: 'gate-dot' }) : null;
    const seqTiles = [];
    if (shifterHasSeq(c)) {
      const seqCount = pm >= SHIFT_PUSH.DOUBLE ? 4 : 2;
      for (let k = 0; k < seqCount; k++) {
        const el = h('span', { class: 'gate-seq', text: labels[hBtns + k] });
        seqTiles.push({ offset: hBtns + k, el });
      }
    }
    const box = h('div', { class: 'gate-wrap' },
      h('div', { class: 'gate-grid', style: `--gcols:${cols}` }, ...topRow, ...botRow, dot),
      seqTiles.length && h('div', { class: 'gate-seq-row' }, ...seqTiles.map((s) => s.el)));
    return { box, tiles, seqTiles, dot, g, pm, hBtns, labels };
  }

  function row(c) {
    const def = board.schema?.controls?.get(c.type);
    const n = outputs(c, board.schema);
    const isAxisOut = c.type === TYPE.AXIS || isPedal(c) || def?.out === 'axis' || def?.v === 'axis';
    const isHatOut = c.type === TYPE.HAT || def?.out === 'hat' || def?.v === 'hat';
    const what = isAxisOut ? `Axis ${AXIS_NAMES[c.out] ?? c.out}`
      : isHatOut ? 'D-pad'
        : n > 1 ? `Buttons ${c.out + 1} ${n > 2 ? 'to' : 'and'} ${c.out + n}`
          : n === 1 ? `Button ${c.out + 1}` : 'Custom';
    const pedalTitle = isPedal(c) ? `${PEDAL_ROLES[c.mid] || 'Pedal'} (${isPedalHx711(c) ? 'HX711 load cell' : 'Hall / pot'})` : null;
    const title = pedalTitle || (c.type === TYPE.AXIS && c.option ? 'Joystick' : (def?.n || NAMES[c.type] || `Control #${c.type}`));
    const value = h('output');
    const fill = h('i');
    const gate = isShifter(c) ? buildGateViz(c) : null;
    const el = h('li', { class: 'control' },
      h('div', { class: 'control-head' },
        h('b', { text: title }),
        h('span', { text: `${what}, on ${wireNames(wires(c, board.schema))}` }),
        value),
      isAxisOut && h('div', { class: 'axis' }, fill),
      gate && gate.box,
      h('div', { class: 'row' }, options(c)));
    return {
      el,
      update() {
        if (isAxisOut) {
          const v = (board.axes[c.out] ?? 2048) / 4095;
          fill.style.transform = `scaleX(${v})`;
          setText(value, `${Math.round(v * 100)} %`);
          return;
        }
        if (isHatOut) return setText(value, HAT[board.live.hat] ?? '');
        if (gate) {
          const active = [];
          for (let k = 0; k < n; k++) if (board.live.buttons >> BigInt(c.out + k) & 1n) active.push(k);
          const activeSet = new Set(active);
          for (const { idx, el: cel } of gate.tiles) {
            const upOn = activeSet.has(idx);
            const dnOn = (gate.pm >= SHIFT_PUSH.DOUBLE && activeSet.has(gate.g + idx))
              || (gate.pm === SHIFT_PUSH.REV && idx === gate.g - 1 && activeSet.has(gate.g));
            cel.classList.toggle('on', upOn);
            cel.classList.toggle('pd', dnOn);
          }
          for (const { offset, el: sel } of gate.seqTiles) sel.classList.toggle('on', activeSet.has(offset));
          if (gate.dot) {
            const off = readingOffset(board.controls, c.i);
            const ry = board.readings[off];
            const rx = board.readings[off + 1];
            if (ry !== undefined && rx !== undefined) {
              const cols = shifterCols(c);
              const x0 = c.src[4] * 16 + 8;
              const x1 = c.src[4 + cols - 1] * 16 + 8;
              const nx = x1 !== x0 ? Math.max(0, Math.min(1, (rx - x0) / (x1 - x0))) : 0.5;
              // Top = hi (front), Bottom = lo (rear)
              const ny = c.lo !== c.hi ? Math.max(0, Math.min(1, (ry - c.hi) / (c.lo - c.hi))) : 0.5;
              gate.dot.style.left = `${(8 + nx * 84).toFixed(1)}%`;
              gate.dot.style.top = `${(12 + ny * 76).toFixed(1)}%`;
            }
          }
          setText(value, active.length ? active.map((k) => `${gate.labels[k]} (B${c.out + k + 1})`).join(', ') : 'Neutral');
          return;
        }
        const on = [];
        for (let k = 0; k < n; k++) if (board.live.buttons >> BigInt(c.out + k) & 1n) on.push(c.out + k + 1);
        setText(value, on.join(', '));
      },
    };
  }

  function stop() {
    if (learning) send('learn 0');
    learning = null;
  }

  function begin(kind) {
    learning = { kind, learner: kind.learner() };
    choosing = false;
    if (!kind.hx711Picker) send('learn 1');
    draw();
  }

  function finish() {
    const { learner, modTarget } = learning;
    learning = null;
    send('learn 0');
    if (modTarget) {
      const updated = applyShifterModifier(modTarget.control, modTarget.which, learner.mod);
      change(modTarget.control, updated);
      toast(`${modTarget.which === 'push' ? 'Push-Down' : 'Sequential Mode'} sensor saved.`, 'good');
      draw();
      return;
    }
    try {
      const placed = place(learner.result, board.hello, board.cfg.chips, board.controls, board.schema);
      for (const c of placed) send(command(c.i, c));
      const nm = board.schema?.controls?.get(placed[0].type)?.n || NAMES[placed[0].type] || 'Control';
      toast(placed.length > 1 ? 'Joystick added.' : `${nm} added.`, 'good');
    } catch (e) {
      toast(e.message, 'bad');
    }
    draw();
  }

  let ask = null;
  let found = null;
  let doneButton = null;

  function draw() {
    const { live, hello, schema } = board;
    const hasShifter = supportsShifter(hello, schema);
    const waiting = !!(live && live.status & (STATUS.FINDING | STATUS.FAULT));
    const parts = [
      h('h2', { text: hasShifter ? 'Pedals, shifters, encoders, switches, pots and joysticks' : 'Encoders, switches, pots and joysticks' }),
      h('p', { text: 'Nothing runs until you assign it. Add only the hardware plugged into this board — pick what it is, move it, and FlatShift finds its wires.' }),
    ];
    rows = [];
    if (learning && learning.kind.hx711Picker) {
      const avail = freePins(false);
      if (avail.length < 2) {
        parts.push(h('div', { class: 'learning' },
          h('b', { text: learning.kind.name }),
          h('p', { class: 'ask', text: 'Need 2 free digital pins for DT and SCK.' }),
          h('button', { class: 'btn', text: 'Cancel', onclick: () => { learning = null; draw(); } })));
      } else {
        let dt = avail[0], sck = avail[1], role = 2; // default Brake
        const opts = avail.map((p) => [p, pinName(p)]);
        const addBtn = h('button', {
          class: 'btn primary', text: 'Add load-cell pedal',
          onclick: () => {
            if (dt === sck) return toast('DT and SCK must be two different pins.', 'bad');
            // HX711 (1) + Hydraulic curve (2 << 1 = 4) + AutoZero (16) + Medium smooth (64) = 85
            learning.learner.result = [{ type: TYPE.PEDAL, option: 85, deadzone: 2, lo: 16384, mid: role, hi: 18384, src: [128 + dt, 128 + sck] }];
            finish();
          },
        });
        parts.push(h('div', { class: 'learning' },
          h('b', { text: learning.kind.name }),
          h('p', { class: 'ask', text: learning.kind.ask }),
          h('div', { class: 'row' },
            select('DT (DOUT) pin', opts, dt, (v) => { dt = v; }),
            select('SCK pin', opts, sck, (v) => { sck = v; }),
            select('Pedal role', PEDAL_ROLES.map((t, i) => [i, t]), role, (v) => { role = v; })),
          h('p', { class: 'note', text: 'After adding, leave your foot off the pedal and click Set rest (0%), then push firmly and click Set max (100%).' }),
          h('div', { class: 'row' }, addBtn, h('button', { class: 'btn', text: 'Cancel', onclick: () => { learning = null; draw(); } }))));
      }
    } else if (learning) {
      const analogKind = ['ladder', 'stick', 'pot', 'pedal_adc', 'shifter_xy'].includes(learning.kind.id)
        || ['analog_one', 'analog_two', 'ladder', 'stick', 'pot', 'shifter_xy'].includes(learning.kind.cdef?.lr);
      ask = h('p', { class: 'ask', 'aria-live': 'polite', text: learning.learner.ask || learning.kind.ask });
      found = h('p', { class: 'note' });
      doneButton = h('button', { class: 'btn primary', text: 'Done', disabled: true, onclick: finish });
      parts.push(h('div', { class: 'learning' },
        h('b', { text: learning.kind.name }), ask, found,
        analogKind && h('p', { class: 'note', text: `This needs analog pin(s). Free ones: ${freeAnalog().join(', ') || 'none left'}.` }),
        h('div', { class: 'row' }, doneButton, h('button', { class: 'btn', text: 'Cancel', onclick: () => { stop(); draw(); } }))));
    } else if (choosing) {
      const available = kindsFor(hello, schema);
      parts.push(h('div', { class: 'kinds' }, available.map((k) => h('button', { class: 'kind', onclick: () => begin(k) }, h('b', { text: k.name }), h('span', { text: k.about })))),
        !hasShifter && h('p', { class: 'note', text: 'Want H-pattern / Sequential shifter support? Switch the header toggle to Beta and install the pre-release firmware.' }),
        h('button', { class: 'btn', text: 'Cancel', onclick: () => { choosing = false; draw(); } }));
    } else {
      rows = list().map(row);
      if (rows.length) parts.push(h('ul', { class: 'control-list' }, rows.map((r) => r.el)));
      parts.push(waiting ? h('p', { class: 'note', text: 'First let FlatShift find the shift registers, or set 74HC165 chips to None below.' })
        : h('button', { class: 'btn primary', text: 'Add a control', onclick: () => { choosing = true; draw(); } }));
      if (!hasShifter && !waiting) {
        parts.push(h('p', { class: 'note', text: `Using Stable firmware (${hello.ver}). Switch the install toggle above to Beta for H / Sequential shifter support.` }));
      }
    }
    root.replaceChildren(...parts.filter(Boolean));
  }

  return {
    refresh(visible) {
      if (visible !== shown) {
        shown = visible;
        root.hidden = !visible;
        learning = null;
        choosing = false;
        key = '';
      }
      if (!visible || learning) return;
      const next = JSON.stringify([board.controls, board.cfg, board.schema?.done, board.schema?.types, board.schema?.controls?.size ?? 0, (board.live?.status ?? 0) & (STATUS.FINDING | STATUS.FAULT)]);
      if (next === key) return;
      key = next;
      draw();
      this.live();
    },
    live() {
      if (board.live) for (const r of rows) r.update();
    },
    learn() {
      if (!learning || !board.live) return;
      const { learner, kind } = learning;
      learner.see(snapshot(board.live, board.learn, board.hello, board.controls, board.schema));
      setText(ask, learner.ask || kind.ask);
      setText(found, learner.found || '');
      doneButton.disabled = !learner.enough;
      if (learner.done) finish();
    },
  };
}
