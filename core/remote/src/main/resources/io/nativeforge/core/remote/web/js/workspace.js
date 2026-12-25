// One project open in the browser: explorer, search and git at the side, editors in up to two
// panes, and the panel with the build output, problems and terminals.
import { api, ApiError } from './api.js';
import { app, root, showSettings } from './state.js';
import {
  h, fill, icon, iconButton, toast, dialog, prompt, confirm, menu, resizable, basename, dirname, copyText, keyHint, projectBadge, fileIcon, downloadUrl, isNarrow,
} from './util.js';
import { bumpEditorFont } from './settings.js';
import { FileEditor } from './editor.js';
import { TerminalView } from './terminal.js';
import { ScreenView } from './screen.js';
import { DiffView, Preview, isMedia } from './views.js';
import { SearchPanel } from './search.js';
import { GitPanel } from './git.js';
import { openPalette } from './palette.js';
import { styledLine } from './ansi.js';
import { appearanceDialog, changeConfig } from './home.js';

/** The phone's web server takes request bodies up to 32 MB (HttpServer.maxBodyBytes). */
const MAX_UPLOAD_BYTES = 32 * 1024 * 1024;
const MARKS = { A: 'new', U: 'new', C: 'conflict' };

export class Workspace {
  constructor(key) {
    this.key = key;
    this.entries = [];
    this.expanded = new Set(JSON.parse(sessionStorage.getItem(`nf-exp:${key}`) || '[]'));
    this.tabs = []; // { path, editor, el, modified }
    this.active = null;
    this.diagnostics = new Map(); // path -> clangd diagnostics
    this.buildProblems = [];
    this.terminals = []; // { id, title, view, tab, host }
    this.screen = null; // ScreenView of a graphical program
    try { this.runOn = localStorage.getItem('nf-run-on') || 'browser'; } catch { this.runOn = 'browser'; }
    this.panelTab = 'output';
    this.offs = [];
    this.render();
    this.load();
  }

  // ---- layout
  render() {
    const ch = app.channel;
    this.buildBtn = h('button', { class: 'btn tool', title: 'Build', onclick: () => this.build(false) }, icon('build', 'i s'), h('span', null, 'Build'));
    this.runBtn = h('button', { class: 'btn run', title: 'Build and run', onclick: () => this.build(true) }, icon('play', 'i s'), h('span', null, 'Run'));
    this.stopBtn = h('button', { class: 'btn danger', title: 'Cancel the build', style: { display: 'none' }, onclick: () => ch.send({ t: 'cancel' }) }, icon('stop', 'i s'), h('span', null, 'Cancel'));
    this.targetEl = h('button', { class: 'chip target', title: 'Choose the program to run', style: { display: 'none' }, onclick: () => this.chooseProgram() });
    this.status = h('span', { class: 'chip state', style: { display: 'none' } });
    this.badgeEl = h('span', { class: 'badge-slot' });
    this.titleEl = h('span', { class: 'title' }, '…');
    this.branchEl = h('button', { class: 'chip', title: 'Source control', style: { display: 'none' }, onclick: () => this.showSide('git') });
    this.tree = h('div', { class: 'tree', tabIndex: 0 });
    this.dropHint = h('div', { class: 'drop-hint', style: { display: 'none' } });
    this.explorer = h('div', { class: 'side-page' },
      h('div', { class: 'side-head' }, 'Explorer', h('div', { class: 'spacer' }),
        iconButton('newFile', 'New file', () => this.newEntry('', false)),
        iconButton('newFolder', 'New folder', () => this.newEntry('', true)),
        iconButton('upload', 'Upload files (or drop files and folders on a folder)', () => this.upload('')),
        iconButton('more', 'More', (e) => { const r = e.currentTarget.getBoundingClientRect(); this.folderMenu(r.left, r.bottom + 4); })),
      this.dropHint,
      this.tree);
    this.search = new SearchPanel(this);
    this.gitPanel = app.git ? new GitPanel(this) : null;
    this.pages = { files: this.explorer, search: this.search.el, ...(this.gitPanel ? { git: this.gitPanel.el } : {}) };
    this.side = h('div', { class: 'side' }, Object.values(this.pages));
    this.gitCount = h('span', { class: 'bubble', style: { display: 'none' } });
    const railButton = (id, name, label, onClick, extra) => h('button', { class: 'rail-btn', title: label, 'aria-label': label, dataset: { id }, onclick: onClick }, icon(name), extra, h('span', { class: 'rail-label' }, label));
    this.rail = h('nav', { class: 'rail' },
      railButton('files', 'folder', 'Explorer', () => this.toggleSide('files')),
      railButton('search', 'search', 'Search', () => this.toggleSide('search')),
      this.gitPanel ? railButton('git', 'branch', 'Git', () => this.toggleSide('git'), this.gitCount) : null,
      railButton('panel', 'panel', 'Output', () => this.togglePanel()),
      railButton('terminal', 'terminal', 'Terminal', () => this.showTerminal()),
      h('div', { class: 'spacer' }),
      railButton('settings', 'settings', 'Settings', showSettings));
    // Files dropped anywhere else would make the browser open them in place of the IDE.
    const outside = (ev) => {
      if (!ev.dataTransfer?.types.includes('Files')) return;
      ev.preventDefault();
      ev.dataTransfer.dropEffect = 'none';
      if (this.dropDir !== undefined) this.endDrag();
      if (ev.type === 'drop') toast('Drop files on a folder in the explorer to upload them there');
    };
    // dragend: the drag ended without a drop.
    this.windowListeners = [['dragover', outside], ['drop', outside], ['dragend', () => this.endDrag()]];
    for (const [type, fn] of this.windowListeners) window.addEventListener(type, fn);
    this.side.addEventListener('dragleave', (ev) => { if (!this.side.contains(ev.relatedTarget)) this.endDrag(); });
    this.tree.addEventListener('contextmenu', (ev) => {
      if (ev.shiftKey || ev.target.closest('.node')) return;
      ev.preventDefault();
      this.folderMenu(ev.clientX, ev.clientY);
    });
    // Two editor panes side by side; the second shows only while it has tabs.
    this.panes = [0, 1].map(() => {
      const pane = { active: null, tabBar: h('div', { class: 'tabs' }), area: h('div', { class: 'editor-area' }) };
      pane.el = h('div', { class: 'pane', onfocusin: () => this.focusPane(pane) }, pane.tabBar, pane.area);
      return pane;
    });
    this.pane = this.panes[0];
    this.editorArea = h('div', { class: 'editors' }, this.panes.map((p) => p.el));
    const tip = (keys, text, run) => h('button', { onclick: run }, h('span', null, text), h('span', { class: 'kbd' }, keyHint(keys)));
    this.placeholder = h('div', { class: 'placeholder' }, icon('code'), h('div', { class: 'tips' },
      tip('Ctrl+P', 'Open a file', () => this.palette()), tip('F1', 'All commands', () => this.palette('>')),
      tip('Ctrl+Shift+F', 'Search in project', () => this.showSide('search')), tip('F5', 'Build and run', () => this.build(true))));
    this.panes[0].area.append(this.placeholder);
    this.panelTabs = h('div', { class: 'panel-tabs' });
    this.panelBody = h('div', { class: 'panel-body' });
    this.log = h('div', { class: 'log' });
    this.problemsEl = h('div', { class: 'problems' });
    this.log.addEventListener('contextmenu', (ev) => { if (!ev.shiftKey) { ev.preventDefault(); this.logMenu(ev); } });
    this.problemsEl.addEventListener('contextmenu', (ev) => { if (!ev.shiftKey) { ev.preventDefault(); this.problemsMenu(ev); } });
    this.panelBody.append(this.log, this.problemsEl);
    this.panel = h('div', { class: 'panel' }, this.panelTabs, this.panelBody);
    const splitV = h('div', { class: 'splitter-v' });
    const splitH = h('div', { class: 'splitter-h' });
    this.cursorEl = h('span', { class: 'item' }, '');
    this.screenItem = h('span', { class: 'item click', style: { display: 'none' }, title: 'Show the running program', onclick: () => app.screen && this.openScreen(app.screen) }, icon('game', 'i s'), '');
    this.intelEl = h('span', { class: 'item', title: 'clangd: completion, live errors, go to definition' }, h('span', { class: 'dotc' }), 'clangd');
    this.problemCount = h('span', { class: 'item click', onclick: () => this.showPanel('problems') }, icon('error', 'i s'), '0', icon('warning', 'i s'), '0');
    this.prefsEl = h('span', { class: 'item click', title: 'Editor settings', onclick: showSettings });
    this.el = h('div', { class: 'workspace' },
      h('div', { class: 'topbar' },
        iconButton('back', 'Projects', async () => { if (await this.saveAll()) location.hash = '#/'; }),
        this.badgeEl, this.titleEl, this.branchEl,
        h('button', { class: 'command-box', title: 'Files and commands', onclick: () => this.palette() }, icon('search', 'i s'), h('span', { class: 'ellipsis' }, 'Search files and commands'), h('span', { class: 'kbd' }, keyHint('Ctrl+P'))),
        this.status, this.targetEl, this.buildBtn, this.stopBtn, this.runBtn,
        iconButton('more', 'More actions', (e) => this.mainMenu(e))),
      h('div', { class: 'ws-body' }, this.rail, this.side, splitV,
        h('div', { class: 'center' }, this.editorArea, splitH, this.panel)),
      h('div', { class: 'statusbar' }, h('span', { class: 'item device' }, icon('phone', 'i s'), app.device), this.problemCount, this.intelEl, this.screenItem, h('div', { class: 'spacer' }), this.cursorEl, this.prefsEl));
    // On a phone the side panel lies over the editor: a tap beside it closes it.
    this.center = this.editorArea.parentElement;
    this.center.addEventListener('pointerdown', () => { if (isNarrow()) this.hideSide(); });
    this.updatePrefsItem();
    fill(root, this.el);
    // Ctrl+scroll (and pinch on a touchpad) changes the editor font, as in desktop editors.
    let wheel = 0;
    this.editorArea.addEventListener('wheel', (ev) => {
      if (!(ev.ctrlKey || ev.metaKey) || this.screen) return;
      ev.preventDefault();
      wheel += ev.deltaY;
      if (Math.abs(wheel) >= 40) { bumpEditorFont(app.theme, wheel < 0 ? 1 : -1); wheel = 0; }
    }, { passive: false });
    resizable(splitV, this.side, 'x', 'nf-explorer', { min: 180, max: 700 });
    resizable(splitH, this.panel, 'y', 'nf-panel', { min: 80, max: 1200, invert: true });
    this.showSide(isNarrow() ? null : 'files');
    if (isNarrow()) this.panel.classList.add('hidden');
    this.renderPanelTabs();
    this.setIntel(app.intel);

    this.offs.push(
      ch.on('build.start', (m) => { if (this.ownBuild(m)) this.onBuildStart(m); }),
      ch.on('build.untrusted', (m) => this.onBuildUntrusted(m)),
      ch.on('build.log', (m) => { if (this.ownBuild(m)) this.appendLog(m.line, m.err, m.spans); }),
      ch.on('build.diag', (m) => { if (this.ownBuild(m)) this.addProblem(m.d); }),
      ch.on('build.done', (m) => { if (this.ownBuild(m)) this.onBuildDone(m); }),
      ch.on('run.console', (m) => m.project === this.key && this.attachTerminal(m.id, m.title, true)),
      ch.on('run.device', (m) => { if (m.project !== this.key) return; this.appendLog(m.message, !m.ok); toast(m.message, m.ok ? 'ok' : 'err'); }),
      // Another project's program (from another tab) is only offered in the status bar.
      ch.on('screen.start', (m) => (m.project === this.key ? this.openScreen(m) : this.updateScreenItem())),
      ch.on('screen.end', (m) => { if (this.screen?.id === m.id && m.reason) this.appendLog(`Program ended: ${m.reason}`, false); this.updateScreenItem(); }),
      ch.on('diag', (m) => { if (m.project === this.key) this.setDiagnostics(m.path, m.items); }),
      ch.on('intel', (m) => { this.setIntel(m.status); if (m.status === 'failed' && m.message) this.appendLog(`clangd: ${m.message}`, true); }),
      ch.on('fs', (m) => { if (m.project === this.key) this.filesChanged(m.path); }),
      ch.on('open', () => this.resync()),
    );
    this.updateScreenItem();
    if (app.screen?.project === this.key) this.openScreen(app.screen);
    this.keys = (e) => this.onKey(e);
    addEventListener('keydown', this.keys, true); // before the terminal and the editor take them
    this.beforeUnload = (e) => { if (this.tabs.some((t) => t.editor.dirty)) { e.preventDefault(); e.returnValue = ''; } };
    addEventListener('beforeunload', this.beforeUnload);
  }

  async load() {
    try {
      await this.loadTree();
    } catch (e) {
      toast(e.message, 'err');
      location.hash = '#/';
      return;
    }
    await this.syncBuild();
    if (this.disposed) return;
    // The project's shells from before, and those of no project left by a reloaded page.
    const orphans = (app.bootTerminals || []).filter((t) => !t.project);
    app.bootTerminals = [];
    const own = (await api('/api/terminals').catch(() => [])).filter((t) => t.project === this.key);
    if (this.disposed) return;
    for (const t of [...orphans, ...own]) if (t.exit == null) this.attachTerminal(t.id, t.title, false);
    const restore = JSON.parse(sessionStorage.getItem(`nf-tabs:${this.key}`) || 'null');
    const files = this.entries.filter((e) => !e.dir).map((e) => e.path);
    const toOpen = restore?.tabs?.filter((p) => files.includes(p)) || [];
    if (!toOpen.length) {
      const main = files.find((p) => /(^|\/)main\.(c|cpp|cc|cxx)$/.test(p)) || files.find((p) => /\.(c|cpp)$/.test(p));
      if (main) toOpen.push(main);
    }
    for (const p of toOpen) {
      this.pane = this.panes[restore?.right?.includes(p) && this.tabs.length ? 1 : 0];
      await this.open(p, { focus: false });
      if (this.disposed) return;
    }
    this.gitPanel?.refresh();
    if (restore?.active && files.includes(restore.active)) this.activate(restore.active);
  }

  async loadTree() {
    const data = await api('/api/tree', { query: { project: this.key } });
    this.project = data.project;
    fill(this.titleEl, h('span', { class: 'ellipsis' }, this.project.name), this.project.readOnly ? icon('lock', 'i s') : null);
    this.titleEl.classList.toggle('locked', this.project.readOnly);
    fill(this.badgeEl, projectBadge(this.project, 'small'));
    this.setBranch(this.project.branch);
    this.targetEl.style.display = this.project.hasTargets && this.project.runTarget ? '' : 'none';
    fill(this.targetEl, icon('jump', 'i s'), h('span', { class: 'ellipsis' }, this.project.runTarget || ''));
    for (const t of this.tabs) {
      t.editor.setReadOnly(this.readOnly);
      if (t.editor instanceof FileEditor) t.editor.setTabWidth(this.project.tabWidth);
    }
    this.updatePrefsItem();
    this.titleEl.title = this.project.path;
    document.title = `${this.project.name} · NativeForge`;
    this.entries = data.entries;
    if (!this.expanded.size) for (const e of this.entries) if (e.dir && !e.path.includes('/')) this.expanded.add(e.path);
    this.renderTree();
  }

  get readOnly() { return !!this.project?.readOnly; }

  /** Files changed on the phone: by a build, git, a terminal's user or another browser. */
  filesChanged(path) {
    this.treeChanged();
    clearTimeout(this.reloadTimer);
    this.changedPaths = (this.changedPaths || new Set()).add(path || '');
    this.reloadTimer = setTimeout(() => { const paths = this.changedPaths; this.changedPaths = null; this.reloadTabs(paths.has('') ? null : paths); }, 400);
    this.gitChanged();
  }

  gitChanged() {
    if (!this.gitPanel) return;
    clearTimeout(this.gitTimer);
    this.gitTimer = setTimeout(() => this.gitPanel.refresh(), this.sidePage === 'git' ? 600 : 3000); // the badge can wait
  }

  /** Reads the open files among [paths] (null: all) again; ones with unsaved edits stay as they are. */
  async reloadTabs(paths = null) {
    for (const t of [...this.tabs]) {
      if (t.special || t.editor instanceof Preview || t.editor.dirty || (paths && !paths.has(t.path))) continue;
      try {
        const file = await api('/api/file', { query: { project: this.key, path: t.path } });
        if (file.binary || t.editor.dirty || !this.tabs.includes(t)) continue;
        t.editor.replaceText(file.text);
        t.modified = file.modified;
      } catch (e) { if (e instanceof ApiError && e.status === 404 && !t.editor.dirty) this.closeTab(t, true); }
    }
  }

  /** Forgets the unsaved edits of [path] (git is about to put the file back). */
  dropEdits(path) { const t = this.tabs.find((x) => x.path === path); if (t && !t.special) t.editor.markSaved(t.editor.text); }

  setBranch(branch) {
    this.branchEl.style.display = branch ? '' : 'none';
    fill(this.branchEl, icon('branch', 'i s'), h('span', { class: 'ellipsis' }, branch || ''));
  }

  onGitStatus(s) {
    if (!s?.repository) return;
    this.setBranch(s.branch);
    this.gitCount.textContent = s.total > 99 ? '99+' : String(s.total);
    this.gitCount.style.display = s.total ? '' : 'none';
    const map = new Map([...s.staged, ...s.unstaged].map((c) => [c.path, c.change]));
    this.gitMarks = map;
    this.renderTree();
  }

  // ---- side panel and layout
  toggleSide(id) { if (this.sidePage === id) this.hideSide(); else this.showSide(id); }
  hideSide() { this.showSide(null); }

  showSide(id) {
    this.sidePage = id;
    this.side.classList.toggle('hidden', !id);
    this.el.querySelector('.ws-body > .splitter-v').style.display = id ? '' : 'none';
    for (const [k, el] of Object.entries(this.pages)) el.style.display = k === id ? '' : 'none';
    if (id === 'search') this.search.show();
    if (id === 'git') this.gitPanel.refresh();
    this.updateRail();
    dispatchEvent(new Event('resize'));
  }

  updateRail() {
    const shown = !this.panel.classList.contains('hidden');
    const terminal = this.terminals.some((t) => t.id === this.panelTab);
    for (const b of this.rail.querySelectorAll('.rail-btn')) {
      const id = b.dataset.id;
      b.classList.toggle('on', id === this.sidePage || (shown && ((id === 'terminal' && terminal) || (id === 'panel' && !terminal))));
    }
  }

  togglePanel(show = this.panel.classList.contains('hidden')) {
    this.panel.classList.toggle('hidden', !show);
    if (show && isNarrow()) this.hideSide();
    if (show && this.terminals.some((t) => t.id === this.panelTab) && isNarrow()) this.panelTab = 'output';
    this.renderPanelTabs();
  }

  showTerminal() {
    const last = this.terminals[this.terminals.length - 1];
    if (last && this.panelTab === last.id && !this.panel.classList.contains('hidden')) this.togglePanel(false);
    else if (last) this.showPanel(last.id);
    else this.newTerminal();
  }

  commands() {
    const tab = this.active;
    const text = tab && !tab.special && tab.editor instanceof FileEditor ? tab.editor : null;
    const clangd = text?.clangd ? text : null;
    return [
      { label: 'Build and run', icon: 'play', hint: 'F5', run: () => this.build(true) },
      { label: 'Build', icon: 'build', hint: 'Ctrl+Shift+B', run: () => this.build(false) },
      { label: 'Clean the build folder', icon: 'delete', run: () => this.clean() },
      this.project?.hasTargets && { label: 'Choose the program to run', icon: 'jump', run: () => this.chooseProgram() },
      { label: this.runOn === 'phone' ? 'Show graphical programs in this browser' : 'Show graphical programs on the phone', icon: this.runOn === 'phone' ? 'monitor' : 'phone', run: () => this.setRunOn(this.runOn === 'phone' ? 'browser' : 'phone') },
      { label: 'Download the built program', icon: 'download', run: () => downloadUrl('/api/artifact', { project: this.key }) },
      { label: 'Download the source as a zip', icon: 'download', run: () => downloadUrl('/api/archive', { project: this.key }) },
      { label: 'Open a file', icon: 'file', hint: 'Ctrl+P', run: () => this.palette() },
      { label: 'Search in project', icon: 'search', hint: 'Ctrl+Shift+F', run: () => this.showSide('search') },
      this.gitPanel && { label: 'Source control', icon: 'branch', hint: 'Ctrl+Shift+G', run: () => this.showSide('git') },
      { label: 'Explorer', icon: 'folder', hint: 'Ctrl+Shift+E', run: () => this.showSide('files') },
      { label: 'New terminal', icon: 'terminal', hint: 'Ctrl+Shift+`', run: () => this.newTerminal() },
      { label: 'Show or hide the output', icon: 'panel', hint: 'Ctrl+`', run: () => this.togglePanel() },
      { label: 'New file', icon: 'newFile', run: () => this.newEntry('', false) },
      { label: 'New folder', icon: 'newFolder', run: () => this.newEntry('', true) },
      { label: 'Upload files', icon: 'upload', run: () => this.upload('') },
      { label: 'Save all files', icon: 'save', run: () => this.saveAll() },
      tab && { label: 'Move tab to the other side', icon: 'split', run: () => this.moveToOther(tab) },
      tab && { label: 'Close tab', icon: 'close', hint: 'Alt+W', run: () => this.closeTab(tab) },
      clangd && { label: 'Format document', icon: 'format', hint: 'Shift+Alt+F', run: () => clangd.format() },
      clangd && { label: 'Go to definition', icon: 'jump', hint: 'F12', run: () => clangd.definition() },
      clangd && { label: 'Find all references', icon: 'search', hint: 'Shift+F12', run: () => this.references(tab) },
      clangd && { label: 'Rename symbol', icon: 'edit', hint: 'F2', run: () => this.renameSymbol(tab) },
      { label: this.readOnly ? 'Allow editing this project' : 'Make this project read-only', icon: 'lock', run: () => this.toggleReadOnly() },
      { label: 'Project icon and color', icon: 'palette', run: async () => { if (await appearanceDialog(this.project)) this.loadTree(); } },
      { label: 'Settings', icon: 'settings', hint: 'Ctrl+,', run: showSettings },
      { label: 'Back to projects', icon: 'back', run: async () => { if (await this.saveAll()) location.hash = '#/'; } },
    ].filter(Boolean);
  }

  palette(start = '') {
    openPalette({ files: this.entries.filter((e) => !e.dir).map((e) => e.path), commands: this.commands(), onFile: (p) => this.open(p), start });
  }

  mainMenu(e) {
    const r = e.currentTarget.getBoundingClientRect();
    menu(r.left, r.bottom + 4, [
      { label: 'Build', icon: 'build', onClick: () => this.build(false) },
      { label: 'Clean', icon: 'delete', onClick: () => this.clean() },
      this.project?.hasTargets ? { label: 'Program to run', icon: 'jump', onClick: () => this.chooseProgram() } : null,
      'sep',
      { label: 'Graphics in this browser', icon: this.runOn === 'browser' ? 'check' : 'monitor', onClick: () => this.setRunOn('browser') },
      { label: 'Graphics on the phone', icon: this.runOn === 'phone' ? 'check' : 'phone', onClick: () => this.setRunOn('phone') },
      'sep',
      { label: 'Download built program', icon: 'download', onClick: () => downloadUrl('/api/artifact', { project: this.key }) },
      { label: 'Download source', icon: 'download', onClick: () => downloadUrl('/api/archive', { project: this.key }) },
      'sep',
      this.active ? { label: 'Move tab to the other side', icon: 'split', onClick: () => this.moveToOther(this.active) } : null,
      { label: 'Read-only', icon: this.readOnly ? 'check' : 'lock', onClick: () => this.toggleReadOnly() },
      { label: 'All commands', icon: 'menu', onClick: () => this.palette('>') },
      { label: 'Settings', icon: 'settings', onClick: showSettings },
    ]);
  }

  async toggleReadOnly() {
    if (!this.readOnly && !await this.saveAll()) return;
    const project = await changeConfig(this.project, { readOnly: !this.readOnly });
    if (project) { await this.loadTree(); toast(project.readOnly ? 'The project is read-only' : 'The project can be edited', 'ok'); }
  }

  async clean() {
    try { await api('/api/projects/clean', { method: 'POST', body: { project: this.key } }); toast('Build folder cleaned', 'ok'); } catch (e) { toast(e.message, 'err'); }
  }

  /** Which of the project's programs Run starts; the build system knows them after a build. */
  async chooseProgram() {
    try {
      const { current, programs } = await api('/api/programs', { query: { project: this.key } });
      if (!programs?.length) { toast('Build the project once to see its programs'); return; }
      const pick = async (name) => { if (await changeConfig(this.project, { runTarget: name })) this.loadTree(); };
      openPalette({
        files: [], start: '>', onFile: () => {},
        commands: [
          { label: 'Automatic', icon: current ? 'right' : 'check', run: () => pick('') },
          ...programs.map((p) => ({ label: p.name, detail: p.test ? 'test' : '', icon: p.name === current ? 'check' : 'play', run: () => pick(p.name) })),
        ],
      });
    } catch (e) { toast(e.message, 'err'); }
  }

  setRunOn(target) {
    this.runOn = target;
    try { localStorage.setItem('nf-run-on', target); } catch { /* storage blocked */ }
    toast(target === 'phone' ? 'Graphical programs open on the phone' : 'Graphical programs open in this browser');
  }

  selection() { const e = this.active?.editor; return e instanceof FileEditor ? e.selectedText() : ''; }

  async openAt(path, line, col = 1, length = 0) {
    const tab = await this.open(path);
    if (!tab) return;
    if (length) tab.editor.goToRange({ start: { line: line - 1, ch: col - 1 }, end: { line: line - 1, ch: col - 1 + length } });
    else tab.editor.goTo(line, col);
  }

  openDiff(path, text, truncated, commit) {
    const id = `diff:${commit?.id || ''}:${path}`;
    const old = this.tabs.find((t) => t.path === id);
    const pane = old?.pane || this.pane;
    if (old) this.closeTab(old, true);
    this.addTab({ path: id, special: true, title: `${basename(path)} (${commit ? commit.short : 'changes'})`, hint: path, pane }, (host) => new DiffView(host, text, truncated));
    if (isNarrow()) this.hideSide();
  }

  // ---- clangd beyond the open file
  async references(tab) {
    try {
      const word = tab.editor.wordAtCursor();
      const found = await tab.editor.request('lsp.references');
      if (!found?.length) { toast('No references found'); return; }
      this.sidePage = null;
      this.showSide('search');
      await this.search.showReferences(word, found);
    } catch (e) { toast(e.message, 'err'); }
  }

  /** clangd's edits go into the open editors, unsaved, so they can be read and undone. */
  async renameSymbol(tab) {
    if (this.readOnly) { toast('This project is read-only', 'err'); return; }
    const word = tab.editor.wordAtCursor();
    if (!word) { toast('Put the cursor on a name first'); return; }
    const name = await prompt('Rename symbol', { value: word, ok: 'Rename' });
    if (!name?.trim() || name === word) return;
    try {
      const files = await tab.editor.request('lsp.rename', { payload: { name: name.trim() } });
      if (!files?.length) { toast('Nothing to rename here'); return; }
      for (const f of files) (await this.open(f.path, { focus: false }))?.editor.applyEdits(f.edits);
      this.activate(tab.path);
      toast(`Renamed in ${files.length} file${files.length === 1 ? '' : 's'}; not saved yet`, 'ok');
    } catch (e) { toast(e.message, 'err'); }
  }

  treeChanged() { clearTimeout(this.treeTimer); this.treeTimer = setTimeout(() => this.loadTree().catch(() => {}), 300); }

  renderTree() {
    const rows = [];
    const children = new Map();
    for (const e of this.entries) {
      const parent = dirname(e.path);
      if (!children.has(parent)) children.set(parent, []);
      children.get(parent).push(e);
    }
    const walk = (dir, depth) => {
      for (const e of children.get(dir) || []) {
        const open = this.expanded.has(e.path);
        const errors = !e.dir && (this.diagnostics.get(e.path) || []).some((d) => d.severity === 'error');
        const mark = !e.dir && this.gitMarks?.get(e.path);
        const row = h('div', {
          class: `node ${this.active?.path === e.path ? 'active' : ''}`,
          style: { paddingLeft: `${8 + depth * 14}px` },
          title: e.path,
          draggable: true,
          onclick: () => { if (e.dir) this.toggle(e.path); else { this.open(e.path); if (isNarrow()) this.hideSide(); } },
          oncontextmenu: (ev) => { ev.preventDefault(); this.entryMenu(ev, e); },
          ondragstart: (ev) => ev.dataTransfer.setData('text/x-nf-path', e.path),
        },
        h('span', { class: 'twisty' }, e.dir ? icon(open ? 'down' : 'right', 'i s') : null),
        e.dir ? icon('folder', 'i s') : fileIcon(e.path),
        h('span', { class: `label ${mark ? `git-${MARKS[mark] || 'changed'}` : ''}` }, basename(e.path)),
        errors ? h('span', { class: 'dot', style: { background: 'var(--error)' } }) : null);
        if (e.dir) {
          row.querySelectorAll('svg')[1].style.color = 'var(--accent)';
          this.dropTarget(row, e.path);
        } else {
          this.dropTarget(row, dirname(e.path)); // into the file's folder
        }
        rows.push(row);
        if (e.dir && open) walk(e.path, depth + 1);
      }
    };
    walk('', 0);
    fill(this.tree, ...rows);
    this.dropTarget(this.tree, '');
    try { sessionStorage.setItem(`nf-exp:${this.key}`, JSON.stringify([...this.expanded])); } catch { /* ignore */ }
  }

  /**
   * Makes [el] take drops into folder [dir]: entries dragged inside the explorer move there,
   * files and folders dragged from the computer are uploaded there. A closed folder opens
   * when something hovers over it for a moment.
   */
  dropTarget(el, dir) {
    const highlight = () => {
      this.tree.querySelectorAll('.drop').forEach((x) => x.classList.remove('drop'));
      this.tree.classList.remove('drop');
      // Light up the folder's row (a file row stands for its folder), or the whole tree for the top.
      // Looked up each time: opening a folder renders new rows.
      const row = dir ? [...this.tree.children].find((x) => x.title === dir) : null;
      (row || this.tree).classList.add('drop');
      this.dropHint.textContent = `Drop into ${dir ? `${dir}/` : 'the project folder'}`;
      this.dropHint.style.display = '';
    };
    el.ondragover = (ev) => {
      ev.preventDefault();
      ev.stopPropagation();
      ev.dataTransfer.dropEffect = ev.dataTransfer.types.includes('Files') ? 'copy' : 'move';
      if (this.dropDir !== dir) {
        this.dropDir = dir;
        highlight();
        clearTimeout(this.expandTimer);
        if (dir && !this.expanded.has(dir)) this.expandTimer = setTimeout(() => { this.expanded.add(dir); this.renderTree(); highlight(); }, 700);
      }
    };
    el.ondrop = async (ev) => {
      ev.preventDefault();
      ev.stopPropagation();
      this.endDrag();
      const moved = ev.dataTransfer.getData('text/x-nf-path');
      if (moved) {
        const target = dir ? `${dir}/${basename(moved)}` : basename(moved);
        if (target !== moved && !target.startsWith(`${moved}/`)) await this.fsOp({ op: 'rename', path: moved, to: target }, moved, target);
      } else if (ev.dataTransfer.types.includes('Files')) {
        await this.uploadDropped(dir, ev.dataTransfer);
      }
    };
  }

  endDrag() {
    clearTimeout(this.expandTimer);
    this.dropDir = undefined;
    this.tree.querySelectorAll('.drop').forEach((x) => x.classList.remove('drop'));
    this.tree.classList.remove('drop');
    this.dropHint.style.display = 'none';
  }

  /** Files and whole folders dropped from the computer, uploaded under [dir] with their folder structure. */
  async uploadDropped(dir, dataTransfer) {
    // Entries must be taken before the first await: the browser empties dataTransfer after the event.
    const entries = [...dataTransfer.items || []].map((i) => i.webkitGetAsEntry?.()).filter(Boolean);
    let files;
    if (entries.length) {
      files = [];
      const readAll = (reader) => new Promise((resolve, reject) => {
        const all = [];
        const next = () => reader.readEntries((batch) => { if (batch.length) { all.push(...batch); next(); } else resolve(all); }, reject);
        next();
      });
      const walk = async (entry, prefix) => {
        if (entry.isFile) {
          files.push({ path: prefix + entry.name, file: await new Promise((resolve, reject) => entry.file(resolve, reject)) });
        } else if (entry.isDirectory) {
          for (const child of await readAll(entry.createReader())) await walk(child, `${prefix}${entry.name}/`);
        }
      };
      try {
        for (const entry of entries) await walk(entry, '');
      } catch (e) { toast(`Could not read the dropped files: ${e.message}`, 'err'); return; }
    } else {
      files = [...dataTransfer.files].map((file) => ({ path: file.name, file }));
    }
    await this.uploadFiles(dir, files);
  }

  /** [files]: File objects, or { path, file } with a path relative to [dir]. */
  async uploadFiles(dir, files) {
    const list = [...files].map((f) => (f instanceof File ? { path: f.name, file: f } : f));
    if (!list.length) { toast('Nothing to upload (empty folder?)'); return; }
    const target = (p) => (dir ? `${dir}/${p}` : p);
    const existing = new Set(this.entries.filter((e) => !e.dir).map((e) => e.path));
    const replaced = list.filter((f) => existing.has(target(f.path))).length;
    const where = dir ? `${dir}/` : 'the project folder';
    if (replaced && !await confirm('Replace files', `${replaced} of these file${replaced === 1 ? ' is' : 's are'} already in ${where}. Replace ${replaced === 1 ? 'it' : 'them'}?`, 'Replace', true)) return;
    const tooBig = list.filter((f) => f.file.size > MAX_UPLOAD_BYTES);
    const todo = list.filter((f) => f.file.size <= MAX_UPLOAD_BYTES);
    if (todo.length > 3) toast(`Uploading ${todo.length} files to ${where}…`);
    let done = 0;
    for (const f of todo) {
      try {
        await api('/api/file', { method: 'PUT', query: { project: this.key, path: target(f.path) }, raw: await f.file.arrayBuffer() });
        done++;
      } catch (e) { toast(`${f.path}: ${e.message}`, 'err'); }
    }
    if (dir) this.expanded.add(dir);
    for (const f of todo) { // open the folders that received files
      const parts = target(f.path).split('/');
      for (let i = 1; i < parts.length; i++) this.expanded.add(parts.slice(0, i).join('/'));
    }
    await this.loadTree();
    if (tooBig.length) toast(`Not uploaded (over ${MAX_UPLOAD_BYTES / 1024 / 1024} MB): ${tooBig.map((f) => f.path).join(', ')}`, 'err');
    if (done) toast(`Uploaded ${done} file${done === 1 ? '' : 's'} to ${where}`, 'ok');
  }

  toggle(path) {
    if (this.expanded.has(path)) this.expanded.delete(path); else this.expanded.add(path);
    this.renderTree();
  }

  entryMenu(ev, e) {
    if (e.dir) { this.folderMenu(ev.clientX, ev.clientY, e); return; }
    menu(ev.clientX, ev.clientY, [
      { label: 'Open', icon: 'file', onClick: () => this.open(e.path) },
      'sep',
      { label: 'New file…', icon: 'newFile', onClick: () => this.newEntry(dirname(e.path), false) },
      { label: 'New folder…', icon: 'newFolder', onClick: () => this.newEntry(dirname(e.path), true) },
      'sep',
      ...this.pathItems(e.path),
      'sep',
      { label: 'Rename…', icon: 'edit', onClick: () => this.rename(e) },
      { label: 'Duplicate…', icon: 'copy', onClick: () => this.duplicate(e) },
      { label: 'Download', icon: 'download', onClick: () => this.download(e.path) },
      this.gitMarks?.has(e.path) ? { label: 'Show changes', icon: 'branch', onClick: () => this.gitPanel.diff(e.path) } : null,
      { label: 'Delete', icon: 'delete', danger: true, onClick: () => this.remove(e) },
    ]);
  }

  /** The menu of a folder row, or of the empty part of the tree (the project folder) when [e] is missing. */
  folderMenu(x, y, e) {
    const dir = e ? e.path : '';
    menu(x, y, [
      e ? { label: this.expanded.has(dir) ? 'Collapse' : 'Expand', icon: this.expanded.has(dir) ? 'down' : 'right', onClick: () => this.toggle(dir) } : null,
      { label: 'New file…', icon: 'newFile', onClick: () => this.newEntry(dir, false) },
      { label: 'New folder…', icon: 'newFolder', onClick: () => this.newEntry(dir, true) },
      { label: 'Upload here…', icon: 'upload', onClick: () => this.upload(dir) },
      { label: 'Open in terminal', icon: 'terminal', onClick: () => this.newTerminal(dir) },
      'sep',
      ...(e ? this.pathItems(dir) : [{ label: 'Copy path on the phone', icon: 'copy', onClick: () => copyText(this.project.path, 'Path copied') }]),
      'sep',
      e ? { label: 'Rename…', icon: 'edit', onClick: () => this.rename(e) } : null,
      e ? { label: 'Duplicate…', icon: 'copy', onClick: () => this.duplicate(e) } : null,
      e ? { label: 'Delete', icon: 'delete', danger: true, onClick: () => this.remove(e) } : null,
      e ? null : { label: 'Collapse folders', icon: 'collapse', onClick: () => this.collapseAll() },
      e ? null : { label: 'Refresh', icon: 'refresh', onClick: () => this.loadTree() },
    ]);
  }

  pathItems(path) {
    return [
      { label: 'Copy path', icon: 'copy', onClick: () => copyText(path, 'Path copied') },
      { label: 'Copy path on the phone', icon: 'copy', onClick: () => copyText(`${this.project.path}/${path}`, 'Path copied') },
    ];
  }

  collapseAll() {
    this.expanded.clear();
    this.expanded.add('\u0000'); // not empty: an empty set opens the top folders again
    this.renderTree();
  }

  /** Opens the folders above [path] and scrolls its row into view. */
  reveal(path) {
    const parts = path.split('/');
    for (let i = 1; i < parts.length; i++) this.expanded.add(parts.slice(0, i).join('/'));
    this.renderTree();
    const row = [...this.tree.children].find((x) => x.title === path);
    if (row) { row.scrollIntoView({ block: 'nearest' }); row.classList.add('flash'); setTimeout(() => row.classList.remove('flash'), 900); }
  }

  async duplicate(e) {
    const name = basename(e.path);
    const dot = e.dir ? -1 : name.lastIndexOf('.');
    const stem = dot > 0 ? name.slice(0, dot) : name;
    const ext = dot > 0 ? name.slice(dot) : '';
    const dir = dirname(e.path);
    const join = (n) => (dir ? `${dir}/${n}` : n);
    const taken = new Set(this.entries.map((x) => x.path));
    let suggestion = `${stem}_copy${ext}`;
    for (let n = 2; taken.has(join(suggestion)); n++) suggestion = `${stem}_copy${n}${ext}`;
    const value = await prompt(e.dir ? 'Duplicate folder' : 'Duplicate file', {
      label: `Copy of ${e.path}`, value: suggestion, ok: 'Duplicate', select: () => [0, suggestion.length - ext.length],
    });
    if (!value?.trim()) return;
    const to = join(value.trim());
    await this.fsOp({ op: 'copy', path: e.path, to });
    if (!e.dir && this.entries.some((x) => x.path === to)) this.open(to);
  }

  async fsOp(body, oldPath, newPath) {
    try {
      // A renamed file is opened again from the phone: its edits must be there.
      if (oldPath) for (const t of this.tabs) if (t.editor.dirty && (t.path === oldPath || t.path.startsWith(`${oldPath}/`)) && !await this.save(t)) return;
      await api('/api/fs', { method: 'POST', body: { project: this.key, ...body } });
      if (oldPath && newPath) {
        for (const t of this.tabs) {
          if (t.path === oldPath || t.path.startsWith(`${oldPath}/`)) {
            const p = newPath + t.path.slice(oldPath.length);
            this.closeTab(t, true);
            await this.open(p, { focus: false });
          }
        }
      }
      await this.loadTree();
    } catch (e) { toast(e.message, 'err'); }
  }

  async newEntry(dir, folder) {
    const name = await prompt(folder ? 'New folder' : 'New file', { label: dir ? `In ${dir}/` : 'In the project folder', placeholder: folder ? 'folder' : 'file.cpp', ok: 'Create' });
    if (!name?.trim()) return;
    const path = dir ? `${dir}/${name.trim()}` : name.trim();
    await this.fsOp({ op: folder ? 'mkdir' : 'touch', path });
    if (dir) this.expanded.add(dir);
    if (!folder) this.open(path);
  }

  async rename(e) {
    const name = basename(e.path);
    const dot = name.lastIndexOf('.');
    const value = await prompt('Rename', { value: name, ok: 'Rename', select: () => [0, dot > 0 && !e.dir ? dot : name.length] });
    if (!value?.trim() || value === name) return;
    const dir = dirname(e.path);
    const to = dir ? `${dir}/${value.trim()}` : value.trim();
    await this.fsOp({ op: 'rename', path: e.path, to }, e.path, to);
  }

  async remove(e) {
    if (!await confirm('Delete', `Delete ${e.path}${e.dir ? ' and everything in it' : ''} from the phone?`, 'Delete', true)) return;
    for (const t of [...this.tabs]) if (t.path === e.path || t.path.startsWith(`${e.path}/`)) this.closeTab(t, true);
    await this.fsOp({ op: 'delete', path: e.path });
  }

  upload(dir) {
    const input = h('input', { type: 'file', multiple: true, style: { display: 'none' } });
    input.onchange = () => { this.uploadFiles(dir, input.files); input.remove(); };
    document.body.append(input);
    input.click();
  }

  download(path) { downloadUrl('/api/download', { project: this.key, path }); }

  // ---- editor tabs
  async open(path, { focus = true } = {}) {
    const existing = this.tabs.find((t) => t.path === path);
    if (existing) { this.activate(path, focus); return existing; }
    if (isMedia(path)) return this.addTab({ path, pane: this.pane }, (host) => new Preview(host, this.key, path), focus);
    const pane = this.pane;
    let file;
    try { file = await api('/api/file', { query: { project: this.key, path } }); } catch (e) { toast(e.message, 'err'); return null; }
    const again = this.tabs.find((t) => t.path === path); // opened twice while the phone answered
    if (again) { this.activate(path, focus); return again; }
    if (file.binary) return this.addTab({ path, pane }, (host) => new Preview(host, this.key, path), focus);
    return this.addTab({ path, pane, modified: file.modified }, (host, tab) => this.textEditor(host, tab, file.text), focus);
  }

  /** Adds [tab] ({ path, pane, … }) with the editor or view [create] makes in its host. */
  addTab(tab, create, focus = true) {
    tab.host = h('div', { class: 'fill', style: { display: 'none' } });
    tab.pane.area.append(tab.host);
    tab.el = h('div', {
      class: 'tab', title: tab.hint || tab.path, onclick: () => this.activate(tab.path), onauxclick: (e) => { if (e.button === 1) this.closeTab(tab); },
      oncontextmenu: (e) => { if (e.shiftKey) return; e.preventDefault(); this.tabMenu(e, tab); },
    },
    tab.special ? icon('format', 'i s') : fileIcon(tab.path), h('span', { class: 'label' }, tab.title || basename(tab.path)),
    h('button', { class: 'close', title: 'Close', 'aria-label': 'Close', onclick: (e) => { e.stopPropagation(); this.closeTab(tab); } }, icon('close', 'i s')));
    tab.editor = create(tab.host, tab);
    tab.editor.setDiagnostics(this.diagnostics.get(tab.path));
    this.tabs.push(tab);
    tab.pane.tabBar.append(tab.el);
    this.activate(tab.path, focus);
    return tab;
  }

  textEditor(host, tab, text) {
    const { path } = tab;
    return new FileEditor(host, text, {
      project: this.key, path, channel: app.channel, theme: app.theme, readOnly: this.readOnly, tabWidth: this.project?.tabWidth,
      onChange: (dirty) => {
        tab.el.classList.toggle('dirty', dirty);
        clearTimeout(tab.autoSave); // Settings › Auto save: a second after the last change
        if (dirty && app.theme.autoSave) tab.autoSave = setTimeout(() => { if (this.tabs.includes(tab)) this.save(tab, { auto: true }); }, 1000);
      },
      onSave: () => this.save(tab),
      onCursor: () => { if (this.active === tab) this.updateCursor(); },
      onDefinition: (loc) => this.goToDefinition(loc),
      commands: [
        { key: 'Shift-F12', run: () => { this.references(tab); return true; } },
        { key: 'F2', run: () => { this.renameSymbol(tab); return true; } },
        { key: 'Mod-=', run: () => { bumpEditorFont(app.theme, 1); return true; } },
        { key: 'Mod-+', run: () => { bumpEditorFont(app.theme, 1); return true; } },
        { key: 'Mod--', run: () => { bumpEditorFont(app.theme, -1); return true; } },
        { key: 'Mod-0', run: () => { bumpEditorFont(app.theme, 0); return true; } },
      ],
      menuItems: () => [
        tab.editor.clangd ? { label: 'Find all references', icon: 'search', hint: 'Shift+F12', onClick: () => this.references(tab) } : null,
        tab.editor.clangd ? { label: 'Rename symbol', icon: 'edit', hint: 'F2', onClick: () => this.renameSymbol(tab) } : null,
        'sep',
        { label: 'Reveal in explorer', icon: 'folder', onClick: () => this.reveal(path) },
        { label: 'Copy path', icon: 'copy', onClick: () => copyText(path, 'Path copied') },
      ],
    });
  }

  focusPane(pane) {
    if (this.pane === pane) return;
    this.pane = pane;
    for (const p of this.panes) p.el.classList.toggle('focused', p === pane);
    if (pane.active) { this.active = pane.active; this.updateCursor(); this.renderTree(); }
  }

  updateCursor() {
    const c = this.active?.editor.cursor();
    this.cursorEl.textContent = c ? `Ln ${c.line}, Col ${c.col}` : '';
  }

  activate(path, focus = true) {
    const tab = this.tabs.find((t) => t.path === path);
    if (!tab) return;
    this.active = tab;
    const { pane } = tab;
    pane.active = tab;
    this.pane = pane;
    for (const p of this.panes) p.el.classList.toggle('focused', p === pane);
    this.updatePanes();
    tab.el.scrollIntoView({ block: 'nearest', inline: 'nearest' });
    this.updateCursor();
    tab.editor.measure();
    if (focus && !(isNarrow() && tab.editor instanceof FileEditor)) tab.editor.focus(); // no keyboard popping up on a phone
    this.renderTree();
    this.rememberTabs();
  }

  updatePanes() {
    for (const t of this.tabs) {
      t.host.style.display = t === t.pane.active ? 'block' : 'none';
      t.el.classList.toggle('active', t === t.pane.active);
    }
    this.placeholder.style.display = this.tabs.length ? 'none' : '';
    this.editorArea.classList.toggle('split', this.tabs.some((t) => t.pane === this.panes[1]));
  }

  /** Shows [tab] in the other half of a split editor. */
  moveToOther(tab) {
    const from = tab.pane;
    const to = this.panes[from === this.panes[0] ? 1 : 0];
    tab.pane = to;
    to.area.append(tab.host);
    to.tabBar.append(tab.el);
    if (from.active === tab) from.active = this.tabs.filter((t) => t.pane === from).pop() || null;
    this.packPanes();
    this.activate(tab.path);
  }

  /** The left pane is never the empty one: what is on the right moves over. */
  packPanes() {
    const [left, right] = this.panes;
    if (this.tabs.some((t) => t.pane === left)) return;
    for (const t of this.tabs) { t.pane = left; left.area.append(t.host); left.tabBar.append(t.el); }
    left.active = right.active;
    right.active = null;
    this.pane = left;
  }

  async closeTab(tab, force = false) {
    if (!force && tab.editor.dirty) {
      const choice = await dialog({
        title: 'Unsaved changes', body: h('p', null, `Save changes to ${basename(tab.path)}?`),
        actions: [{ label: 'Cancel', value: 'cancel' }, { label: "Don't save", value: 'discard' }, { label: 'Save', primary: true, value: 'save' }],
      });
      if (!choice || choice === 'cancel') return;
      if (choice === 'save' && !await this.save(tab)) return;
    }
    const { pane } = tab;
    const index = this.tabs.filter((t) => t.pane === pane).indexOf(tab);
    clearTimeout(tab.autoSave);
    tab.editor.destroy();
    tab.host.remove();
    tab.el.remove();
    this.tabs = this.tabs.filter((t) => t !== tab);
    const left = this.tabs.filter((t) => t.pane === pane);
    if (pane.active === tab) pane.active = left[Math.min(index, left.length - 1)] || null;
    this.packPanes();
    if (this.active === tab) {
      const next = this.pane.active || this.panes[0].active;
      if (next) this.activate(next.path, false); else { this.active = null; this.updateCursor(); this.renderTree(); }
    }
    this.updatePanes();
    this.rememberTabs();
  }

  tabMenu(e, tab) {
    const here = this.tabs.filter((t) => t.pane === tab.pane);
    const others = here.filter((t) => t !== tab);
    const right = here.slice(here.indexOf(tab) + 1);
    const saved = here.filter((t) => !t.editor.dirty);
    menu(e.clientX, e.clientY, [
      { label: 'Close', icon: 'close', hint: 'Alt+W', onClick: () => this.closeTab(tab) },
      { label: 'Close others', disabled: !others.length, onClick: () => this.closeTabs(others) },
      { label: 'Close to the right', disabled: !right.length, onClick: () => this.closeTabs(right) },
      { label: 'Close saved', disabled: !saved.length, onClick: () => this.closeTabs(saved) },
      { label: 'Close all', onClick: () => this.closeTabs([...this.tabs]) },
      'sep',
      { label: 'Move to the other side', icon: 'split', onClick: () => this.moveToOther(tab) },
      ...(tab.special ? [] : [
      { label: 'Save', icon: 'save', hint: 'Ctrl+S', disabled: !tab.editor.dirty, onClick: () => this.save(tab) },
      { label: 'Reveal in explorer', icon: 'folder', onClick: () => this.reveal(tab.path) },
      ...this.pathItems(tab.path),
      { label: 'Download', icon: 'download', onClick: () => this.download(tab.path) },
      ]),
    ]);
  }

  /** Closes [tabs] one by one; stops at the first whose unsaved changes the user keeps (Cancel). */
  async closeTabs(tabs) {
    for (const t of tabs) {
      if (!this.tabs.includes(t)) continue;
      await this.closeTab(t);
      if (this.tabs.includes(t)) return;
    }
  }

  rememberTabs() {
    try { sessionStorage.setItem(`nf-tabs:${this.key}`, JSON.stringify({ tabs: this.tabs.filter((t) => !t.special).map((t) => t.path), right: this.tabs.filter((t) => t.pane === this.panes[1]).map((t) => t.path), active: this.active?.path })); } catch { /* ignore */ }
  }

  /** Saves one tab; saves of the same tab run one after another (each needs the previous mtime). */
  save(tab = this.active, opts = {}) {
    if (!tab || !(tab.editor instanceof FileEditor) || this.readOnly) return Promise.resolve(true);
    tab.saving = (tab.saving || Promise.resolve(true)).then(() => this.saveNow(tab, opts));
    return tab.saving;
  }

  async saveNow(tab, { auto = false } = {}) {
    if (!tab.editor.dirty && tab.modified !== undefined) return true;
    // Format on save, but not on auto save: the text would move while you type.
    if (!auto && app.theme.formatOnSave && tab.editor.clangd) await tab.editor.format(4000);
    const text = tab.editor.text;
    try {
      const r = await api('/api/file', { method: 'PUT', query: { project: this.key, path: tab.path, expected: tab.modified, text: 1 }, raw: new TextEncoder().encode(tab.editor.toFile(text)) });
      tab.modified = r.modified;
      tab.editor.markSaved(text);
      return true;
    } catch (e) {
      if (e instanceof ApiError && e.status === 409) {
        if (auto) { toast(`${tab.path} changed on the phone: auto save paused until you save it (${keyHint('Ctrl+S')})`, 'err'); return false; }
        const overwrite = await confirm('File changed on the phone', `${tab.path} was changed on the phone after you opened it. Overwrite it with your version?`, 'Overwrite', true);
        if (overwrite) { tab.modified = undefined; return this.saveNow(tab); }
        return false;
      }
      toast(`Could not save ${basename(tab.path)}: ${e.message}`, 'err');
      return false;
    }
  }

  async saveAll() {
    for (const t of this.tabs) if (t.editor.dirty && !await this.save(t)) return false;
    return true;
  }

  async goToDefinition(loc) {
    if (!loc) { toast('No definition found'); return; }
    if (!loc.inside) { toast(`Defined in ${loc.path}:${loc.range.start.line + 1}`); return; }
    const tab = await this.open(loc.path);
    tab?.editor.goToRange(loc.range);
  }

  setDiagnostics(path, items) {
    this.diagnostics.set(path, items);
    this.tabs.find((t) => t.path === path)?.editor.setDiagnostics(items);
    this.renderTree();
    this.renderProblems();
  }

  setIntel(status) {
    const dot = this.intelEl.querySelector('.dotc');
    dot.className = `dotc ${{ ready: 'ok', starting: 'busy', failed: 'err' }[status] || ''}`;
    this.intelEl.lastChild.textContent = status === 'off' ? 'clangd off' : status === 'starting' ? 'clangd starting…' : status === 'failed' ? 'clangd failed' : 'clangd';
  }

  resync() {
    for (const t of this.tabs) if (t.editor.clangd) t.editor.sync();
    this.filesChanged('');
    this.syncBuild();
  }

  // ---- build and run
  /** Another tab or browser may build another project: its messages are not for this one. */
  ownBuild(m) {
    this.buildEvents = (this.buildEvents || 0) + 1;
    return m.project === this.key;
  }

  /** Shows the build as the phone knows it: when the project opens, and after a lost connection hid some of it. */
  syncBuild() {
    this.buildSync ||= this.readBuild().catch(() => { /* asked again when the connection is back */ }).finally(() => { this.buildSync = null; });
    return this.buildSync;
  }

  async readBuild() {
    let b;
    let seen;
    // A message that arrives during the request may be newer than the answer: ask again.
    let tries = 0;
    do {
      seen = this.buildEvents;
      b = await api('/api/build');
      if (this.disposed) return;
    } while (seen !== this.buildEvents && ++tries < 5);
    if (b.project !== this.key) {
      if (this.isBuilding) { this.building(false); this.status.style.display = 'none'; }
      return;
    }
    if (b.id === this.buildId && !b.running && !this.isBuilding) return; // nothing was missed
    this.clearLog();
    this.onBuildStart(b);
    b.log.forEach((l) => this.appendLog(l.line, l.err, l.spans));
    b.diagnostics.forEach((d) => this.addProblem(d));
    if (b.running) return;
    this.building(false);
    if (b.last?.project === this.key) this.setStatus(b.last.ok ? 'ok' : 'err', b.last.ok ? 'Built' : 'Failed');
    else this.status.style.display = 'none';
  }

  async build(run, trust = false) {
    if (!await this.saveAll()) return;
    this.clearLog();
    this.showPanel('output');
    this.lastBuildRun = run;
    // The program's off-screen display takes the editor area's shape, in device pixels.
    const rect = this.editorArea.getBoundingClientRect();
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const msg = { t: 'build', project: this.key, run, on: this.runOn, w: Math.round(rect.width * dpr), h: Math.round(rect.height * dpr) };
    if (trust) msg.trust = true;
    app.channel.send(msg);
  }

  /** A project from outside (cloned, copied, opened folder): ask before its build scripts run. */
  async onBuildUntrusted(m) {
    if (m.project !== this.key) return;
    const body = h('div', null,
      h('p', null, 'This project was cloned, copied or opened from a folder. Building and running it executes its code ' +
        'with NativeForge\'s permissions on the phone. Continue only if you trust where it came from, or read its build files first.'),
      h('p', null, h('strong', null, 'What the build runs:')),
      h('ul', null, ...(m.risks || []).map((r) => h('li', null, r))));
    const ok = await dialog({
      title: `Build ${m.name || 'this project'}?`,
      body,
      actions: [{ label: 'Cancel', value: false }, { label: 'I trust it, build', primary: true, value: true }],
    });
    if (ok) this.build(!!this.lastBuildRun, true);
    else this.appendLog(m.message || 'Build cancelled: the project is not trusted yet.', true);
  }

  // ---- program screen
  openScreen(session) {
    if (this.screen && this.screen.id === session.id && !this.screen.ended) { this.screen.focus(); return; }
    this.closeScreen();
    this.screen = new ScreenView(session, {
      onStop: () => app.channel.send({ t: 'screen.stop' }),
      onClose: () => this.closeScreen(),
    });
    this.editorArea.append(this.screen.el);
    this.updateScreenItem();
    setTimeout(() => this.screen?.focus(), 0);
  }

  closeScreen() {
    this.screen?.dispose();
    this.screen = null;
    this.updateScreenItem();
  }

  updateScreenItem() {
    const hidden = app.screen && !this.screen;
    this.screenItem.style.display = hidden ? '' : 'none';
    if (hidden) this.screenItem.lastChild.textContent = `${app.screen.title} is running · show`;
  }

  onBuildStart(m) {
    this.buildId = m.id;
    this.buildProblems = [];
    this.renderProblems();
    this.setStatus('run', 'Building…');
    this.building(true);
  }

  onBuildDone(m) {
    this.setStatus(m.ok ? 'ok' : 'err', m.ok ? `Built in ${(m.millis / 1000).toFixed(1)}s` : 'Build failed');
    this.building(false);
    if (!m.ok && this.buildProblems.some((p) => p.severity === 'error')) this.showPanel('problems');
  }

  building(on) {
    this.isBuilding = on;
    this.runBtn.style.display = on ? 'none' : '';
    this.buildBtn.disabled = on;
    this.stopBtn.style.display = on ? '' : 'none';
  }

  setStatus(kind, text) {
    this.status.style.display = ''; 
    this.status.className = `chip state ${kind}`;
    this.status.title = text;
    fill(this.status, h('span', { class: `dotc ${{ ok: 'ok', err: 'err', run: 'busy' }[kind] || ''}` }), h('span', null, text));
  }

  clearLog() { fill(this.log, ); this.logLines = 0; }

  appendLog(line, err, spans) {
    const stick = this.log.scrollTop + this.log.clientHeight >= this.log.scrollHeight - 4;
    const cls = err && !spans ? 'err' : /^\[\d+\/\d+\]/.test(line) ? 'step' : /^Build succeeded/.test(line) ? 'ok' : '';
    const at = line.match(/^\s*((?:[^\s:]+\/)?[^\s:]+\.\w+):(\d+)(?::(\d+))?:/);
    const target = at && this.fileOf(at[1]);
    this.log.append(h('div', {
      class: `${cls} ${target ? 'link' : ''}`, title: target ? `Open ${target}` : null,
      onclick: target ? () => { if (!String(getSelection())) this.openAt(target, Number(at[2]), Number(at[3] || 1)); } : null,
    }, spans ? styledLine(line, spans, app.theme) : line));
    this.logLines = (this.logLines || 0) + 1;
    if (this.logLines > 4000) { this.log.firstChild?.remove(); this.logLines--; }
    if (stick) this.log.scrollTop = this.log.scrollHeight;
  }

  /** The project file a compiler's [path] names (absolute, or relative to some folder). */
  fileOf(path) {
    const base = this.project ? `${this.project.path}/` : null;
    const p = (base && path.startsWith(base) ? path.slice(base.length) : path).replace(/^(\.\.?\/)+/, '');
    return this.entries.find((e) => !e.dir && e.path === p)?.path || null;
  }

  logMenu(ev) {
    const selection = String(getSelection() || '');
    menu(ev.clientX, ev.clientY, [
      { label: 'Copy', icon: 'copy', hint: 'Ctrl+C', disabled: !selection || !this.log.contains(getSelection().anchorNode), onClick: () => copyText(selection, null) },
      { label: 'Copy all output', icon: 'copy', disabled: !this.log.childElementCount, onClick: () => copyText(this.log.innerText, 'Output copied') },
      'sep',
      { label: 'Clear output', icon: 'delete', onClick: () => this.clearLog() },
    ]);
  }

  problemsMenu(ev) {
    const row = ev.target.closest('.problem');
    const p = row && this.problemList?.[[...this.problemsEl.children].indexOf(row)];
    const line = (x) => `${x.path ? `${x.path}${x.line ? `:${x.line}${x.column ? `:${x.column}` : ''}` : ''}: ` : ''}${x.severity}: ${x.message}`;
    menu(ev.clientX, ev.clientY, [
      p?.path ? { label: 'Go to problem', icon: 'jump', onClick: () => row.click() } : null,
      p ? { label: 'Copy', icon: 'copy', onClick: () => copyText(line(p), 'Problem copied') } : null,
      p ? { label: 'Copy message', icon: 'copy', onClick: () => copyText(p.message, 'Message copied') } : null,
      'sep',
      { label: 'Copy all problems', icon: 'copy', disabled: !this.problemList?.length, onClick: () => copyText(this.problemList.map(line).join('\n'), 'Problems copied') },
    ]);
  }

  addProblem(d) { this.buildProblems.push(d); this.renderProblems(); }

  renderProblems() {
    const live = [...this.diagnostics.entries()].flatMap(([path, items]) => items.map((d) => ({
      severity: d.severity === 'hint' || d.severity === 'info' ? 'note' : d.severity, message: d.message, path, line: d.range.start.line + 1, column: d.range.start.ch + 1, live: true,
    })));
    const seen = new Set(live.map((p) => `${p.path}:${p.line}:${p.message}`));
    const all = [...this.buildProblems.filter((p) => !seen.has(`${p.path}:${p.line}:${p.message}`)), ...live];
    const errors = all.filter((p) => p.severity === 'error').length;
    const warnings = all.filter((p) => p.severity === 'warning').length;
    this.problemCount.childNodes[1].textContent = String(errors);
    this.problemCount.childNodes[3].textContent = String(warnings);
    this.problemTotal = all.length;
    this.problemList = all;
    fill(this.problemsEl, ...(all.length ? all.map((p) => h('div', {
      class: `problem ${p.severity}`,
      onclick: () => { if (p.path) this.openAt(p.path, p.line || 1, p.column || 1); },
    }, icon(p.severity === 'error' ? 'error' : p.severity === 'warning' ? 'warning' : 'info', 'i s'),
    h('span', null, p.message), p.path ? h('span', { class: 'where' }, `${p.path}${p.line ? `:${p.line}` : ''}`) : null))
      : [h('div', { class: 'empty' }, 'No problems')]));
    this.renderPanelTabs();
  }

  // ---- panel and terminals
  renderPanelTabs() {
    const tab = (id, label, extra) => h('button', { class: `ptab ${this.panelTab === id ? 'active' : ''}`, onclick: () => this.showPanel(id) }, label, extra);
    fill(this.panelTabs, 
      tab('output', 'Output'),
      tab('problems', 'Problems', this.problemTotal ? h('span', { class: 'count' }, String(this.problemTotal)) : null),
      ...this.terminals.map((t) => {
        const el = tab(t.id, h('span', { style: { display: 'inline-flex', alignItems: 'center', gap: '4px' } }, icon('terminal', 'i s'), t.title),
          h('span', { class: 'x', title: 'Close terminal', onclick: (e) => { e.stopPropagation(); this.closeTerminal(t); } }, icon('close', 'i s')));
        el.addEventListener('contextmenu', (e) => {
          if (e.shiftKey) return;
          e.preventDefault();
          menu(e.clientX, e.clientY, [
            { label: 'New terminal', icon: 'add', onClick: () => this.newTerminal() },
            'sep',
            { label: 'Close terminal', icon: 'close', onClick: () => this.closeTerminal(t) },
            { label: 'Close other terminals', disabled: this.terminals.length < 2, onClick: () => this.terminals.filter((x) => x !== t).forEach((x) => this.closeTerminal(x)) },
          ]);
        });
        return el;
      }),
      iconButton('add', 'New terminal', () => this.newTerminal()),
      h('div', { class: 'spacer' }),
      this.panelTab === 'output' ? iconButton('delete', 'Clear output', () => this.clearLog()) : null,
      iconButton('down', 'Hide panel', () => this.togglePanel(false)));
    this.updateRail();
    this.log.style.display = this.panelTab === 'output' ? '' : 'none';
    this.problemsEl.style.display = this.panelTab === 'problems' ? '' : 'none';
    for (const t of this.terminals) t.host.style.display = this.panelTab === t.id ? '' : 'none';
  }

  showPanel(id) {
    this.panel.classList.remove('hidden');
    if (isNarrow()) this.hideSide();
    this.panelTab = id;
    this.renderPanelTabs();
    const t = this.terminals.find((x) => x.id === id);
    if (t) { t.view.refit(); t.view.focus(); }
  }

  /** A terminal in the project folder, or in its folder [dir]. */
  async newTerminal(dir) {
    try {
      const { id, title } = await api('/api/terminals', { method: 'POST', body: { project: this.key, dir: dir || undefined, rows: 24, cols: 100 } });
      this.attachTerminal(id, title, true);
    } catch (e) { toast(e.message, 'err'); }
  }

  attachTerminal(id, title, show) {
    if (this.terminals.some((t) => t.id === id)) { if (show) this.showPanel(id); return; }
    const host = h('div', { class: 'term-host', style: { display: 'none' } });
    this.panelBody.append(host);
    const t = { id, title, host };
    this.terminals.push(t);
    if (show) { this.panelTab = id; this.panel.classList.remove('hidden'); if (isNarrow()) this.hideSide(); }
    this.renderPanelTabs();
    t.view = new TerminalView(host, id, app.theme, {
      menuItems: () => [
        { label: 'New terminal', icon: 'add', onClick: () => this.newTerminal() },
        { label: 'Close terminal', icon: 'close', onClick: () => this.closeTerminal(t) },
      ],
    });
    if (show) setTimeout(() => { t.view.refit(); t.view.focus(); }, 0);
  }

  closeTerminal(t) {
    t.view.dispose();
    t.host.remove();
    this.terminals = this.terminals.filter((x) => x !== t);
    api('/api/terminals/close', { method: 'POST', body: { id: t.id } }).catch(() => {});
    if (this.panelTab === t.id) this.panelTab = 'output';
    this.renderPanelTabs();
  }

  // ---- keys and lifecycle
  onKey(e) {
    if (document.querySelector('.scrim')) return; // a dialog is open
    const mod = e.ctrlKey || e.metaKey;
    const shift = mod && e.shiftKey && !e.altKey;
    const plain = mod && !e.shiftKey && !e.altKey;
    const run = {
      KeyB: () => this.build(false), KeyF: () => this.showSide('search'), KeyE: () => this.showSide('files'),
      KeyG: () => this.gitPanel && this.showSide('git'), KeyP: () => this.palette('>'), Backquote: () => this.newTerminal(),
    };
    let action = null;
    if (shift) action = run[e.code];
    else if (e.key === 'F1') action = () => this.palette('>');
    else if (e.key === 'F5' && !mod) action = () => this.build(true);
    else if (plain && e.key === 's') action = () => this.save();
    else if (plain && e.key === 'p') action = () => this.palette();
    else if (plain && e.code === 'Backquote') action = () => this.togglePanel();
    else if (e.altKey && !mod && e.key === 'w' && this.active) action = () => this.closeTab(this.active);
    if (action) { e.preventDefault(); e.stopPropagation(); action(); }
  }

  setTheme(theme) {
    for (const t of this.tabs) t.editor.setTheme(theme);
    for (const t of this.terminals) t.view.setTheme(theme);
    this.updatePrefsItem();
  }

  updatePrefsItem() {
    const t = app.theme;
    fill(this.prefsEl, icon('settings', 'i s'), `${Math.round(t.fontSize || 13)} px · Spaces: ${this.project?.tabWidth || t.tabWidth || 4}${t.uiScale && t.uiScale !== 100 ? ` · ${t.uiScale}%` : ''}`);
  }

  dispose() {
    this.disposed = true;
    for (const t of [this.treeTimer, this.reloadTimer, this.gitTimer]) clearTimeout(t);
    document.querySelector('.quick')?.remove();
    this.offs.forEach((off) => off());
    removeEventListener('keydown', this.keys, true);
    removeEventListener('beforeunload', this.beforeUnload);
    for (const [type, fn] of this.windowListeners || []) window.removeEventListener(type, fn);
    for (const t of this.tabs) { clearTimeout(t.autoSave); t.editor.destroy(); }
    for (const t of this.terminals) t.view.dispose(); // the shells keep running on the phone (see leaveWorkspace)
    this.screen?.dispose();
  }
}
