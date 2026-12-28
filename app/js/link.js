// SPDX-License-Identifier: GPL-3.0-or-later
// The USB serial connection, using the browser's Web Serial API.

export class SerialLink {
  constructor(port, onLine, onClose) {
    this.port = port;
    this.onLine = onLine;
    this.onClose = onClose;
    this.closed = false;
    this.encoder = new TextEncoder();
    this.queue = Promise.resolve();
  }

  async open() {
    await this.port.open({ baudRate: 115200, bufferSize: 16384 });
    try {
      // Arduino boards only send once the PC raises DTR.
      await this.port.setSignals({ dataTerminalReady: true });
    } catch { /* not every driver supports it */ }
    this.writer = this.port.writable.getWriter();
    this.done = this.readLoop();
  }

  async readLoop() {
    const decoder = new TextDecoder();
    let buffer = '';
    let errors = 0;
    // A framing or overrun error replaces port.readable, so carry on with the
    // new stream. Unplugging leaves it empty, which ends the loop.
    while (!this.closed && this.port.readable && errors < 5) {
      try {
        this.reader = this.port.readable.getReader();
        for (;;) {
          const { value, done } = await this.reader.read();
          if (done) break;
          errors = 0;
          buffer += decoder.decode(value, { stream: true });
          const lines = buffer.split('\n');
          buffer = lines.pop();
          if (buffer.length > 4000) buffer = '';
          for (const line of lines) this.onLine(line);
        }
      } catch {
        errors++;
      } finally {
        this.reader?.releaseLock();
      }
    }
    if (!this.closed) queueMicrotask(() => this.close(true));
  }

  write(line) {
    if (this.closed || !this.writer) return;
    this.queue = this.queue.then(() => this.writer.write(this.encoder.encode(`${line}\n`))).catch(() => {});
  }

  async close(lost = false) {
    if (this.closed) return;
    this.closed = true;
    try { await this.reader?.cancel(); } catch { /* gone */ }
    try { await this.done; } catch { /* gone */ }
    try { await Promise.race([this.queue, new Promise((r) => setTimeout(r, 200))]); } catch { /* gone */ }
    try { this.writer?.releaseLock(); } catch { /* gone */ }
    try { await this.port.close(); } catch { /* gone */ }
    this.onClose(lost);
  }
}
