// The projects page: project cards, new project, clone, appearance and the standalone terminal.
import { api } from './api.js';
import { app, root, showSettings } from './state.js';
import { h, fill, icon, iconButton, toast, dialog, confirm, menu, copyText, projectBadge, ago, downloadUrl } from './util.js';
import { TerminalView } from './terminal.js';

const SORTS = { recent: ['Recently edited', (a, b) => b.modified - a.modified], name: ['Name', (a, b) => a.name.localeCompare(b.name)] };
let sort = 'recent';
try { sort = SORTS[localStorage.getItem('nf-sort')] ? localStorage.getItem('nf-sort') : 'recent'; } catch { /* storage blocked */ }
let render = () => {};

const languageName = (p) => (p.language === 'C' ? 'C' : 'C++');
const openProject = (key) => { location.hash = `#/p/${encodeURIComponent(key)}`; };

export async function showHome() {
  document.title = `NativeForge · ${app.device}`;
  const grid = h('div', { class: 'grid' });
  const count = h('span', { class: 'count' });
  const search = h('input', { class: 'field', type: 'search', placeholder: 'Search by name, language or library', 'aria-label': 'Search projects' });
  render = () => {
    const words = search.value.toLowerCase().split(/\s+/).filter(Boolean);
    const list = app.projects
      .filter((p) => { const text = [p.name, languageName(p), p.buildSystem, p.branch, ...p.packages].join(' ').toLowerCase(); return words.every((w) => text.includes(w)); })
      .sort(SORTS[sort][1]);
    count.textContent = String(app.projects.length);
    fill(grid, list.map(projectCard));
    if (!list.length) {
      fill(grid, h('div', { class: 'empty' }, icon(app.projects.length ? 'search' : 'folder'),
        h('div', null, app.projects.length ? `Nothing matches "${search.value}"` : 'No projects yet. Create one or clone a repository.')));
    }
  };
  search.addEventListener('input', () => render());
  const action = (name, title, text, onClick, cls = '') => h('button', { class: `action ${cls}`, onclick: onClick }, icon(name),
    h('span', { class: 'action-text' }, h('b', null, title), h('small', null, text)));
  fill(root,
    h('div', { class: 'topbar home-bar' },
      h('span', { class: 'brand' }, icon('code')), h('span', { class: 'title' }, 'NativeForge'),
      h('span', { class: 'chip' }, icon('phone', 'i s'), h('span', { class: 'ellipsis' }, app.device)),
      h('div', { class: 'spacer' }),
      iconButton('refresh', 'Refresh', () => reload()),
      iconButton('settings', 'Settings', showSettings),
      iconButton('logout', 'Sign out this browser', signOut)),
    h('div', { class: 'home' }, h('div', { class: 'home-inner' },
      h('div', { class: 'actions' },
        action('add', 'New project', 'From a template or an example', newProjectDialog, 'primary'),
        app.git ? action('branch', 'Clone', 'From an HTTPS repository', cloneDialog) : null,
        action('terminal', 'Terminal', 'A shell on the phone', () => openStandaloneTerminal())),
      h('div', { class: 'home-head' }, h('h2', null, 'Projects'), count, h('div', { class: 'spacer' }),
        h('div', { class: 'search-box' }, icon('search', 'i s'), search),
        iconButton('sort', 'Sort projects', (e) => {
          const r = e.currentTarget.getBoundingClientRect();
          menu(r.left, r.bottom + 4, Object.entries(SORTS).map(([id, [label]]) => ({
            label, icon: id === sort ? 'check' : null,
            onClick: () => { sort = id; try { localStorage.setItem('nf-sort', id); } catch { /* ignore */ } render(); },
          })));
        })),
      grid)));
  render();
  await reload(true);
}

async function reload(quiet) {
  try { app.projects = await api('/api/projects'); render(); } catch (e) { if (!quiet) toast(e.message, 'err'); }
}

async function signOut() {
  if (!await confirm('Sign out', 'This browser will need a new pairing code to connect again.', 'Sign out')) return;
  await api('/api/logout', { method: 'POST', body: {} }).catch(() => {});
  location.reload();
}

function projectCard(p) {
  const actions = (x, y) => menu(x, y, [
    { label: 'Open', icon: 'folder', onClick: () => openProject(p.key) },
    { label: 'Open in a terminal', icon: 'terminal', onClick: () => openStandaloneTerminal(p) },
    'sep',
    { label: 'Icon and color', icon: 'palette', onClick: async () => { if (await appearanceDialog(p)) reload(); } },
    { label: p.readOnly ? 'Allow editing' : 'Make read-only', icon: 'lock', onClick: () => changeConfig(p, { readOnly: !p.readOnly }).then(() => reload()) },
    { label: 'Duplicate', icon: 'copy', onClick: () => duplicate(p) },
    { label: 'Download source', icon: 'download', onClick: () => downloadUrl('/api/archive', { project: p.key }) },
    { label: 'Copy path on the phone', icon: 'copy', onClick: () => copyText(p.path, 'Path copied') },
    'sep',
    p.external
      ? { label: 'Remove from list', icon: 'close', onClick: () => removeProject(p) }
      : { label: 'Delete', icon: 'delete', danger: true, onClick: () => removeProject(p) },
  ]);
  return h('div', {
    class: 'card', role: 'link', tabIndex: 0, title: p.path, onclick: () => openProject(p.key),
    onkeydown: (e) => { if (e.key === 'Enter' && e.target === e.currentTarget) openProject(p.key); },
    oncontextmenu: (e) => { if (e.shiftKey) return; e.preventDefault(); actions(e.clientX, e.clientY); },
  },
  projectBadge(p),
  h('div', { class: 'meta' },
    h('div', { class: 'name' }, h('span', { class: 'ellipsis' }, p.name), p.readOnly ? icon('lock', 'i s') : null),
    h('div', { class: 'tags' }, h('span', { class: 'tag lang' }, languageName(p)), h('span', { class: 'tag build' }, p.buildSystem),
      p.packages.length ? h('span', { class: 'libs ellipsis' }, p.packages.join(', ')) : null),
    h('div', { class: 'info ellipsis' }, [ago(p.modified), p.branch, p.external ? 'Device folder' : null].filter(Boolean).join(' · '))),
  iconButton('more', 'Project actions', (e) => {
    e.stopPropagation();
    const r = e.currentTarget.getBoundingClientRect();
    actions(r.left, r.bottom);
  }));
}

/** Changes settings kept in the project's nativeforge.json; resolves with the project, or null. */
export async function changeConfig(p, changes) {
  try { return await api('/api/projects/config', { method: 'POST', body: { project: p.key, ...changes } }); } catch (e) { toast(e.message, 'err'); return null; }
}

/** Picks the project's icon and colour; resolves with the changed project, or null. */
export function appearanceDialog(p) {
  const now = { ...p };
  const chosen = {};
  const preview = h('div', { class: 'look-preview' });
  const icons = h('div', { class: 'look-icons' });
  const colors = h('div', { class: 'look-colors' });
  const draw = () => {
    fill(preview, projectBadge(now, 'big'), h('b', null, p.name));
    fill(icons, app.icons.map((id) => h('button', {
      class: `look ${now.icon === id ? 'on' : ''}`, title: id, 'aria-label': `Icon ${id}`, onclick: () => { now.icon = id; chosen.icon = id; draw(); },
    }, projectBadge({ ...now, icon: id }))));
    fill(colors, h('button', { class: `swatch auto ${now.color ? '' : 'on'}`, title: 'Automatic', 'aria-label': 'Automatic color', onclick: () => { now.color = null; chosen.color = 'auto'; draw(); } }, 'A'),
      app.colors.map((c) => h('button', {
        class: `swatch ${now.color === c.color ? 'on' : ''}`, title: c.id, 'aria-label': `Color ${c.id}`, style: { background: c.color }, onclick: () => { now.color = c.color; chosen.color = c.id; draw(); },
      })));
  };
  draw();
  return dialog({
    title: 'Icon and color',
    body: h('div', null, preview, h('label', { class: 'lbl' }, 'Color'), colors, h('label', { class: 'lbl' }, 'Icon'), icons),
    actions: [{ label: 'Cancel' }, { label: 'Save', primary: true, onClick: async (close) => { const saved = await changeConfig(p, chosen); if (saved) close(saved); } }],
  });
}

async function duplicate(p) {
  toast(`Copying ${p.name}…`);
  try {
    const copy = await api('/api/projects/duplicate', { method: 'POST', body: { project: p.key } });
    toast(`Created ${copy.name}`, 'ok');
    reload();
  } catch (e) { toast(e.message, 'err'); }
}

async function removeProject(p) {
  const ok = p.external
    ? await confirm('Remove from list', `${p.name} stays in its folder on the phone; only its build files are deleted.`, 'Remove')
    : await confirm('Delete project', `Delete ${p.name} and all its files from the phone? This cannot be undone.`, 'Delete', true);
  if (!ok) return;
  try {
    await api('/api/projects/remove', { method: 'POST', body: { project: p.key } });
    app.projects = app.projects.filter((x) => x.key !== p.key);
    render();
  } catch (e) { toast(e.message, 'err'); }
}

async function cloneDialog() {
  const url = h('input', { class: 'field', type: 'url', placeholder: 'https://github.com/user/project.git', spellcheck: false });
  const name = h('input', { class: 'field', placeholder: 'From the address', spellcheck: false });
  const status = h('div', { class: 'error-text' });
  let busy = false;
  const project = await dialog({
    title: 'Clone a repository',
    body: h('div', null,
      h('label', { class: 'lbl' }, 'Address'), url, h('label', { class: 'lbl' }, 'Project name'), name,
      h('p', { class: 'note' }, 'The phone clones it. Private repositories use the sign-in saved on the phone. Nothing in it runs until you trust it.'), status),
    actions: [{ label: 'Cancel' }, {
      label: 'Clone', primary: true,
      onClick: async (close) => {
        if (busy) return;
        busy = true;
        status.className = 'note';
        status.textContent = 'Cloning… this can take a while for a big repository.';
        try { close(await api('/api/projects/clone', { method: 'POST', body: { url: url.value.trim(), name: name.value.trim() } })); } catch (e) { status.className = 'error-text'; status.textContent = e.message; }
        busy = false;
      },
    }],
  });
  if (project) { app.projects.unshift(project); openProject(project.key); }
}

async function newProjectDialog() {
  const categories = [...new Set(app.templates.map((t) => t.category))];
  let selected = app.templates[0];
  let category = null;
  const name = h('input', { class: 'field', placeholder: 'my-project', spellcheck: false });
  const search = h('input', { class: 'field', type: 'search', placeholder: 'Search templates', 'aria-label': 'Search templates' });
  const chips = h('div', { class: 'filters' });
  const list = h('div', { class: 'tpl-list' });
  const side = h('div', { class: 'tpl-side' });
  const state = { language: null, buildSystem: null, standard: null };
  const seg = (items, value, onPick) => h('div', { class: 'seg' }, items.map((it) => h('button', { class: it.id === value ? 'on' : '', onclick: () => onPick(it.id) }, it.name)));
  const look = (t) => projectBadge({ runtime: t.runtime, icon: t.runtime === 'CONSOLE' ? 'terminal' : t.runtime === 'NATIVE_ACTIVITY' ? 'android' : 'layers' });
  const renderSide = () => {
    const t = selected;
    if (!t.languages.includes(state.language)) state.language = t.languages[0];
    if (!t.buildSystems.some((b) => b.id === state.buildSystem)) state.buildSystem = t.buildSystems[0].id;
    const standards = t.standards[state.language] || [];
    if (!standards.includes(state.standard)) state.standard = standards[standards.length > 2 ? standards.length - 2 : standards.length - 1];
    const pick = (key) => (v) => { state[key] = v; renderSide(); };
    fill(side,
      h('div', { class: 'tpl-head' }, look(t), h('div', null, h('b', null, t.name), h('div', { class: 'd' }, t.description))),
      h('label', { class: 'lbl' }, 'Project name'), name,
      h('label', { class: 'lbl' }, 'Language'), seg(t.languages.map((l) => ({ id: l, name: l === 'C' ? 'C' : 'C++' })), state.language, pick('language')),
      h('label', { class: 'lbl' }, 'Standard'), seg(standards.map((s) => ({ id: s, name: s })), state.standard, pick('standard')),
      h('label', { class: 'lbl' }, 'Build system'), seg(t.buildSystems, state.buildSystem, pick('buildSystem')),
      t.packages.length ? [h('label', { class: 'lbl' }, 'Libraries'), h('div', { class: 'tags' }, t.packages.map((x) => h('span', { class: 'tag lib' }, x)))] : null,
      t.details ? h('div', { class: 'tpl-details' }, t.details) : null);
  };
  const renderList = () => {
    const q = search.value.toLowerCase().trim();
    fill(chips, [null, ...categories].map((c) => h('button', { class: `filter ${c === category ? 'on' : ''}`, onclick: () => { category = c; renderList(); } }, c || 'All')));
    const shown = app.templates.filter((t) => (!category || t.category === category) && [t.name, t.description, ...t.packages].join(' ').toLowerCase().includes(q));
    fill(list, categories.flatMap((c) => {
      const items = shown.filter((t) => t.category === c);
      return items.length ? [h('div', { class: 'tpl-cat' }, c), ...items.map((t) => h('button', { class: `tpl ${t === selected ? 'sel' : ''}`, onclick: () => { selected = t; renderList(); renderSide(); } },
        look(t), h('span', { class: 'meta' }, h('span', { class: 'ellipsis' }, t.name), h('span', { class: 'd ellipsis' }, t.description))))] : [];
    }));
    if (!shown.length) fill(list, h('div', { class: 'empty' }, 'No template matches'));
  };
  search.addEventListener('input', renderList);
  let busy = false;
  const create = async (close) => {
    if (busy) return;
    busy = true;
    try { close(await api('/api/projects', { method: 'POST', body: { name: name.value.trim(), template: selected.id, ...state } })); } catch (e) { toast(e.message, 'err'); name.focus(); }
    busy = false;
  };
  renderList();
  renderSide();
  const result = await dialog({
    title: 'New project', huge: true,
    body: (close) => {
      name.addEventListener('keydown', (e) => { if (e.key === 'Enter') create(close); });
      return h('div', { class: 'tpl-layout' }, h('div', { class: 'tpl-pick' }, search, chips, list), side);
    },
    actions: [{ label: 'Cancel' }, { label: 'Create', primary: true, onClick: create }],
  });
  if (result) { app.projects.unshift(result); openProject(result.key); }
}

/** A terminal in a dialog: the phone's home folder, or [project]'s folder. */
async function openStandaloneTerminal(project) {
  const view = h('div', { class: 'term-host fill' });
  try {
    const { id } = await api('/api/terminals', { method: 'POST', body: { rows: 30, cols: 100, project: project?.key } });
    let term;
    await dialog({
      title: project ? `Terminal · ${project.name}` : 'Terminal',
      huge: true,
      body: () => { setTimeout(() => { term = new TerminalView(view, id, app.theme); term.focus(); }, 0); return h('div', { class: 'term-box' }, view); },
      actions: [{ label: 'Close', onClick: (close) => close(true) }],
    });
    term?.dispose();
    api('/api/terminals/close', { method: 'POST', body: { id } }).catch(() => {});
  } catch (e) { toast(e.message, 'err'); }
}
