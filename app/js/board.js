// SPDX-License-Identifier: GPL-3.0-or-later
// What the board says over serial (docs/protocol.md), and what it means.

export const STATUS = { FAULT: 1, FINDING: 2, CONNECTED: 4, READY: 8, USB: 16 };

const REASONS = {
  0x208: 'the signal was lost (interference, distance or weak power)',
  0x213: 'the PC closed it (sleep, or Bluetooth turned off)',
  0x216: 'FlatShift closed it',
  0x23d: 'the pairing keys no longer match, so remove and pair again',
  0x23e: 'connecting failed',
};
export const reasonText = (code) => REASONS[code] ?? `Bluetooth code 0x${code.toString(16)}`;

const BUTTON_MASK = (1n << 60n) - 1n;
export const MIN_PROTOCOL = 2;
export const PROTOCOL = 3;
export const supportedProtocol = (helloOrProto) => {
  const proto = typeof helloOrProto === 'number' ? helloOrProto : helloOrProto?.proto;
  if (proto >= MIN_PROTOCOL && proto <= PROTOCOL) return true;
  return !!(helloOrProto && typeof helloOrProto === 'object' && helloOrProto.schema >= 1 && proto >= MIN_PROTOCOL);
};
export const supportsShifter = (hello, schema) => {
  if (Array.isArray(schema?.types)) return schema.types.includes(8) || schema.types.includes(9);
  return (hello?.proto ?? 0) >= 3;
};
export const isPrerelease = (ver) => typeof ver === 'string' && ver.includes('-');

export class Board {
  constructor() { this.reset(); }
  reset() {
    this.hello = null;
    this.cfg = null;
    this.live = null;
    this.controls = [];
    this.axes = [];
    this.readings = [];
    this.learn = null;
    this.schema = { done: false, settings: [], types: null, controls: new Map() };
    this.frames = 0;
  }
  get ready() { return !!(this.hello && this.cfg); }

  // Returns 'live', 'cfg', 'ok' or 'err' when something was understood.
  receive(line) {
    line = line.trim();
    if (line.startsWith('s ')) {
      const words = line.split(' ').slice(1);
      if (words.length !== 11 || words.some((w) => !/^[0-9a-f]+$/.test(w))) return null;
      const [status, , , , interval, sent, drops, reason, loopUs, uptime, dataPins] = words.map((x) => parseInt(x, 16));
      const [all, raw, touched] = words.slice(1, 4).map((x) => BigInt(`0x${x}`));
      this.live = {
        status, buttons: all & BUTTON_MASK, hat: Number(all >> 60n), raw, touched,
        interval, sent, drops, reason, loopUs, uptime, dataPins,
      };
      this.frames++;
      return 'live';
    }
    if (line.startsWith('a ') || line.startsWith('l ')) {
      const f = line.split(' ').slice(1).map((x) => parseInt(x, 16));
      if (f.some(Number.isNaN)) return null;
      if (line[0] === 'a') {
        this.axes = f.slice(0, 8);
        this.readings = f.slice(8);
        return 'axes';
      }
      this.learn = { low: f[0], touched: f[1], analog: f.slice(2) };
      return 'learn';
    }
    if (line[0] !== '{') return null;
    let m;
    try { m = JSON.parse(line); } catch { return null; }
    if (m.t === 'hello' && Array.isArray(m.pins)) { this.hello = m; return 'cfg'; }
    if (m.t === 'cfg') { this.cfg = m; return 'cfg'; }
    if (m.t === 'control' && m.i >= 0 && m.i < 32) {
      this.controls[m.i] = m.type ? m : null;
      return 'control';
    }
    if (m.t === 'sdef' && typeof m.k === 'string') {
      const i = this.schema.settings.findIndex((s) => s.k === m.k);
      if (i >= 0) this.schema.settings[i] = m;
      else this.schema.settings.push(m);
      return 'schema';
    }
    if (m.t === 'cdefs' && Array.isArray(m.types)) {
      this.schema.types = m.types;
      return 'schema';
    }
    if (m.t === 'cdef' && typeof m.id === 'number') {
      this.schema.controls.set(m.id, m);
      return 'schema';
    }
    if (m.t === 'schema_end') {
      this.schema.done = true;
      return 'schema';
    }
    if (m.t === 'ok') { this.message = m.c; return 'ok'; }
    if (m.t === 'err') { this.message = String(m.m); return 'err'; }
    return null;
  }
}
