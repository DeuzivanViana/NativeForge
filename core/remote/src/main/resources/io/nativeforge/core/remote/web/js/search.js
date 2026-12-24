// The search panel: find and replace in every file of the project (searched on the phone, with
// this browser's unsaved text), and the list of a symbol's references.
import { api } from './api.js';
import { h, fill, icon, iconButton, toast, confirm, basename, dirname, fileIcon, debounce } from './util.js';

export class SearchPanel {
  constructor(ws) {
    this.ws = ws;
    this.options = { matchCase: false, wholeWord: false, regex: false };
    this.closed = new Set();
    this.serial = 0;
    this.input = h('input', { class: 'field', placeholder: 'Search', spellcheck: false, 'aria-label': 'Search in project' });
    this.replacement = h('input', { class: 'field', placeholder: 'Replace', spellcheck: false, 'aria-label': 'Replacement' });
    const later = debounce(() => this.run(), 350);
    this.input.addEventListener('input', later);
    this.input.addEventListener('keydown', (e) => { if (e.key === 'Enter') this.run(); });
    const toggle = (key, label, title) => {
      const b = h('button', { class: 'opt', title, 'aria-label': title, 'aria-pressed': 'false', onclick: () => { this.options[key] = !this.options[key]; b.classList.toggle('on', this.options[key]); b.setAttribute('aria-pressed', String(this.options[key])); this.run(); } }, label);
      return b;
    };
    this.replaceBtn = iconButton('swap', 'Replace all', () => this.replaceAll());
    this.status = h('div', { class: 'side-note' });
    this.results = h('div', { class: 'results' });
    this.el = h('div', { class: 'side-page' },
      h('div', { class: 'side-head' }, 'Search'),
      h('div', { class: 'side-form' },
        h('div', { class: 'with-opts' }, this.input, h('div', { class: 'opts' }, toggle('matchCase', 'Aa', 'Match case'), toggle('wholeWord', 'ab', 'Whole word'), toggle('regex', '.*', 'Regular expression'))),
        h('div', { class: 'replace-row' }, this.replacement, this.replaceBtn)),
      this.status, this.results);
    this.replaceBtn.disabled = true;
  }

  show() {
    const selected = this.ws.selection();
    if (selected && !selected.includes('\n') && selected.length < 200) { this.input.value = selected; this.run(); }
    setTimeout(() => { this.input.focus(); this.input.select(); }, 0);
  }

  body() { return { project: this.ws.key, text: this.input.value, ...this.options }; }

  async run() {
    const serial = ++this.serial;
    if (!this.input.value) { this.draw([], ''); return; }
    this.status.textContent = 'Searching…';
    const unsaved = Object.fromEntries(this.ws.tabs.filter((t) => t.editor.dirty).map((t) => [t.path, t.editor.text]));
    try {
      const r = await api('/api/search', { method: 'POST', body: { ...this.body(), unsaved } });
      if (serial !== this.serial) return;
      const files = r.files.map((f) => ({ path: f.path, hits: f.matches.map((m) => ({ ...m, end: m.col + m.len })) }));
      this.draw(files, r.total ? `${r.total}${r.truncated ? '+' : ''} result${r.total === 1 ? '' : 's'} in ${files.length} file${files.length === 1 ? '' : 's'}` : 'No results');
      this.replaceBtn.disabled = !r.total || this.ws.readOnly;
      this.truncated = r.truncated;
    } catch (e) { if (serial === this.serial) this.draw([], e.message); }
  }

  /** [references]: clangd's locations; their lines are read from the files. */
  async showReferences(name, references) {
    const serial = ++this.serial;
    const groups = new Map();
    let outside = 0;
    for (const r of references) {
      if (!r.inside) { outside++; continue; }
      if (!groups.has(r.path)) groups.set(r.path, []);
      groups.get(r.path).push(r.range);
    }
    const files = await Promise.all([...groups].slice(0, 100).map(async ([path, ranges]) => {
      const open = this.ws.tabs.find((t) => t.path === path);
      const text = open ? open.editor.text : (await api('/api/file', { query: { project: this.ws.key, path } }).catch(() => null))?.text || '';
      const lines = text.split('\n');
      return { path, hits: ranges.map((r) => {
        const line = lines[r.start.line] || '';
        const cut = Math.min(line.length - line.trimStart().length, r.start.ch);
        const len = r.end.line === r.start.line ? r.end.ch - r.start.ch : 0;
        return { line: r.start.line + 1, col: r.start.ch + 1, len, text: line.slice(cut, cut + 200), from: r.start.ch - cut, to: r.start.ch - cut + len };
      }) };
    }));
    if (serial !== this.serial) return;
    this.replaceBtn.disabled = true;
    const total = references.length - outside;
    this.draw(files, `${total} use${total === 1 ? '' : 's'} of ${name}${outside ? `, ${outside} more outside the project` : ''}`);
  }

  draw(files, status) {
    this.files = files;
    this.status.textContent = status;
    fill(this.results, files.map((f) => {
      const open = !this.closed.has(f.path);
      return h('div', null,
        h('button', { class: 'result-file', title: f.path, onclick: () => { if (open) this.closed.add(f.path); else this.closed.delete(f.path); this.draw(this.files, status); } },
          icon(open ? 'down' : 'right', 'i s'), fileIcon(f.path), h('span', null, basename(f.path)), h('span', { class: 'p ellipsis' }, dirname(f.path)), h('span', { class: 'count' }, String(f.hits.length))),
        open ? f.hits.map((m) => h('button', { class: 'result', onclick: () => this.ws.openAt(f.path, m.line, m.col, m.len) },
          h('span', { class: 'n' }, String(m.line)), h('span', { class: 'ellipsis' }, m.text.slice(0, m.from), h('mark', null, m.text.slice(m.from, m.to)), m.text.slice(m.to)))) : null);
    }));
  }

  async replaceAll() {
    if (!this.files?.length) return;
    const body = this.body();
    const count = this.files.reduce((n, f) => n + f.hits.length, 0);
    const partly = this.truncated ? ' (only the files listed)' : '';
    if (!await confirm('Replace in project', `Replace ${count}${this.truncated ? ' or more' : ''} result${count === 1 ? '' : 's'} in ${this.files.length} file${this.files.length === 1 ? '' : 's'}${partly} with "${this.replacement.value}"? Open files are saved first.`, 'Replace')) return;
    if (!await this.ws.saveAll()) return;
    try {
      const r = await api('/api/replace', { method: 'POST', body: { ...body, replacement: this.replacement.value, paths: this.files.map((f) => f.path) } });
      toast(`Replaced ${r.total} in ${r.changed.length} file${r.changed.length === 1 ? '' : 's'}`, 'ok');
      await this.ws.reloadTabs();
      this.run();
    } catch (e) { toast(e.message, 'err'); }
  }
}
