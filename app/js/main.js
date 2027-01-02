// SPDX-License-Identifier: GPL-3.0-or-later
import { Board, STATUS, isPrerelease, reasonText, supportedProtocol } from './board.js';
import { usedButtons } from './controls.js';
import { createControls } from './controls-view.js';
import { install, normalizeManifest } from './installer.js';
import { SerialLink } from './link.js';
import { h, setText, toast } from './util.js';

const $ = (id) => document.getElementById(id);
const board = new Board();
let link = null;
let mode = 'off'; // off | connecting | on | installing
let auto = true;
let lastFrames = 0;
let worstUs = 0;
let lastStatus = -1;
let manifest = { default: 'stable', channels: {} };
let channel = (() => { try { return localStorage.getItem('flatshift.channel') === 'beta' ? 'beta' : 'stable'; } catch { return 'stable'; } })();
let installFfb = (() => { try { return localStorage.getItem('flatshift.ffb') === '1'; } catch { return false; } })();

// ---- lamps ----------------------------------------------------------------

let lamps = new Map(); // button number (from 0) -> element
let lampKey = '';
let seen = 0n;
function drawLamps() {
  const chips = board.cfg?.chips ?? 3;
  const numbers = [...usedButtons(chips, board.controls, board.schema)].sort((a, b) => a - b);
  const key = numbers.join();
  if (key === lampKey) return;
  lampKey = key;
  seen = 0n;
  lamps = new Map(numbers.map((n) => {
    const el = h('div', { class: 'lamp' }, h('span', { text: String(n + 1) }));
    el.style.setProperty('--b', `var(--band-${(n >> 3) % 4})`);
    return [n, el];
  }));
  $('lamps').style.setProperty('--cols', Math.max(8, Math.min(15, Math.ceil(numbers.length / Math.ceil(numbers.length / 15)))));
  $('lamps').replaceChildren(...lamps.values());
}
function light(buttons) {
  seen |= buttons;
  for (const [n, el] of lamps) {
    el.classList.toggle('on', !!(buttons >> BigInt(n) & 1n));
    el.classList.toggle('seen', !!(seen >> BigInt(n) & 1n));
  }
}

// ---- what is going on, in words -------------------------------------------

const pin = (n) => `${board.hello.prefix}${board.hello.prefix === 'D' ? '' : ' '}${n}`;
const wiring = () => `MISO on ${pin(board.cfg.data)}, SCK on ${pin(board.cfg.clk)}, CS on ${pin(board.cfg.load)}`;

function say(headline, detail) {
  setText($('headline'), headline);
  setText($('detail'), detail);
}

function pad() {
  return [...(navigator.getGamepads?.() ?? [])].find((g) => g && /flatshift/i.test(g.id));
}

function describe() {
  if (mode === 'installing') return;
  if (mode === 'connecting') return say('Connecting', 'Asking the board who it is.');
  if (mode === 'off') {
    if (pad()) return say('Your PC sees the wheel', 'These lamps show exactly what your games receive. Press buttons to test them.');
    if (!('serial' in navigator)) {
      return say('Open this page in Chrome or Edge', 'Installing and setting up need a browser on a computer that can use USB serial ports.');
    }
    return say('Every button, the moment you press it', 'Plug the wheel in with a USB data cable. New board: press Install firmware. Already installed: press Connect.');
  }
  const { live, hello } = board;
  if (!supportedProtocol(hello)) return say('This wheel has different firmware', 'Press Install firmware to bring it up to date. Then remove FlatShift from your PC’s Bluetooth list and pair it again.');
  if (!live) return;
  if (live.status & STATUS.FINDING) {
    if (!live.dataPins) return say('No shift registers found yet', 'Check that the button board has power and that MISO is connected. This keeps looking by itself. If you have none, set 74HC165 chips to None below.');
    return say('Hold any button on the wheel', 'One second is enough. That tells FlatShift which pins your button board is wired to.');
  }
  if (live.status & STATUS.FAULT) {
    return say('The button board stopped answering', 'Check the MISO wire and its power. All buttons are released until it is back.');
  }
  if (live.status & STATUS.USB) return say('Wired and ready', 'Your PC sees a controller called FlatShift. Press buttons to test them.');
  if (live.status & STATUS.READY) return say('Paired and ready', 'You can unplug the cable. The wheel keeps working over Bluetooth while it has power.');
  if (live.status & STATUS.CONNECTED) return say('Pairing', 'Your PC is connected but has not finished pairing yet.');
  if (hello.ble) return say('Ready to pair', 'On your PC open Settings, Bluetooth & devices, Add device, Bluetooth, and pick FlatShift.');
  return say('Waiting for USB', 'The buttons work, but no PC has started the USB controller yet.');
}

function fact(name, value, bad) {
  return [h('dt', { text: name }), h('dd', { class: bad ? 'bad' : '', text: value })];
}

function facts() {
  const { live, hello, cfg } = board;
  $('facts').hidden = !(mode === 'on' && live);
  if (mode !== 'on' || !live) return;
  const chTag = isPrerelease(hello.ver) ? 'Beta pre-release' : 'Stable';
  const rows = [
    ...fact('Board', `${hello.board}, firmware ${hello.ver} (${chTag}, protocol ${hello.proto}${hello.ffb ? ', Force Feedback' : ''})`),
    ...fact('Shift registers', !cfg.chips ? 'None' : cfg.known ? wiring() : 'Not found yet'),
  ];
  if (hello.ffb) {
    rows.push(...fact('Force Feedback', 'Active Dual-775 8:1 engine (AS5600 I²C0/I²C1 + BTS7960 20 kHz, SimHub serial ready)'));
  }
  if (hello.ble && !(live.status & STATUS.USB)) {
    const ms = live.interval * 1.25;
    rows.push(...fact('Bluetooth', live.interval
      ? `Sends every ${ms} ms${ms > 11.25 ? ', slower than it could be. Asking your PC for 7.5 ms' : ''}`
      : 'Not connected'));
    rows.push(...fact('Dropouts since power-on', live.drops ? `${live.drops}. Last time ${reasonText(live.reason)}` : 'None', live.drops > 0));
  }
  rows.push(...fact('Slowest scan', `${(worstUs / 1000).toFixed(2)} ms`));
  if (hello.boot !== 'normal') {
    rows.push(...fact('Last restart', hello.boot === 'brownout'
      ? 'Power dipped too low. Use a stronger supply or battery, and put a 100 µF capacitor across the board’s 5V and GND'
      : `The firmware restarted itself after a ${hello.boot}. Please report it on GitHub`, true));
  }
  // Rebuild only on change, so text can be selected and copied.
  const key = rows.map((r) => r.textContent).join('|');
  if (key !== facts.key) $('facts').replaceChildren(...rows);
  facts.key = key;
}

// ---- settings -------------------------------------------------------------

function select(label, options, value, change) {
  const node = h('select', {}, options.map(([v, text]) => h('option', { value: v, selected: v === value, text })));
  node.addEventListener('change', () => change(Number(node.value)));
  return h('label', {}, label, node);
}

function settingWidget(sdef, cfg) {
  const cur = cfg[sdef.k] ?? 0;
  if (Array.isArray(sdef.v)) {
    const vals = [...new Set([...sdef.v, cur])].sort((a, b) => a - b);
    const labelFor = (n) => {
      if (sdef.m && sdef.m[String(n)] !== undefined) return sdef.m[String(n)];
      if (sdef.u === 'inputs') return `${n} (${n * 8} inputs)`;
      return `${n}${sdef.u || ''}`;
    };
    return select(sdef.l || sdef.k, vals.map((n) => [n, labelFor(n)]), cur, (v) => send(`set ${sdef.k} ${v}`));
  }
  if (sdef.b) {
    return select(sdef.l || sdef.k, [[0, 'Off'], [1, 'On']], cur ? 1 : 0, (v) => send(`set ${sdef.k} ${v}`));
  }
  if (Array.isArray(sdef.r) && sdef.r.length >= 2) {
    const [min, max, step = 1] = sdef.r;
    const u = sdef.u || '';
    const readout = h('span', { class: 'range-val', text: `${cur}${u}` });
    const inp = h('input', { type: 'range', min, max, step, value: cur });
    inp.addEventListener('input', () => setText(readout, `${inp.value}${u}`));
    inp.addEventListener('change', () => send(`set ${sdef.k} ${inp.value}`));
    return h('label', { class: 'range-label' }, h('span', {}, sdef.l || sdef.k, ' ', readout), inp);
  }
  return null;
}

function settings() {
  $('settings').hidden = !usable();
  if ($('settings').hidden) return;
  const { cfg, hello, schema } = board;
  const pins = { ...cfg };
  const choices = hello.pins.map((p) => [p, pin(p)]);
  const apply = h('button', { class: 'btn', text: 'Use these pins', disabled: true });
  const pinSelect = (label, key) => select(label, choices, cfg[key], (v) => {
    pins[key] = v;
    apply.disabled = new Set([pins.data, pins.clk, pins.load]).size < 3;
  });
  apply.addEventListener('click', () => send(`set pins ${pins.data} ${pins.clk} ${pins.load}`));
  const twice = (text, sure, action) => {
    const b = h('button', { class: 'btn danger', text });
    let armed = false;
    b.addEventListener('click', () => {
      if (armed) action();
      armed = !armed;
      b.textContent = armed ? sure : text;
      setTimeout(() => { armed = false; b.textContent = text; }, 4000);
    });
    return b;
  };
  // Firmware-driven settings when `schema` is reported; seamless built-in fallback for older v0.10 firmware.
  const defs = schema.settings.length ? schema.settings : [
    { k: 'chips', l: '74HC165 chips', v: [0, 1, 2, 3, 4, 5, 6, 7, 8], m: { 0: 'None' }, u: 'inputs' },
    { k: 'debounce', l: 'Ignore contact bounce for', u: ' ms', v: [2, 3, 5, 8, 12, 20, 30] },
    { k: 'tap', l: 'Encoder and switch taps last', u: ' ms', v: [10, 15, 20, 30, 50, 80] },
    ...(hello.ble ? [{ k: 'power', l: 'Bluetooth strength', u: ' dBm', v: [-6, 0, 3, 6, 9] }] : []),
  ];
  $('settings').replaceChildren(...[
    h('h2', { text: 'Settings' }),
    h('p', { text: 'Changes are saved on the board straight away.' }),
    cfg.chips > 0 && h('div', { class: 'group row' },
      pinSelect('MISO', 'data'), pinSelect('SCK', 'clk'), pinSelect('CS', 'load'), apply,
      !!hello.canfind && h('button', { class: 'btn', text: 'Find them for me', onclick: () => send('find') })),
    h('div', { class: 'group row' }, ...defs.map((d) => settingWidget(d, cfg)).filter(Boolean)),
    !!hello.ffb && h('div', { class: 'group row' },
      h('button', { class: 'btn primary', text: 'Zero FFB neutral', onclick: () => send('ffb zero') }),
      h('button', { class: 'btn', text: 'Test FFB thonk', onclick: () => send('ffb test') })),
    h('p', { class: 'note', text: hello.ffb
      ? 'Center the shifter in Neutral and click Zero FFB neutral once after installing the AS5600 magnets. Keep Thermal Stall Cap at 35–40% for PLA builds.'
      : 'Raise the bounce time only if one press sometimes counts twice. It never delays a press. Raise the tap time if a game misses fast clicks.' }),
    h('div', { class: 'group row' },
      !!hello.ble && twice('Forget paired PCs', 'Press again to forget them', () => send('forget')),
      twice('Factory reset', 'Press again to reset', () => send('defaults'))),
  ].filter(Boolean));
}

// ---- connection -----------------------------------------------------------

const send = (line) => link?.write(line);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const usable = () => mode === 'on' && board.ready && supportedProtocol(board.hello);
const controls = createControls($('controls'), board, (line) => send(line));

function activeChannelInfo() {
  const ch = manifest.channels[channel] ?? manifest.channels[manifest.default] ?? Object.values(manifest.channels)[0];
  return ch ?? { version: '', path: 'firmware', files: [] };
}

function updateChannelUI() {
  const sw = $('channel-switch');
  const stBtn = $('ch-stable');
  const btBtn = $('ch-beta');
  const ffbWrap = $('ffb-wrap');
  const ffbBox = $('ffb-toggle');
  const hasStable = !!manifest.channels.stable;
  const hasBeta = !!manifest.channels.beta;
  const anyFfb = Object.values(manifest.channels).some((c) => c.files?.includes('flatshift-esp32s3-ffb.bin'));
  if (sw) sw.hidden = !(hasStable && hasBeta);
  if (hasStable && !hasBeta) channel = 'stable';
  else if (hasBeta && !hasStable) channel = 'beta';
  const curHasFfb = !!manifest.channels[channel]?.files?.includes('flatshift-esp32s3-ffb.bin');
  if (!anyFfb) installFfb = false;
  else if (installFfb && !curHasFfb) {
    if (manifest.channels.beta?.files?.includes('flatshift-esp32s3-ffb.bin')) channel = 'beta';
    else installFfb = false;
  }
  if (ffbWrap) {
    ffbWrap.hidden = !anyFfb;
    ffbWrap.classList.toggle('active', installFfb);
  }
  if (ffbBox) {
    ffbBox.checked = installFfb;
    ffbBox.disabled = mode === 'connecting' || mode === 'installing';
  }
  const stVer = manifest.channels.stable?.version;
  const btVer = manifest.channels.beta?.version;
  if (stBtn) {
    setText(stBtn, stVer ? `Stable ${stVer}` : 'Stable');
    stBtn.classList.toggle('active', channel === 'stable');
    stBtn.setAttribute('aria-pressed', String(channel === 'stable'));
    stBtn.disabled = mode === 'connecting' || mode === 'installing' || (!hasStable && hasBeta);
  }
  if (btBtn) {
    setText(btBtn, btVer ? `Beta ${btVer}` : 'Beta');
    btBtn.classList.toggle('active', channel === 'beta');
    btBtn.classList.toggle('beta', channel === 'beta');
    btBtn.setAttribute('aria-pressed', String(channel === 'beta'));
    btBtn.disabled = mode === 'connecting' || mode === 'installing' || (!hasBeta && hasStable);
  }
  const info = activeChannelInfo();
  const label = channel === 'beta' ? `Beta${info.version ? ` (${info.version})` : ''}` : `Stable${info.version ? ` (${info.version})` : ''}`;
  const ffbNote = installFfb ? ' with Active Force Feedback (ESP32-S3)' : '';
  const note = $('channel-note');
  if (note) {
    const relUrl = info.url || 'https://github.com/GameRiot6408/FlatShift/releases';
    note.replaceChildren(
      `Downloads and the Install button currently target ${label}${ffbNote} (`,
      h('a', { href: relUrl, text: 'release notes' }),
      ').',
      h('br'),
      'Connecting auto-detects whichever firmware is already on your board.',
    );
  }
  for (const a of document.querySelectorAll('a[data-file]')) {
    a.href = info.files.includes(a.dataset.file)
      ? `${info.path}/${a.dataset.file}`
      : (info.url || 'https://github.com/GameRiot6408/FlatShift/releases');
  }
}

for (const btn of [$('ch-stable'), $('ch-beta')].filter(Boolean)) {
  btn.addEventListener('click', () => {
    channel = btn.dataset.channel;
    if (installFfb && !manifest.channels[channel]?.files?.includes('flatshift-esp32s3-ffb.bin')) {
      installFfb = false;
      try { localStorage.setItem('flatshift.ffb', '0'); } catch { /* private mode */ }
    }
    try { localStorage.setItem('flatshift.channel', channel); } catch { /* private mode */ }
    updateChannelUI();
  });
}

if ($('ffb-toggle')) {
  $('ffb-toggle').addEventListener('change', (e) => {
    installFfb = !!e.target.checked;
    if (installFfb && !manifest.channels[channel]?.files?.includes('flatshift-esp32s3-ffb.bin')
        && manifest.channels.beta?.files?.includes('flatshift-esp32s3-ffb.bin')) {
      channel = 'beta';
      try { localStorage.setItem('flatshift.channel', 'beta'); } catch { /* private mode */ }
      toast('Switched to Beta (Active Force Feedback is in Beta).');
    }
    try { localStorage.setItem('flatshift.ffb', installFfb ? '1' : '0'); } catch { /* private mode */ }
    updateChannelUI();
  });
}

function refresh() {
  setText($('connect'), mode === 'on' ? 'Disconnect' : 'Connect');
  $('connect').disabled = mode === 'connecting' || mode === 'installing';
  $('install').disabled = mode === 'connecting' || mode === 'installing';
  updateChannelUI();
  drawLamps();
  if (mode !== 'on') light(0n);
  describe();
  facts();
  settings();
  controls.refresh(usable());
}

function receive(line) {
  const what = board.receive(line);
  if (what === 'live') {
    light(board.live.buttons);
    controls.live();
    worstUs = Math.max(worstUs, board.live.loopUs);
    describe();
    if (board.live.status !== lastStatus) {
      lastStatus = board.live.status;
      facts();
      controls.refresh(usable());
    }
  } else if (what === 'axes') controls.live();
  else if (what === 'learn') controls.learn();
  else if (what === 'control' && mode === 'on') {
    drawLamps();
    controls.refresh(usable());
  } else if (what === 'cfg' && mode === 'on') {
    drawLamps();
    settings();
    facts();
    controls.refresh(usable());
  } else if (what === 'schema' && mode === 'on' && board.schema.done) {
    drawLamps();
    settings();
    controls.refresh(usable());
  } else if (what === 'err') toast(`The board said: ${board.message}`, 'bad');
  else if (what === 'ok' && !['learn', 'control'].includes(board.message)) toast({ set: 'Saved.', ffb: 'Force Feedback updated.', find: 'Looking for the pins.', forget: 'Paired PCs forgotten. Remove FlatShift from your PC too, then pair again.', defaults: 'Back to factory settings.' }[board.message] ?? 'Done.', 'good');
}

async function open(port, quiet = false) {
  if (mode !== 'off') return;
  mode = 'connecting';
  board.reset();
  refresh();
  const mine = new SerialLink(port, receive, (lost) => {
    if (link !== mine) return;
    link = null;
    mode = 'off';
    board.reset();
    if (lost) toast('Cable unplugged.');
    refresh();
  });
  try {
    await mine.open();
    link = mine;
    for (let n = 0; n < 8 && !board.ready && !mine.closed; n++) {
      send('?');
      await sleep(400);
    }
    if (!board.ready) throw new Error();
    if (board.hello.schema >= 1) {
      send('schema');
      for (let n = 0; n < 8 && !board.schema.done && !mine.closed; n++) await sleep(50);
    }
    send('stream 50');
    mode = 'on';
  } catch {
    if (link === mine) {
      await mine.close();
      link = null;
    }
    mode = 'off';
    if (!quiet) toast('No answer on that port. Is FlatShift installed, and is the Arduino Serial Monitor closed?', 'bad');
  }
  refresh();
}

async function pick() {
  if (!('serial' in navigator)) {
    toast('Use Chrome or Edge on a computer.', 'bad');
    return null;
  }
  try {
    return await navigator.serial.requestPort();
  } catch {
    return null; // the picker was closed
  }
}

$('connect').addEventListener('click', async () => {
  if (mode === 'on') {
    auto = false;
    return link.close();
  }
  const port = await pick();
  if (!port) return;
  auto = true;
  await open(port);
});

$('install').addEventListener('click', async () => {
  // Already connected: install on that board without asking again.
  let port = link?.port;
  if (link) await link.close();
  port ??= await pick();
  if (!port) return;
  mode = 'installing';
  refresh();
  $('progress').hidden = false;
  let ok = false;
  try {
    const info = activeChannelInfo();
    const chLabel = (channel === 'beta' ? `Beta${info.version ? ` ${info.version}` : ''}` : `Stable${info.version ? ` ${info.version}` : ''}`) + (installFfb ? ' FFB' : '');
    const chip = await install(port, (text, done) => {
      say(done ? `${text}: ${Math.round(done * 100)} %` : text, 'Keep the cable plugged in.');
      $('progress').firstElementChild.style.transform = `scaleX(${done})`;
    }, { basePath: info.path, label: chLabel, ffb: installFfb });
    toast(`Installed ${chLabel} on the ${chip}.`, 'good');
    ok = true;
  } catch (e) {
    toast(e.message || 'Installing failed. Try again.', 'bad');
  }
  $('progress').hidden = true;
  mode = 'off';
  auto = true;
  refresh();
  if (!ok) return;
  // The board restarts, and may come back as a new port.
  for (let n = 0; n < 4 && mode === 'off'; n++) {
    await sleep(1500);
    await open(port, true);
  }
  if (mode === 'off') toast('Installed. Unplug the board, plug it back in and press Connect.');
});

if ('serial' in navigator) {
  navigator.serial.addEventListener('connect', (e) => {
    if (mode === 'off' && auto) setTimeout(() => mode === 'off' && auto && open(e.target, true), 900);
  });
  navigator.serial.getPorts().then(async (ports) => {
    for (const p of ports) if (mode === 'off') await open(p, true);
  });
}

setInterval(() => {
  if (mode !== 'on') return;
  send('ping');
  if (board.frames === lastFrames) send('stream 50');
  lastFrames = board.frames;
  facts();
  worstUs = 0;
}, 1000);

// Without a cable, show what the PC receives from the wheel.
function frame() {
  if (mode === 'off') {
    const g = pad();
    if (g) light(g.buttons.reduce((v, b, i) => (b.pressed ? v | (1n << BigInt(i)) : v), 0n));
    describe();
  }
  requestAnimationFrame(frame);
}

fetch('firmware/manifest.json').then((r) => (r.ok ? r.json() : { files: [] })).catch(() => ({ files: [] })).then((raw) => {
  manifest = normalizeManifest(raw);
  updateChannelUI();
});

refresh();
frame();
