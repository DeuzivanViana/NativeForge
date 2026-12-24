// The command box: files by name, or commands after ">".
import { h, fill, icon, basename, dirname, fileIcon, keyHint } from './util.js';

/** How well [query]'s letters match [text]: 0 for not at all. */
function score(text, query) {
  if (!query) return 1;
  const lower = text.toLowerCase();
  const name = basename(lower);
  if (name.startsWith(query)) return 4;
  if (name.includes(query)) return 3;
  if (query.split(/\s+/).every((w) => lower.includes(w))) return 2;
  let i = 0;
  for (const ch of lower) if (ch === query[i]) i++;
  return i === query.length ? 1 : 0;
}

const best = (list, text, query) => list.map((x) => [x, score(text(x), query)]).filter(([, s]) => s > 0)
  .sort((a, b) => b[1] - a[1] || (query ? text(a[0]).length - text(b[0]).length : 0)).slice(0, 60).map(([x]) => x);

/** [files]: paths; [commands]: { label, icon, hint, run }; [start]: the text to begin with. */
export function openPalette({ files, commands, onFile, start = '' }) {
  document.querySelector('.quick')?.remove();
  const input = h('input', { class: 'field', value: start, placeholder: 'File name, or > for commands', spellcheck: false, 'aria-label': 'Files and commands' });
  const items = h('div', { class: 'items', role: 'listbox' });
  let sel = 0;
  let shown = [];
  const close = () => { box.remove(); };
  const pick = (it) => { if (!it) return; close(); it.run(); };
  const render = () => {
    const command = input.value.startsWith('>');
    const q = input.value.slice(command ? 1 : 0).toLowerCase().trim();
    shown = command
      ? best(commands, (c) => c.label, q)
      : best(files, (p) => p, q).map((p) => ({ label: basename(p), detail: dirname(p), mark: fileIcon(p), run: () => onFile(p) }));
    sel = Math.max(0, Math.min(sel, shown.length - 1));
    fill(items, shown.length ? shown.map((it, i) => h('div', {
      class: `item ${i === sel ? 'sel' : ''}`, role: 'option', onmousedown: (e) => { e.preventDefault(); }, onclick: () => pick(it),
    }, it.mark || icon(it.icon || 'right', 'i s'), h('span', { class: 'name' }, it.label), h('span', { class: 'p' }, it.detail || ''),
    it.hint ? h('span', { class: 'kbd' }, keyHint(it.hint)) : null)) : h('div', { class: 'empty' }, command ? 'No such command' : 'No such file'));
    items.children[sel]?.scrollIntoView({ block: 'nearest' });
  };
  input.addEventListener('input', () => { sel = 0; render(); });
  input.addEventListener('keydown', (e) => {
    if (e.key === 'ArrowDown') { sel = (sel + 1) % Math.max(shown.length, 1); render(); }
    else if (e.key === 'ArrowUp') { sel = (sel - 1 + shown.length) % Math.max(shown.length, 1); render(); }
    else if (e.key === 'Enter') pick(shown[sel]);
    else if (e.key === 'Escape') close();
    else return;
    e.preventDefault();
    e.stopPropagation();
  });
  input.addEventListener('blur', () => setTimeout(close, 150));
  const box = h('div', { class: 'quick' }, input, items);
  document.body.append(box);
  render();
  input.focus();
  input.setSelectionRange(start.length, start.length);
}
