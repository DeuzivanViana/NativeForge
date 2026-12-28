// Starts the panel: the login, the sections, and one question per second about how things are.

import { act, getJson, login, resume, whenLoggedOut } from "./api.js";
import { createAnalysis } from "./analysis.js";
import { byId, el } from "./dom.js";
import { createLive } from "./live.js";
import { createRecordings } from "./recordings.js";
import { createSecurity } from "./security.js";
import { createSettings } from "./settings.js";

const EVERY = 1000; // milliseconds

// Each section has a root, and may have show(), hide() and update(status).
const sections = [
  ["live", "Live", createLive()],
  ["recordings", "Recordings", createRecordings()],
  ["analysis", "Analysis", createAnalysis()],
  ["settings", "Settings", createSettings(refresh)],
  ["security", "Security", createSecurity()],
];
let current = null;
let status = null;
let polling = false;

function open(id) {
  const [name, , section] = sections.find(([key]) => key === id) ?? sections[0];
  if (section === current) return;
  current?.hide?.();
  current = section;
  byId("view").replaceChildren(section.root);
  for (const tab of byId("tabs").children) tab.setAttribute("aria-current", tab.dataset.id === name ? "page" : "false");
  if (status) section.update?.(status);
  section.show?.();
}

async function refresh() {
  status = await getJson("/api/status");
  const { armed } = status.settings;
  const arm = byId("arm");
  arm.textContent = armed ? "Armed" : "Disarmed";
  arm.title = armed ? "Stop recording events" : "Record events again";
  arm.classList.toggle("on", armed);
  document.title = status.recording ? "● Recording · Vigil" : "Vigil";
  current.update?.(status);
}

async function poll() {
  if (!polling) return;
  try {
    if (!document.hidden) await refresh();
    byId("offline").hidden = true;
  } catch {
    byId("offline").hidden = !polling;
  }
  setTimeout(poll, EVERY);
}

function showPanel() {
  byId("login").hidden = true;
  byId("panel").hidden = false;
  open(location.hash.slice(1));
  if (polling) return;
  polling = true;
  poll();
}

function showLogin() {
  polling = false;
  current?.hide?.();
  current = null;
  byId("panel").hidden = true;
  byId("login").hidden = false;
  byId("login-code").focus();
}

async function submitCode(event) {
  event.preventDefault();
  const form = event.target;
  const problem = byId("login-problem");
  problem.textContent = "";
  try {
    await login(form.code.value, form.trust.checked);
    showPanel();
  } catch (failure) {
    problem.textContent = failure.status ? failure.message : "The phone does not answer.";
  }
  form.code.value = "";
}

byId("tabs").append(...sections.map(([id, name]) =>
  el("button", { type: "button", onclick: () => { location.hash = id; }, "data-id": id }, name)));
byId("arm").addEventListener("click", () => act("/api/settings", { armed: status?.settings.armed ? 0 : 1 }).then(refresh).catch(() => {}));
byId("login-form").addEventListener("submit", submitCode);
window.addEventListener("hashchange", () => polling && open(location.hash.slice(1)));
whenLoggedOut(showLogin);

if (await resume().catch(() => false)) showPanel();
else showLogin();
