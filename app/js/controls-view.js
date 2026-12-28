// SPDX-License-Identifier: GPL-3.0-or-later
// The list of controls, and adding one by moving it.
import {
  AXIS_NAMES, BUTTONS, KINDS, TYPE, command, freeButtons, isPin, outputs, pinOf, place, snapshot, wires,
} from './controls.js';
import { STATUS } from './board.js';
import { h, setText, toast } from './util.js';

const NAMES = {
  [TYPE.BUTTON]: 'Button', [TYPE.TOGGLE]: 'Toggle switch', [TYPE.ENCODER]: 'Encoder',
  [TYPE.SWITCH]: 'Rotary switch', [TYPE.LADDER]: 'Rotary switch', [TYPE.AXIS]: 'Pot', [TYPE.HAT]: 'D-pad',
};
const HAT = ['Up', 'Up right', 'Right', 'Down right', 'Down', 'Down left', 'Left', 'Up left', ''];

export function createControls(root, board, send) {
  let learning = null; // { kind, learner }
  let choosing = false;
  let key = '';
  let shown = false;
  let rows = [];

  const list = () => board.controls.filter(Boolean);
  const pinName = (p) => `${board.hello.prefix}${board.hello.prefix === 'D' ? '' : ' '}${p}`;
  const wireNames = (all) => {
    const inputs = all.filter((s) => !isPin(s)).map((s) => s + 1);
    const inOrder = inputs.length > 2 && inputs.every((n, i) => !i || n === inputs[i - 1] + 1);
    return [
      ...(inputs.length ? [`input${inputs.length > 1 ? 's' : ''} ${inOrder ? `${inputs[0]} to ${inputs.at(-1)}` : inputs.join(', ')}`] : []),
      ...all.filter(isPin).map((s) => pinName(pinOf(s))),
    ].join(', ');
  };
  // Analog pins nothing else is using.
  const freeAnalog = () => {
    const taken = new Set(list().flatMap(wires).filter(isPin).map(pinOf));
    if (board.cfg.chips) for (const p of [board.cfg.data, board.cfg.clk, board.cfg.load]) taken.add(p);
    return board.hello.adc.filter((p) => !taken.has(p)).map(pinName);
  };

  function change(c, patch) {
    const next = { ...c, ...patch };
    // A different option can need more buttons than there is room for here.
    if (outputs(next) > outputs(c)) {
      const at = freeButtons(outputs(next), board.cfg.chips, board.controls, next);
      if (at < 0) return toast('There are not enough free button numbers for that.', 'bad');
      next.out = at;
    }
    send(command(c.i, next));
  }

  function select(label, options, value, onchange) {
    const node = h('select', {}, options.map(([v, text]) => h('option', { value: v, selected: v === value, text })));
    node.addEventListener('change', () => onchange(Number(node.value)));
    return h('label', {}, label, node);
  }

  function options(c) {
    const flip = (text, patch) => h('button', { class: 'btn', text, onclick: () => change(c, patch) });
    const parts = [];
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
    if (c.type === TYPE.AXIS) {
      parts.push(
        select('Axis', AXIS_NAMES.map((n, i) => [i, n]), c.out, (out) => change(c, { out })),
        select('Dead zone', [...new Set([0, 2, 5, 8, 12, 20, c.deadzone])].sort((a, b) => a - b).map((n) => [n, `${n} %`]), c.deadzone, (deadzone) => change(c, { deadzone })),
        flip('Reverse', { lo: c.hi, hi: c.lo }));
    } else if (c.type !== TYPE.HAT) {
      const n = outputs(c);
      parts.push(select(n > 1 ? 'First button' : 'Button', Array.from({ length: BUTTONS + 1 - n }, (_, i) => [i, String(i + 1)]), c.out, (out) => change(c, { out })));
    }
    parts.push(h('button', { class: 'btn danger', text: 'Remove', onclick: () => send(`control ${c.i} 0`) }));
    return parts;
  }

  function row(c) {
    const n = outputs(c);
    const what = c.type === TYPE.AXIS ? `Axis ${AXIS_NAMES[c.out]}`
      : c.type === TYPE.HAT ? 'D-pad'
        : n > 1 ? `Buttons ${c.out + 1} ${n > 2 ? 'to' : 'and'} ${c.out + n}` : `Button ${c.out + 1}`;
    const value = h('output');
    const fill = h('i');
    const el = h('li', { class: 'control' },
      h('div', { class: 'control-head' },
        h('b', { text: c.type === TYPE.AXIS && c.option ? 'Joystick' : NAMES[c.type] }),
        h('span', { text: `${what}, on ${wireNames(wires(c))}` }),
        value),
      c.type === TYPE.AXIS && h('div', { class: 'axis' }, fill),
      h('div', { class: 'row' }, options(c)));
    return {
      el,
      update() {
        if (c.type === TYPE.AXIS) {
          const v = (board.axes[c.out] ?? 2048) / 4095;
          fill.style.transform = `scaleX(${v})`;
          setText(value, `${Math.round(v * 100)} %`);
          return;
        }
        if (c.type === TYPE.HAT) return setText(value, HAT[board.live.hat] ?? '');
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
    send('learn 1');
    draw();
  }

  function finish() {
    const { learner } = learning;
    learning = null;
    try {
      const placed = place(learner.result, board.hello, board.cfg.chips, board.controls);
      send('learn 0');
      for (const c of placed) send(command(c.i, c));
      toast(placed.length > 1 ? 'Joystick added.' : `${NAMES[placed[0].type]} added.`, 'good');
    } catch (e) {
      send('learn 0');
      toast(e.message, 'bad');
    }
    draw();
  }

  let ask = null;
  let found = null;
  let doneButton = null;

  function draw() {
    const { live } = board;
    const waiting = !!(live && live.status & (STATUS.FINDING | STATUS.FAULT));
    const parts = [
      h('h2', { text: 'Encoders, switches, pots and joysticks' }),
      h('p', { text: 'Buttons on the shift registers work without any setup. Add anything else here: pick what it is, move it, and FlatShift finds its wires.' }),
    ];
    rows = [];
    if (learning) {
      const analogKind = ['ladder', 'stick', 'pot'].includes(learning.kind.id);
      ask = h('p', { class: 'ask', 'aria-live': 'polite', text: learning.learner.ask || learning.kind.ask });
      found = h('p', { class: 'note' });
      doneButton = h('button', { class: 'btn primary', text: 'Done', disabled: true, onclick: finish });
      parts.push(h('div', { class: 'learning' },
        h('b', { text: learning.kind.name }), ask, found,
        analogKind && h('p', { class: 'note', text: `This needs a pin that can read analog. Free ones: ${freeAnalog().join(', ') || 'none left'}.` }),
        h('div', { class: 'row' }, doneButton, h('button', { class: 'btn', text: 'Cancel', onclick: () => { stop(); draw(); } }))));
    } else if (choosing) {
      parts.push(h('div', { class: 'kinds' }, KINDS.map((k) => h('button', { class: 'kind', onclick: () => begin(k) }, h('b', { text: k.name }), h('span', { text: k.about })))),
        h('button', { class: 'btn', text: 'Cancel', onclick: () => { choosing = false; draw(); } }));
    } else {
      rows = list().map(row);
      if (rows.length) parts.push(h('ul', { class: 'control-list' }, rows.map((r) => r.el)));
      parts.push(waiting ? h('p', { class: 'note', text: 'First let FlatShift find the shift registers, or set 74HC165 chips to None below.' })
        : h('button', { class: 'btn primary', text: 'Add a control', onclick: () => { choosing = true; draw(); } }));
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
      const next = JSON.stringify([board.controls, board.cfg, (board.live?.status ?? 0) & (STATUS.FINDING | STATUS.FAULT)]);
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
      learner.see(snapshot(board.live, board.learn, board.hello, board.controls));
      setText(ask, learner.ask || kind.ask);
      setText(found, learner.found || '');
      doneButton.disabled = !learner.enough;
      if (learner.done) finish();
    },
  };
}
