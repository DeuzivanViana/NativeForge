// The picture of now, as the camera or as the ESP32 sees it.

import { getPicture } from "./api.js";
import { card, choice, el, facts, svg } from "./dom.js";
import { duration, kindName, signalName } from "./format.js";

const PAUSE = 60; // milliseconds between two pictures

export function createLive() {
  let view = "color";
  let open = false;
  let shown = "";

  const picture = el("img", { alt: "Live picture" });
  const boxes = svg("svg", { viewBox: "0 0 1000 1000", preserveAspectRatio: "none" });
  const tags = el("div");
  const frame = el("div", { className: "frame", hidden: true }, picture, boxes, tags);
  const message = el("p", { className: "message" }, "Waiting for the camera…");
  const record = el("span", { className: "record", hidden: true }, "Recording");
  const switcher = el("div");
  const now = card("Now");
  const device = card("Who is looking");
  const root = el("div", { className: "live" },
    el("div", { className: "card" }, el("div", { className: "row spread" }, switcher),
      el("div", { className: "stage" }, frame, message, record)),
    el("div", { className: "columns" }, now, device));

  function drawSwitcher() {
    switcher.replaceChildren(choice([["color", "Camera"], ["sensor", "What is analysed"]], view, (chosen) => {
      view = chosen;
      drawSwitcher();
    }));
  }

  async function refresh() {
    if (!open) return;
    try {
      if (!document.hidden) {
        const wanted = view;
        const { blob, detections } = await getPicture(wanted);
        const url = URL.createObjectURL(blob);
        URL.revokeObjectURL(shown);
        shown = picture.src = url;
        await picture.decode();
        drawBoxes(detections);
        frame.classList.toggle("sensor", wanted === "sensor");
        frame.classList.toggle("tall", wanted === "sensor" && picture.naturalHeight > picture.naturalWidth);
        frame.hidden = false;
        message.hidden = true;
      }
    } catch {
      frame.hidden = true;
      message.hidden = false;
    }
    setTimeout(refresh, frame.hidden ? 1000 : PAUSE);
  }

  function drawBoxes(detections) {
    boxes.replaceChildren(...detections.map((found) =>
      svg("rect", { class: `box stroke-${found.kind}`, x: found.x, y: found.y, width: found.width, height: found.height, rx: 6 })));
    tags.replaceChildren(...detections.map((found) => {
      const tag = el("span", { className: "tag" }, el("span", { className: `kind ${found.kind}` }, `${kindName(found.kind)} ${found.confidence}%`));
      tag.style.left = `${found.x / 10}%`;
      tag.style.top = `${found.y / 10}%`;
      return tag;
    }));
  }

  function update(status) {
    const { verdict, settings } = status;
    record.hidden = !status.recording;
    const event = verdict.alarm
      ? el("span", { className: `kind ${verdict.kind}` }, `${kindName(verdict.kind)}, ${verdict.confidence}%`)
      : verdict.learning ? "Learning the scene" : "Quiet";
    now.replaceChildren(el("h2", {}, "Now"), facts([
      ["State", !status.cameraWorks ? "Camera off" : settings.armed ? "Armed" : "Watching, not recording"],
      ["Event", event],
      ["Differs from empty", `${(verdict.activity / 10).toFixed(1)}%`],
      ["Recordings", String(status.clips)],
    ]));
    device.replaceChildren(el("h2", {}, "Who is looking"), facts(status.byDevice && status.device.connected ? [
      ["Analysis by", status.device.name],
      ["Connected for", duration(status.time - status.device.since)],
      ["Wi-Fi", signalName(status.device.signal)],
      ["Heat sensor", { none: "not connected", nothing: "nothing warm", body: "somebody warm" }[status.device.heat]],
    ] : [
      ["Analysis by", "the phone"],
      ["ESP32", status.paired ? "paired, not connected" : "not paired"],
    ]));
  }

  drawSwitcher();
  return {
    root,
    update,
    show() {
      open = true;
      refresh();
    },
    hide() {
      open = false;
    },
  };
}
