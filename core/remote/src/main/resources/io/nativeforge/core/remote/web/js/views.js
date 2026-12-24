// Tabs that are not text editors: pictures, sound, fonts, the bytes of other binaries, and
// diffs. They have the parts of FileEditor the workspace calls on every tab.
import { h, fill, icon, basename, downloadUrl, IMAGE_FILE } from './util.js';

const AUDIO = { mp3: 'audio/mpeg', ogg: 'audio/ogg', oga: 'audio/ogg', opus: 'audio/ogg', wav: 'audio/wav', flac: 'audio/flac', m4a: 'audio/mp4' };
const FONT = /\.(ttf|otf|woff2?)$/i;
const HEX_BYTES = 32 * 1024;
const MAX_PREVIEW = 64 * 1024 * 1024;
const extension = (path) => path.split('.').pop().toLowerCase();

/** Files shown without asking the phone whether they are text. */
export const isMedia = (path) => IMAGE_FILE.test(path) || FONT.test(path) || extension(path) in AUDIO;

const size = (n) => (n < 1024 ? `${n} bytes` : n < 1048576 ? `${(n / 1024).toFixed(1)} KB` : `${(n / 1048576).toFixed(1)} MB`);

class View {
  constructor(parent, cls) { this.el = h('div', { class: `view fill ${cls}`, tabIndex: -1 }); parent.append(this.el); }
  get dirty() { return false; }
  get text() { return ''; }
  get clangd() { return false; }
  focus() { this.el.focus({ preventScroll: true }); }
  cursor() { return null; }
  setTheme() {}
  setReadOnly() {}
  setDiagnostics() {}
  goTo() {}
  goToRange() {}
  measure() {}
  destroy() { this.el.remove(); }
}

export class Preview extends View {
  constructor(parent, project, path) {
    super(parent, 'preview');
    this.project = project;
    this.path = path;
    this.load().catch((e) => fill(this.el, h('div', { class: 'empty' }, `Could not show ${basename(path)}: ${e.message}`)));
  }

  async load() {
    fill(this.el, h('div', { class: 'empty' }, 'Loading…'));
    const url = new URL('/api/download', location.origin);
    url.searchParams.set('project', this.project);
    url.searchParams.set('path', this.path);
    const abort = new AbortController();
    this.abort = abort;
    const response = await fetch(url, { credentials: 'same-origin', signal: abort.signal });
    if (!response.ok) throw new Error((await response.json().catch(() => null))?.error || response.statusText);
    const length = Number(response.headers.get('Content-Length') || 0);
    const info = h('span', { class: 'sub' }, size(length));
    const head = h('div', { class: 'view-bar' }, h('b', { class: 'ellipsis' }, basename(this.path)), info, h('div', { class: 'spacer' }),
      h('button', { class: 'btn', onclick: () => downloadUrl('/api/download', { project: this.project, path: this.path }) }, icon('download', 'i s'), 'Download'));
    if (!isMedia(this.path) || length > MAX_PREVIEW) {
      const bytes = await firstBytes(response, HEX_BYTES);
      abort.abort(); // the rest is not needed
      fill(this.el, head, h('pre', { class: 'hex' }, hexDump(bytes), length > bytes.length ? `\n… ${size(length - bytes.length)} more` : ''));
      return;
    }
    const data = await response.arrayBuffer();
    if (this.gone) return;
    if (IMAGE_FILE.test(this.path)) {
      const ext = extension(this.path);
      this.url = URL.createObjectURL(new Blob([data], { type: `image/${ext === 'jpg' ? 'jpeg' : ext === 'ico' ? 'x-icon' : ext}` }));
      const img = h('img', { src: this.url, alt: basename(this.path) });
      img.onload = () => { info.textContent = `${img.naturalWidth} × ${img.naturalHeight} · ${size(length)}`; };
      img.onclick = () => img.classList.toggle('actual');
      fill(this.el, head, h('div', { class: 'picture' }, img));
    } else if (FONT.test(this.path)) {
      const family = `nf-preview-${Math.random().toString(36).slice(2)}`;
      this.font = await new FontFace(family, data).load();
      document.fonts.add(this.font);
      fill(this.el, head, h('div', { class: 'font-sample', style: { fontFamily: `"${family}"` } }, [44, 28, 18, 14].map((px) => h('p', { style: { fontSize: `${px}px` } },
        'The quick brown fox jumps over the lazy dog')), h('p', { style: { fontSize: '22px' } }, 'ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz 0123456789 !?&@#(){}[]<>')));
    } else {
      this.url = URL.createObjectURL(new Blob([data], { type: AUDIO[extension(this.path)] }));
      fill(this.el, head, h('div', { class: 'picture' }, h('audio', { src: this.url, controls: true })));
    }
  }

  destroy() {
    this.gone = true;
    this.abort?.abort();
    if (this.url) URL.revokeObjectURL(this.url);
    if (this.font) document.fonts.delete(this.font);
    super.destroy();
  }
}

async function firstBytes(response, max) {
  const reader = response.body.getReader();
  const out = new Uint8Array(max);
  let at = 0;
  while (at < max) {
    const { done, value } = await reader.read();
    if (done) break;
    out.set(value.subarray(0, max - at), at);
    at += Math.min(value.length, max - at);
  }
  return out.subarray(0, at);
}

function hexDump(bytes) {
  const lines = [];
  for (let i = 0; i < bytes.length; i += 16) {
    const row = [...bytes.subarray(i, i + 16)];
    lines.push(`${i.toString(16).padStart(8, '0')}  ${row.map((b) => b.toString(16).padStart(2, '0')).join(' ').padEnd(47)}  ${row.map((b) => (b > 31 && b < 127 ? String.fromCharCode(b) : '.')).join('')}`);
  }
  return lines.join('\n');
}

/** A unified diff with line numbers of both sides. */
export class DiffView extends View {
  constructor(parent, text, truncated) {
    super(parent, 'diff');
    const rows = [];
    let before = 0;
    let after = 0;
    for (const line of text.replace(/\n$/, '').split('\n')) {
      const hunk = line.match(/^@@ -(\d+)(?:,\d+)? \+(\d+)/);
      if (hunk) { before = Number(hunk[1]); after = Number(hunk[2]); rows.push(row('hunk', '', '', line)); }
      else if (!before && !after) rows.push(row('file', '', '', line));
      else if (line.startsWith('diff --git')) { before = 0; after = 0; rows.push(row('file', '', '', line)); }
      else if (line.startsWith('+')) rows.push(row('add', '', after++, line));
      else if (line.startsWith('-')) rows.push(row('del', before++, '', line));
      else if (line.startsWith('\\')) rows.push(row('file', '', '', line));
      else rows.push(row('', before++, after++, line));
    }
    fill(this.el, text ? rows : h('div', { class: 'empty' }, 'No differences to show'), truncated ? h('div', { class: 'empty' }, 'The rest of this diff is too long to show') : null);
  }
}

const row = (cls, a, b, text) => h('div', { class: `dl ${cls}` }, h('span', { class: 'n' }, String(a)), h('span', { class: 'n' }, String(b)), h('span', { class: 't' }, text || ' '));
