// SPDX-License-Identifier: GPL-3.0-or-later
// Small DOM helpers. Device and file data only ever reaches the page through
// text nodes and attributes, never as markup.

const SVG = 'http://www.w3.org/2000/svg';

function build(node, attrs, children) {
  for (const [key, value] of Object.entries(attrs || {})) {
    if (value === undefined || value === null || value === false) continue;
    if (key.startsWith('on')) node.addEventListener(key.slice(2), value);
    else if (key === 'text') node.textContent = value;
    else node.setAttribute(key, value === true ? '' : value);
  }
  for (const child of children.flat()) {
    if (child === null || child === undefined || child === false) continue;
    node.append(child);
  }
  return node;
}

export const h = (tag, attrs, ...children) => build(document.createElement(tag), attrs, children);
export const s = (tag, attrs, ...children) => build(document.createElementNS(SVG, tag), attrs, children);
export const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

// Write text only when it changed, to avoid layout work on every frame.
export function setText(node, text) {
  if (node.textContent !== text) node.textContent = text;
}

export function toast(message, kind = 'info') {
  const node = h('div', { class: `toast ${kind}`, text: message });
  document.getElementById('toasts').append(node);
  setTimeout(() => node.remove(), kind === 'bad' ? 7000 : 3500);
}

// Call fn at most every `ms`, always finishing with the latest arguments.
export function throttle(fn, ms) {
  let timer = 0;
  let pending = null;
  const run = () => {
    if (!pending) { timer = 0; return; }
    const args = pending;
    pending = null;
    fn(...args);
    timer = setTimeout(run, ms);
  };
  return (...args) => {
    pending = args;
    if (!timer) run();
  };
}

export function download(name, text, type = 'application/json') {
  const url = URL.createObjectURL(new Blob([text], { type }));
  h('a', { href: url, download: name }).click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

// Keep a canvas sharp at any size and screen density. Returns CSS pixel sizes.
export function fitCanvas(canvas) {
  const ratio = window.devicePixelRatio || 1;
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  const w = Math.round(width * ratio);
  const hh = Math.round(height * ratio);
  if (canvas.width !== w || canvas.height !== hh) {
    canvas.width = w;
    canvas.height = hh;
  }
  const ctx = canvas.getContext('2d');
  ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
  return { ctx, width, height };
}
