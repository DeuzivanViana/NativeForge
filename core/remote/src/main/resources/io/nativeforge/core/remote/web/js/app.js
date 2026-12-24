// NativeForge in the browser: pairing, connection and routing between the projects (home.js)
// and one project's workspace (workspace.js). Everything runs on the phone; this page is the UI.
import { api, Channel, setUnauthorizedHandler } from './api.js';
import { h, fill, icon } from './util.js';
import { applyPalette } from './theme.js';
import { effectiveTheme, onPrefsChange } from './settings.js';
import { app, root, showSettings } from './state.js';
import { showHome } from './home.js';
import { Workspace } from './workspace.js';

setUnauthorizedHandler(() => { if (app.channel) { app.channel.close(); app.channel = null; } showPairing(); });

function applyTheme() {
  if (!app.phoneTheme) return;
  app.theme = effectiveTheme(app.phoneTheme);
  applyPalette(app.theme);
  app.workspace?.setTheme(app.theme);
}
onPrefsChange(applyTheme);

addEventListener('keydown', (e) => {
  if ((e.ctrlKey || e.metaKey) && !e.shiftKey && !e.altKey && e.key === ',' && app.phoneTheme && !document.querySelector('.scrim')) {
    e.preventDefault();
    showSettings();
  }
});

start();

async function start() {
  const pairCode = new URLSearchParams(location.hash.slice(1)).get('pair');
  if (pairCode) history.replaceState(null, '', location.pathname); // keep the code out of history
  let hello;
  try { hello = await api('/api/hello'); } catch (e) { return fatal(e.message); }
  app.device = hello.device;
  if (!hello.authenticated) return showPairing(pairCode, hello);
  await boot();
}

function fatal(message) {
  fill(root, h('div', { class: 'pair' }, h('div', { class: 'logo' }, icon('code'), 'NativeForge'), h('h1', null, 'Not connected'), h('p', null, message),
    h('button', { class: 'btn primary', onclick: () => location.reload() }, 'Retry')));
}

// ------------------------------------------------------------------ pairing

function showPairing(prefill, hello) {
  app.workspace?.dispose();
  app.workspace = null;
  const input = h('input', { class: 'field code', maxLength: 9, autocomplete: 'one-time-code', spellcheck: false, placeholder: 'XXXX-XXXX', 'aria-label': 'Pairing code' });
  const error = h('div', { class: 'error-text' });
  const submit = h('button', { class: 'btn primary', style: { width: '100%', justifyContent: 'center', marginTop: '12px', height: '36px' } }, 'Connect');
  const go = async () => {
    const code = input.value.replace(/[^0-9a-z]/gi, '');
    if (code.length < 8) { error.textContent = 'Type the 8-character code shown in the app.'; return; }
    submit.disabled = true;
    error.textContent = '';
    try {
      await api('/api/pair', { method: 'POST', body: { code } });
      await boot();
    } catch (e) {
      error.textContent = e.message;
      submit.disabled = false;
      input.select();
    }
  };
  input.addEventListener('input', () => {
    const raw = input.value.toUpperCase().replace(/[^0-9A-Z]/g, '').slice(0, 8);
    input.value = raw.length > 4 ? `${raw.slice(0, 4)}-${raw.slice(4)}` : raw;
  });
  input.addEventListener('keydown', (e) => { if (e.key === 'Enter') go(); });
  submit.onclick = go;
  fill(root, h('div', { class: 'pair' },
    h('div', { class: 'logo' }, icon('code'), 'NativeForge', hello?.device ? h('span', { class: 'sub', style: { marginLeft: 'auto' } }, hello.device) : null),
    h('h1', null, 'Pair this browser'),
    h('ol', null,
      h('li', null, 'On the phone, open NativeForge › Remote access.'),
      h('li', null, 'Check that the certificate fingerprint your browser shows matches the one in the app.'),
      h('li', null, 'Type the pairing code below. Each code works once and expires after 5 minutes.')),
    input, submit, error,
    h('p', { style: { fontSize: '12px', marginTop: '12px' } }, 'The phone does the work: files, builds and terminals stay on the device. This browser stays signed in for 30 days unless you revoke it in the app.')));
  if (prefill) { input.value = prefill; input.dispatchEvent(new Event('input')); go(); } else input.focus();
}

// ------------------------------------------------------------------ boot

async function boot() {
  const data = await api('/api/bootstrap');
  app.phoneTheme = data.theme;
  app.projects = data.projects;
  app.templates = data.templates;
  app.icons = data.icons;
  app.colors = data.colors;
  app.git = data.git;
  app.device = data.device;
  app.bootBuild = data.build;
  app.bootTerminals = data.terminals;
  app.intel = data.intel;
  app.screen = data.screen; // the program shown in the browser, if one runs
  applyTheme();
  document.title = `NativeForge · ${app.device}`;
  app.channel?.close();
  const channel = new Channel();
  app.channel = channel;
  channel.on('theme', (m) => { app.phoneTheme = m.theme; applyTheme(); });
  channel.on('open', () => document.querySelector('.offline')?.remove());
  channel.on('screen.start', (m) => { app.screen = { id: m.id, title: m.title, project: m.project }; });
  channel.on('screen.end', (m) => { if (app.screen?.id === m.id) app.screen = null; });
  channel.on('close', () => {
    if (!document.querySelector('.offline')) document.body.append(h('div', { class: 'offline' }, 'Reconnecting to the phone…'));
  });
  channel.connect();
  if (!app.routing) { addEventListener('hashchange', route); app.routing = true; }
  route();
}

function route() {
  const m = location.hash.match(/^#\/p\/(.+)$/);
  if (m) {
    const key = decodeURIComponent(m[1]);
    if (app.workspace?.key === key) return;
    leaveWorkspace();
    app.workspace = new Workspace(key);
  } else {
    leaveWorkspace();
    showHome();
  }
}

/** Closes the open project; the phone ends the programs it runs (reloading the page does not). */
function leaveWorkspace() {
  const workspace = app.workspace;
  if (!workspace) return;
  app.workspace = null;
  workspace.dispose();
  app.channel?.send({ t: 'project.close', project: workspace.key });
  if (app.screen?.project === workspace.key) app.screen = null;
}
