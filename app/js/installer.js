// SPDX-License-Identifier: GPL-3.0-or-later
// Writes the firmware to an ESP32 over USB, using Espressif's esptool-js.

const FILES = {
  'ESP32-C3': 'flatshift-esp32c3.bin',
  'ESP32-C6': 'flatshift-esp32c6.bin',
  'ESP32-S3': 'flatshift-esp32s3.bin',
  'ESP32-S2': 'flatshift-esp32s2.bin',
  ESP32: 'flatshift-esp32.bin',
};
const FFB_FILES = {
  'ESP32-S3': 'flatshift-esp32s3-ffb.bin',
};
export const fileFor = (chip, ffb = false) => (ffb ? FFB_FILES[chip] : FILES[chip]);

// The image starts at address 0 and is padded with 0xFF. Leave out the padding
// and the settings area, so an update keeps the pins and the Bluetooth pairing.
export function segments(image) {
  const SETTINGS = 0x9000;
  const REST = 0xe000;
  let end = image.length;
  while (end > REST && image[end - 1] === 0xff) end--;
  if (end <= 0x10000) throw new Error('The firmware file is incomplete.');
  end = Math.min(image.length, Math.ceil(end / 4096) * 4096);
  return [
    { address: 0, data: image.subarray(0, SETTINGS) },
    { address: REST, data: image.subarray(REST, end) },
  ];
}

export function normalizeManifest(raw) {
  if (raw?.channels) {
    const ch = {};
    for (const k of ['stable', 'beta']) {
      if (raw.channels[k]?.files?.length) ch[k] = raw.channels[k];
    }
    const def = ch[raw.default] ? raw.default : ch.stable ? 'stable' : ch.beta ? 'beta' : 'stable';
    return { default: def, channels: ch };
  }
  const files = Array.isArray(raw?.files) ? raw.files : [];
  return {
    default: 'stable',
    channels: files.length ? { stable: { version: '', path: 'firmware', files } } : {},
  };
}

export async function install(port, say, opts = {}) {
  const { ESPLoader, Transport } = await import('../vendor/esptool.js');
  const transport = new Transport(port, false);
  const basePath = opts.basePath || 'firmware';
  const label = opts.label ? ` ${opts.label}` : '';
  try {
    say('Looking at your board', 0);
    const loader = new ESPLoader({ transport, baudrate: 460800, terminal: { clean() {}, writeLine() {}, write() {} } });
    try {
      await loader.main();
    } catch {
      throw new Error('No ESP32 answered on that port. Hold the BOOT button, tap RESET, let go, and try again.');
    }
    const ffb = !!opts.ffb;
    const file = fileFor(loader.chip.CHIP_NAME, ffb);
    if (!file) {
      if (ffb) throw new Error(`Force Feedback firmware requires an ESP32-S3 board. Turn off Force Feedback to install standard firmware on this ${loader.chip.CHIP_NAME}.`);
      throw new Error(`There is no build for the ${loader.chip.CHIP_NAME} yet.`);
    }
    const res = await fetch(`${basePath}/${file}`);
    if (!res.ok) throw new Error('The firmware file is not on this site yet. Get it from the GitHub releases page.');
    const parts = segments(new Uint8Array(await res.arrayBuffer()));
    const total = parts.reduce((sum, p) => sum + p.data.length, 0);
    await loader.writeFlash({
      fileArray: parts,
      flashMode: 'keep',
      flashFreq: 'keep',
      flashSize: 'keep',
      eraseAll: false,
      compress: true,
      reportProgress(index, written, size) {
        const before = parts.slice(0, index).reduce((sum, p) => sum + p.data.length, 0);
        say(`Writing${label} to the ${loader.chip.CHIP_NAME}`, (before + (written / size) * parts[index].data.length) / total);
      },
    });
    await loader.after('hard_reset');
    return loader.chip.CHIP_NAME;
  } finally {
    try { await transport.disconnect(); } catch { /* the board already restarted */ }
  }
}
