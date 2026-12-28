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

export class Board {
  constructor() { this.reset(); }
  reset() {
    this.hello = null;
    this.cfg = null;
    this.live = null;
    this.frames = 0;
  }
  get ready() { return !!(this.hello && this.cfg); }

  // Returns 'live', 'cfg', 'ok' or 'err' when something was understood.
  receive(line) {
    line = line.trim();
    if (line.startsWith('s ')) {
      const f = line.split(' ').slice(1).map((x) => parseInt(x, 16));
      if (f.length !== 10 || f.some(Number.isNaN)) return null;
      const [status, buttons, raw, interval, sent, drops, reason, loopUs, uptime, dataPins] = f;
      this.live = { status, buttons, raw, interval, sent, drops, reason, loopUs, uptime, dataPins };
      this.frames++;
      return 'live';
    }
    if (line[0] !== '{') return null;
    let m;
    try { m = JSON.parse(line); } catch { return null; }
    if (m.t === 'hello' && Array.isArray(m.pins)) { this.hello = m; return 'cfg'; }
    if (m.t === 'cfg') { this.cfg = m; return 'cfg'; }
    if (m.t === 'ok') { this.message = m.c; return 'ok'; }
    if (m.t === 'err') { this.message = String(m.m); return 'err'; }
    return null;
  }
}
