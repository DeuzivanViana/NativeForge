// Who is logged in, what happened, and the pairing line while the phone allows it.

import { act, getJson } from "./api.js";
import { card, el } from "./dom.js";
import { dateTime, duration } from "./format.js";

const EVERY = 3000; // milliseconds
const TOPICS = { system: "System", alarm: "Alarm", device: "ESP32", security: "Security" };

export function createSecurity() {
  const pairing = card("Pair an ESP32");
  const sessions = card("Browsers with access");
  const journal = card("Journal");
  const root = el("div", { className: "stack" }, el("div", { className: "columns" }, pairing, sessions), journal);
  let open = false;
  let line = null;

  async function refresh() {
    if (!open) return;
    try {
      if (!document.hidden) {
        const [people, entries, desk] = await Promise.all([getJson("/api/sessions"), getJson("/api/journal"), getJson("/api/pairing")]);
        drawSessions(people);
        drawJournal(entries);
        if (desk.line !== line) drawPairing(desk);
      }
    } catch {
      // The header says that the phone does not answer.
    }
    setTimeout(refresh, EVERY);
  }

  function drawPairing(desk) {
    line = desk.line;
    if (!line) {
      pairing.replaceChildren(el("h2", {}, "Pair an ESP32"),
        el("p", { className: "muted" }, "Tap “Pair an ESP32” in the app on the phone. For five minutes, the line to paste into the ESP32's console appears here too."));
      return;
    }
    const copy = el("button", { type: "button", className: "primary", onclick: async () => {
      await navigator.clipboard.writeText(line);
      copy.textContent = "Copied";
    } }, "Copy");
    pairing.replaceChildren(el("h2", {}, "Pair an ESP32"),
      el("p", { className: "muted" }, `Connect the ESP32 with a USB cable, open the Serial Monitor at 115200 baud, and paste this line. It is secret, and is shown for ${duration(desk.secondsLeft)} more.`),
      el("code", {}, line), copy);
  }

  function drawSessions(people) {
    sessions.replaceChildren(el("h2", {}, "Browsers with access"),
      el("table", {}, people.map((person) => el("tr", {}, el("td", {}, person.address, person.current ? " (this one)" : ""),
        el("td", { className: "muted" }, person.trusted ? "Remembered" : "Until it is idle"), el("td", { className: "time" }, dateTime(person.lastUsed))))),
      el("div", { className: "row" }, el("button", { type: "button", onclick: () => leave("/api/logout") }, "Log out"),
        el("button", { type: "button", className: "danger", onclick: () => leave("/api/logout-all") }, "Log out every browser")));
  }

  async function leave(path) {
    await act(path);
    location.reload();
  }

  function drawJournal(entries) {
    journal.replaceChildren(el("h2", {}, "Journal"), el("div", { className: "scroll" }, el("table", {}, entries.map((entry) =>
      el("tr", {}, el("td", { className: "time" }, dateTime(entry.time)), el("td", {}, TOPICS[entry.topic]), el("td", {}, entry.text))))));
  }

  return {
    root,
    show() {
      open = true;
      refresh();
    },
    hide() {
      open = false;
    },
  };
}
