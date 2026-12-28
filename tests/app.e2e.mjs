// SPDX-License-Identifier: GPL-3.0-or-later
// The real web app driving the real firmware. The firmware runs as a process
// (tests/native/sim_device.cpp) and a stand-in for Web Serial joins the two.
//
//   sh tests/e2e.sh          (needs g++, Node and Playwright)
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { extname, join, normalize } from 'node:path';
import { fileURLToPath } from 'node:url';

import { segments } from '../app/js/installer.js';

const { chromium } = createRequire(import.meta.url)('playwright');
const root = fileURLToPath(new URL('..', import.meta.url));
const TYPES = {
  '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml',
  '.json': 'application/json', '.png': 'image/png', '.woff2': 'font/woff2', '.webmanifest': 'application/manifest+json',
};

const server = createServer(async (req, res) => {
  const path = normalize(decodeURIComponent(new URL(req.url, 'http://x').pathname)).replace(/^\/+/, '') || 'index.html';
  try {
    const body = path === 'firmware/manifest.json' ? '{"files":[]}' : await readFile(join(root, 'app', path));
    res.writeHead(200, { 'content-type': TYPES[extname(path)] || 'application/octet-stream' });
    res.end(body);
  } catch {
    res.writeHead(404).end();
  }
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));

const board = spawn(join(root, 'tests/build/sim_device'), { stdio: ['pipe', 'pipe', 'inherit'] });
const tell = (line) => board.stdin.write(`${line}\n`);

function fakeSerial() {
  const listeners = {};
  let controller = null;
  const port = {
    readable: null,
    writable: null,
    async open() {
      port.readable = new ReadableStream({ start(c) { controller = c; } });
      port.writable = new WritableStream({ write: (chunk) => window.__tx(new TextDecoder().decode(chunk)) });
    },
    async setSignals() {},
    async close() { controller = null; port.readable = null; port.writable = null; },
  };
  window.__push = (text) => {
    try { controller?.enqueue(new TextEncoder().encode(text)); } catch { /* closed */ }
  };
  window.__unplug = () => {
    const c = controller;
    controller = null;
    port.readable = null;
    c.error(new Error('device lost'));
  };
  window.__replug = () => listeners.connect({ target: port });
  Object.defineProperty(navigator, 'serial', {
    configurable: true,
    value: {
      requestPort: async () => port,
      getPorts: async () => [],
      addEventListener: (type, fn) => { listeners[type] = fn; },
    },
  });
}

const browser = await chromium.launch();
const context = await browser.newContext({ viewport: { width: 1280, height: 900 }, serviceWorkers: 'block' });
const page = await context.newPage();
const problems = [];
page.on('pageerror', (e) => problems.push(e.message));
page.on('console', (m) => { if (m.type() === 'error') problems.push(m.text()); });
await page.exposeFunction('__tx', (text) => { board.stdin.write(text); });
await page.addInitScript(fakeSerial);
await page.goto(`http://127.0.0.1:${server.address().port}/`);

let delivery = Promise.resolve();
board.stdout.on('data', (chunk) => {
  const text = chunk.toString();
  delivery = delivery.then(() => page.evaluate((t) => window.__push(t), text)).catch(() => {});
});

const wait = (ms) => page.waitForTimeout(ms);
const until = async (what, probe, ms = 6000) => {
  const end = Date.now() + ms;
  let last;
  while (Date.now() < end) {
    last = await probe();
    if (last === true) return;
    await wait(60);
  }
  assert.fail(`timed out waiting for ${what} (last: ${last})`);
};
const headline = () => page.locator('#headline').textContent();
const lit = () => page.locator('.lamp.on').allTextContents();
const button = (name) => page.getByRole('button', { name, exact: true });
const step = (name) => console.log(`- ${name}`);
const says = (text) => until(`"${text}"`, async () => (await headline()) === text || headline());
const lights = (...want) => until(`lamps ${want}`, async () => {
  const got = await lit();
  return got.join() === want.join() || got;
});

try {
  step('an update leaves the settings area of the flash alone');
  const image = new Uint8Array(4 * 1024 * 1024).fill(0xff);
  image.fill(1, 0, 0x8c00);
  image.fill(2, 0x9000, 0xe000);
  image.fill(3, 0xe000, 0x54321);
  const parts = segments(image);
  assert.deepEqual(parts.map((p) => [p.address, p.data.length]), [[0, 0x9000], [0xe000, 0x55000 - 0xe000]]);
  assert.ok(parts.every((p) => !p.data.includes(2)));
  assert.throws(() => segments(new Uint8Array(1000)), /incomplete/);

  step('connects and asks for a button');
  await page.locator('#connect').click();
  await says('Hold any button on the wheel');

  step('finds the wiring from one press');
  tell('!press 20');
  await says('Wired and ready');
  await lights(6);
  assert.match(await page.locator('#facts').textContent(), /MISO on GPIO 3, SCK on GPIO 10, CS on GPIO 1/);
  assert.equal(await page.locator('.lamp').count(), 24);

  step('shows many buttons at once');
  tell('!press 800421');
  await lights(1, 6, 11, 24);
  tell('!press ffffff');
  await until('all lamps', async () => (await lit()).length === 24);
  tell('!press 0');
  await lights();

  step('changes settings');
  await page.getByLabel('Ignore contact bounce for').selectOption('12');
  await until('the save', async () => (await page.locator('#toasts').textContent()).includes('Saved.'));
  await page.getByLabel('74HC165 chips').selectOption('2');
  await until('16 lamps', async () => (await page.locator('.lamp').count()) === 16);
  await page.getByLabel('74HC165 chips').selectOption('3');
  await until('24 lamps', async () => (await page.locator('.lamp').count()) === 24);

  step('finds the pins again after wrong ones are set');
  await page.getByLabel('MISO').selectOption('6');
  await button('Use these pins').click();
  await says('The button board stopped answering');
  await button('Find them for me').click();
  await says('Hold any button on the wheel');
  await wait(600);
  tell('!press 1');
  await says('Wired and ready');
  tell('!press 0');

  step('reports a loose wire');
  tell('!wire 0');
  await says('The button board stopped answering');
  tell('!wire 1');
  await says('Wired and ready');

  const add = async (kind) => {
    await button('Add a control').click();
    await page.locator('.kind', { hasText: kind }).first().click();
    await wait(250);
  };
  const row = (text) => page.locator('.control', { hasText: text });
  const shows = (text, want) => until(`${text} to show "${want}"`, async () => {
    const got = await row(text).locator('output').first().textContent();
    return (want instanceof RegExp ? want.test(got) : got === want) || got;
  });

  step('adds an encoder on two spare pins by turning it');
  await add('Rotary encoder');
  const quarter = [[1, 0], [1, 1], [0, 1], [0, 0]];
  const click = async (way = 1) => {
    for (const [a, b] of quarter) {
      tell(`!ground ${way > 0 ? 20 : 21} ${a}`);
      tell(`!ground ${way > 0 ? 21 : 20} ${b}`);
      await wait(8);
    }
    await wait(150);
  };
  for (let n = 0; n < 8 && !(await row('Encoder').count()); n++) await click();
  await until('the encoder', async () => (await row('Encoder').count()) === 1);
  assert.match(await row('Encoder').textContent(), /Buttons 25 and 26, on GPIO (20, GPIO 21|21, GPIO 20)/);
  await wait(300);
  await page.evaluate(() => {
    window.taps = {};
    new MutationObserver((list) => {
      for (const m of list) if (m.target.matches('.lamp.on') && !/ on/.test(m.oldValue)) window.taps[m.target.textContent] = (window.taps[m.target.textContent] || 0) + 1;
    }).observe(document.querySelector('#lamps'), { subtree: true, attributeFilter: ['class'], attributeOldValue: true });
  });
  for (let n = 0; n < 3; n++) await click();
  await wait(200);
  const taps = await page.evaluate(() => window.taps);
  assert.deepEqual(Object.values(taps), [3]);
  await button('Swap direction').click();
  await wait(300);
  await click();
  await wait(200);
  assert.equal(Object.keys(await page.evaluate(() => window.taps)).length, 2);

  step('adds a 6 position switch by turning it');
  tell('!press 10');
  await wait(100);
  await add('one wire per position');
  for (const bit of [5, 6, 7, 8, 9]) {
    tell('!press 0');
    await wait(5);
    tell(`!press ${(1 << bit).toString(16)}`);
    await wait(120);
  }
  await until('six positions', async () => (await page.locator('.learning').textContent()).includes('6 positions'));
  await button('Done').click();
  await shows('Rotary switch', '10');
  assert.match(await row('Rotary switch').textContent(), /Buttons 5 to 10, on inputs 5 to 10/);
  tell('!press 40');
  await shows('Rotary switch', '7');
  await row('Rotary switch').getByLabel('Turning it').selectOption('1');
  await until('two buttons', async () => /Buttons 5 and 6/.test(await row('Rotary switch').textContent()));

  step('adds a joystick by moving it');
  tell('!pot 0 2000');
  tell('!pot 2 2100');
  await wait(100);
  await add('Joystick');
  for (const pin of [0, 2]) {
    for (const v of [1000, 60, 1000, 2050, 3000, 4000, 3000, 2050]) {
      tell(`!pot ${pin} ${v}`);
      await wait(60);
    }
    await wait(500);
  }
  await until('both axes', async () => (await row('Joystick').count()) === 2);
  await shows('Axis X, on GPIO 0', '50 %');
  tell('!pot 0 4000');
  await shows('Axis X, on GPIO 0', '100 %');
  tell('!pot 2 60');
  await shows('Axis Y, on GPIO 2', '0 %');
  await row('Axis Y').getByRole('button', { name: 'Reverse' }).click();
  await shows('Axis Y, on GPIO 2', '100 %');

  step('cancels and removes');
  await add('Toggle switch');
  await button('Cancel').click();
  await button('Add a control').waitFor();
  await row('Encoder').getByRole('button', { name: 'Remove' }).click();
  await until('it to go', async () => (await row('Encoder').count()) === 0);
  tell('!press 0');

  step('survives a pulled cable');
  await page.evaluate(() => window.__unplug());
  await says('Every button, the moment you press it');
  await page.evaluate(() => window.__replug());
  await says('Wired and ready');
  await until('the controls to come back', async () => (await page.locator('.control').count()) === 3);

  step('explains the Bluetooth states');
  const { hello, cfg } = await page.evaluate(async () => {
    const { Board } = await import('./js/board.js');
    const b = new Board();
    b.receive('{"t":"hello","pins":[1,2,3],"ble":1,"boot":"brownout","prefix":"GPIO"}');
    b.receive('s c 8000000000000001 1 0 6 2a 3 208 5a 10 1');
    const { reasonText } = await import('./js/board.js');
    return { hello: b.live, cfg: reasonText(b.live.reason) };
  });
  assert.equal(hello.interval * 1.25, 7.5);
  assert.match(cfg, /signal was lost/);

  step('loads the ESP32 installer');
  assert.deepEqual(await page.evaluate(async () => {
    const m = await import('./vendor/esptool.js');
    return [typeof m.ESPLoader, typeof m.Transport];
  }), ['function', 'function']);

  assert.deepEqual(problems, []);
  console.log('end to end: all passed');
} finally {
  await browser.close();
  board.kill();
  server.close();
}
