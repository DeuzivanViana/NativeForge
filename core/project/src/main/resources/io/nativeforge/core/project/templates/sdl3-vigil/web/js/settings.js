// Everything that can be changed from here. Pairing and access stay on the phone, in the hands of whoever holds it.

import { act } from "./api.js";
import { card, choice, el } from "./dom.js";
import { KINDS } from "./format.js";

const ANALYSTS = [[0, "Automatic"], [1, "Phone only"]];
const STREAMS = [[0, "Light, 160 × 120"], [1, "Standard, 320 × 240"], [2, "Sharp, 640 × 480"]];
const VIDEOS = [[0, "480p"], [1, "720p"], [2, "1080p"]];
const SENSITIVITIES = [[0, "Low"], [1, "Normal"], [2, "High"], [3, "Max"]];
const LIMITS = [256, 512, 1024, 2048, 4096, 8192];

export function createSettings(refresh) {
  const root = el("div", { className: "columns" });
  const problem = el("p", { className: "problem", role: "alert" });
  let drawn = "";

  async function change(fields) {
    problem.textContent = "";
    try {
      await act("/api/settings", fields);
      await refresh();
    } catch (failure) {
      problem.textContent = failure.message;
    }
  }

  const setting = (name, hint, control) => el("div", { className: "setting" }, el("h2", {}, name), hint ? el("p", { className: "muted" }, hint) : null, control);

  function draw(settings) {
    const kinds = KINDS.map(([, name, bit]) => el("label", { className: "check" },
      el("input", { type: "checkbox", checked: (settings.kinds & bit) !== 0, onchange: () => change({ kinds: settings.kinds ^ bit }) }), name));
    const quiet = el("output", {}, `${settings.quiet} s`);
    root.replaceChildren(
      card("", setting("Record", "What starts a recording.", el("div", { className: "setting" }, kinds)),
        setting("Sensitivity", "High sees smaller and weaker movement. Max also records faint shadows, so expect many more recordings.",
          choice(SENSITIVITIES, settings.sensitivity, (sensitivity) => change({ sensitivity }))),
        setting("Stop after", "How long it has to be quiet before a recording ends.", el("div", { className: "row" },
          el("input", { type: "range", min: 2, max: 60, value: settings.quiet, "aria-label": "Seconds of quiet",
            oninput: (event) => { quiet.textContent = `${event.target.value} s`; }, onchange: (event) => change({ quiet: event.target.value }) }), quiet))),
      card("", setting("Who looks at the pictures", "Automatic: the ESP32 while it answers, the phone the rest of the time. Both work the same way.",
        choice(ANALYSTS, settings.analysis, (analysis) => change({ analysis }))),
      setting("Analysed pictures", "Small ones are quick. Sharp ones show people further away. An ESP32 needs PSRAM for them; others get Standard.",
        choice(STREAMS, settings.stream, (stream) => change({ stream }))),
      setting("Recorded video", "", choice(VIDEOS, settings.video, (video) => change({ video }))),
      setting("Camera", "", choice([[false, "Back"], [true, "Front"]], settings.front, (front) => change({ front: Number(front) }))),
      setting("Space for recordings", "The oldest ones make room for new ones.", el("select", { "aria-label": "Space", onchange: (event) => change({ storage: event.target.value }) },
        LIMITS.map((size) => el("option", { value: size, selected: size === settings.storage }, size < 1024 ? `${size} MB` : `${size / 1024} GB`)))),
      problem));
  }

  return {
    root,
    update({ settings }) {
      const current = JSON.stringify(settings);
      if (current === drawn) return;
      drawn = current;
      draw(settings);
    },
  };
}
