// The source control panel. The phone runs git, with the sign-in saved there; tokens never reach
// this page. See GitApi.kt.
import { api } from './api.js';
import { h, fill, icon, iconButton, toast, confirm, prompt, menu, basename, dirname, ago, copyText, dialog } from './util.js';

const CHANGE = { A: 'success', U: 'success', M: 'warning', D: 'error', R: 'accent', C: 'error' };
const STATES = { MERGING: 'Merging', CONFLICTS: 'Conflicts to resolve' };

export class GitPanel {
  constructor(ws) {
    this.ws = ws;
    this.status = null;
    this.commits = null;
    this.busy = false;
    this.message = h('textarea', { class: 'field', rows: 3, placeholder: 'Commit message', 'aria-label': 'Commit message' });
    this.message.addEventListener('keydown', (e) => { if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') { e.preventDefault(); this.commit(); } });
    this.amend = h('input', { type: 'checkbox', onchange: () => this.amendChanged() });
    this.body = h('div', { class: 'side-scroll' });
    this.tools = h('div', { class: 'side-tools' });
    this.el = h('div', { class: 'side-page' }, h('div', { class: 'side-head' }, 'Source control', h('div', { class: 'spacer' }), this.tools), this.body);
    this.draw();
  }

  get(path, query) { return api(path, { query: { project: this.ws.key, ...query } }); }

  async refresh() {
    if (this.loading) { this.again = true; return; }
    this.loading = true;
    try {
      this.status = await this.get('/api/git');
      this.error = null;
    } catch (e) { this.error = e.message; }
    this.loading = false;
    if (this.ws.disposed) return;
    this.draw();
    this.ws.onGitStatus(this.status);
    if (this.again) { this.again = false; this.refresh(); }
  }

  /** Runs one operation on the phone; true when it worked. */
  async run(op, extra = {}, waiting = null) {
    if (this.busy) return false;
    this.busy = true;
    this.draw();
    if (waiting) toast(waiting);
    let ok = true;
    try {
      const r = await api('/api/git', { method: 'POST', body: { project: this.ws.key, op, ...extra } });
      if (r.message) toast(r.message, 'ok');
    } catch (e) { toast(e.message, 'err'); ok = false; }
    this.busy = false;
    if (!['stage', 'unstage'].includes(op)) { this.commits = null; if (this.historyOpen) this.loadHistory(); }
    await this.refresh();
    return ok;
  }

  draw() {
    const s = this.status;
    fill(this.tools, s?.repository ? [
      iconButton('refresh', 'Refresh', () => this.refresh()),
      iconButton('more', 'More git actions', (e) => this.more(e)),
    ] : null);
    if (!s) { fill(this.body, h('div', { class: 'empty' }, this.error || 'Reading the repository…')); return; }
    if (!s.repository) {
      fill(this.body, h('div', { class: 'empty' }, icon('branch'), h('div', null, 'This project is not a git repository.'),
        h('button', { class: 'btn primary', disabled: this.busy, onclick: () => this.run('init') }, 'Create repository')));
      return;
    }
    const conflicted = s.state !== 'NORMAL';
    const staged = s.staged.length;
    fill(this.body,
      h('div', { class: 'git-branch' },
        h('button', { class: 'btn grow', title: 'Switch branch', onclick: (e) => this.branches(e) }, icon('branch', 'i s'), h('span', { class: 'ellipsis' }, s.branch || 'no branch'), icon('down', 'i s')),
        s.upstream ? h('button', { class: 'btn', title: `Pull from ${s.upstream}`, disabled: this.busy, onclick: () => this.pull() }, icon('arrowDown', 'i s'), String(s.behind)) : null,
        h('button', { class: 'btn', title: s.upstream ? `Push to ${s.upstream}` : 'Push this branch', disabled: this.busy, onclick: () => this.run('push', {}, 'Pushing…') }, icon('up', 'i s'), s.upstream ? String(s.ahead) : 'Push')),
      conflicted ? h('div', { class: 'git-state' }, icon('warning', 'i s'), STATES[s.state] || s.state.toLowerCase().replace(/_/g, ' '),
        h('div', { class: 'spacer' }), h('button', { class: 'btn danger', onclick: async () => { if (await confirm('Abort merge', 'Drop the merge and every change made since it began?', 'Abort merge', true)) this.run('abort'); } }, 'Abort')) : null,
      h('div', { class: 'side-form' }, this.message,
        s.empty ? null : h('label', { class: 'check' }, this.amend, 'Change the last commit'),
        h('button', { class: 'btn primary wide-btn', disabled: this.busy, onclick: () => this.commit() }, icon('check', 'i s'), staged ? `Commit ${staged} staged` : 'Commit all')),
      this.section('Staged', s.staged, true), this.section('Changes', s.unstaged, false),
      !s.total ? h('div', { class: 'side-note' }, 'No changes since the last commit') : null,
      this.history(s));
  }

  section(title, list, staged) {
    if (!list.length) return null;
    const act = (paths) => this.run(staged ? 'unstage' : 'stage', { paths });
    return h('div', null,
      h('div', { class: 'group' }, title, h('span', { class: 'count' }, String(list.length)), h('div', { class: 'spacer' }),
        iconButton(staged ? 'minus' : 'add', staged ? 'Unstage all' : 'Stage all', () => act(staged ? list.map((c) => c.path) : ['.']))),
      list.map((c) => h('div', { class: 'change', title: c.path, onclick: () => this.diff(c.path), oncontextmenu: (e) => { if (e.shiftKey) return; e.preventDefault(); this.changeMenu(e, c, staged); } },
        h('span', { class: 'letter', style: { color: `var(--${CHANGE[c.change] || 'muted'})` } }, c.change),
        h('span', { class: `ellipsis ${c.change === 'D' ? 'gone' : ''}` }, basename(c.path)), h('span', { class: 'p ellipsis' }, dirname(c.path)),
        staged ? null : iconButton('undo', 'Discard changes', (e) => { e.stopPropagation(); this.discard(c.path); }),
        iconButton(staged ? 'minus' : 'add', staged ? 'Unstage' : 'Stage', (e) => { e.stopPropagation(); act([c.path]); }))));
  }

  changeMenu(e, c, staged) {
    menu(e.clientX, e.clientY, [
      { label: 'Show changes', icon: 'format', onClick: () => this.diff(c.path) },
      c.change !== 'D' ? { label: 'Open file', icon: 'file', onClick: () => this.ws.open(c.path) } : null,
      { label: staged ? 'Unstage' : 'Stage', icon: staged ? 'minus' : 'add', onClick: () => this.run(staged ? 'unstage' : 'stage', { paths: [c.path] }) },
      { label: 'Copy path', icon: 'copy', onClick: () => copyText(c.path, 'Path copied') },
      'sep',
      { label: 'Discard changes', icon: 'undo', danger: true, onClick: () => this.discard(c.path) },
    ]);
  }

  more(e) {
    const r = e.currentTarget.getBoundingClientRect();
    menu(r.left, r.bottom + 4, [
      { label: 'Fetch', icon: 'refresh', onClick: () => this.run('fetch', {}, 'Fetching…') },
      { label: 'Pull', icon: 'arrowDown', disabled: !this.status.upstream, onClick: () => this.pull() },
      { label: 'Push', icon: 'up', onClick: () => this.run('push', {}, 'Pushing…') },
      'sep',
      { label: 'New branch', icon: 'branch', onClick: () => this.newBranch() },
      { label: 'Undo last commit', icon: 'undo', disabled: this.status.empty, onClick: async () => {
        if (await confirm('Undo last commit', 'The commit goes away and its changes stay in the files.', 'Undo commit')) this.run('undo');
      } },
    ]);
  }

  async pull() { if (await this.ws.saveAll()) this.run('pull', {}, 'Pulling…'); }

  async discard(path) {
    if (await confirm('Discard changes', `Put ${path} back to its last commit? A new file is deleted. This cannot be undone.`, 'Discard', true)) {
      this.ws.dropEdits(path);
      await this.run('discard', { paths: [path] });
    }
  }

  async commit() {
    const message = this.message.value.trim();
    if (!message) { toast('Write a commit message', 'err'); this.message.focus(); return; }
    if (!await this.ws.saveAll()) return;
    await this.refresh();
    const s = this.status;
    if (!s?.staged.length && s?.unstaged.length && !this.amend.checked && !await this.run('stage', { paths: ['.'] })) return;
    if (await this.run('commit', { message, amend: this.amend.checked })) { this.message.value = ''; this.amend.checked = false; }
  }

  async amendChanged() {
    if (!this.amend.checked || this.message.value.trim()) return;
    try {
      const { commits } = await this.get('/api/git/log', { skip: 0 });
      if (commits[0]) this.message.value = (await this.get('/api/git/commit', { id: commits[0].id })).message.trim();
    } catch { /* the user types it */ }
  }

  async branches(e) {
    const r = e.currentTarget.getBoundingClientRect();
    try {
      const { branches } = await this.get('/api/git/branches');
      const local = new Set(branches.filter((b) => !b.remote).map((b) => b.name));
      const entry = (b) => ({ label: b.name, icon: b.current ? 'check' : 'branch', disabled: b.current, onClick: () => this.checkout(b.name) });
      menu(r.left, r.bottom + 4, [
        { label: 'New branch', icon: 'add', onClick: () => this.newBranch() }, 'sep',
        ...branches.filter((b) => !b.remote).map(entry), 'sep',
        ...branches.filter((b) => b.remote && !local.has(b.name.slice(b.name.indexOf('/') + 1))).slice(0, 100).map(entry),
      ]);
    } catch (err) { toast(err.message, 'err'); }
  }

  async checkout(name) { if (await this.ws.saveAll()) this.run('checkout', { name }); }

  async newBranch() {
    const name = await prompt('New branch', { label: `From ${this.status.branch}`, placeholder: 'my-feature', ok: 'Create' });
    if (name?.trim()) this.run('branch', { name: name.trim() });
  }

  history(s) {
    if (s.empty) return null;
    return h('div', null,
      h('button', { class: 'group', onclick: () => { this.historyOpen = !this.historyOpen; if (this.historyOpen && !this.commits) this.loadHistory(); this.draw(); } },
        icon(this.historyOpen ? 'down' : 'right', 'i s'), 'History'),
      this.historyOpen ? (this.commits || []).map((c) => h('button', { class: 'commit', title: c.short, onclick: () => this.showCommit(c) },
        h('span', { class: 'ellipsis' }, c.message), h('span', { class: 'p ellipsis' }, `${c.author} · ${ago(c.time)}`))) : null,
      this.historyOpen && this.moreCommits ? h('button', { class: 'btn wide-btn', onclick: () => this.loadHistory(this.commits.length) }, 'Older commits') : null);
  }

  async loadHistory(skip = 0) {
    try {
      const r = await this.get('/api/git/log', { skip });
      this.commits = skip ? [...this.commits, ...r.commits] : r.commits;
      this.moreCommits = r.more;
      this.draw();
    } catch (e) { toast(e.message, 'err'); }
  }

  async showCommit(c) {
    try {
      const d = await this.get('/api/git/commit', { id: c.id });
      await dialog({
        title: `Commit ${c.short}`, wide: true,
        body: (close) => h('div', null, h('p', { class: 'commit-message' }, d.message.trim()), h('p', null, `${c.author} · ${new Date(c.time).toLocaleString()}`),
          d.files.map((f) => h('div', { class: 'change', title: f.path, onclick: () => { close(); this.diff(f.path, c); } },
            h('span', { class: 'letter', style: { color: `var(--${CHANGE[f.change] || 'muted'})` } }, f.change), h('span', { class: 'ellipsis' }, f.path)))),
        actions: [{ label: 'Copy id', onClick: () => copyText(c.id, 'Commit id copied') }, { label: 'Close', primary: true }],
      });
    } catch (e) { toast(e.message, 'err'); }
  }

  async diff(path, commit) {
    try {
      const r = await this.get('/api/git/diff', { path, commit: commit?.id });
      this.ws.openDiff(path, r.text, r.truncated, commit);
    } catch (e) { toast(e.message, 'err'); }
  }
}
