// The recordings, and the window that plays one.

import { act, getJson } from "./api.js";
import { byId, el } from "./dom.js";
import { bytes, clock, day, duration, kindName } from "./format.js";

const KINDS = ["all", "person", "motion", "light", "tamper"];

export function createRecordings() {
  const count = el("span", { className: "muted" });
  const filter = el("select", { "aria-label": "Kind", onchange: draw }, KINDS.map((kind) => el("option", { value: kind }, kind === "all" ? "Everything" : kindName(kind))));
  const list = el("div", { className: "columns" });
  const root = el("div", { className: "card" }, el("div", { className: "row spread" }, el("div", { className: "row" }, filter, count),
    el("button", { type: "button", className: "danger", onclick: clear }, "Delete all")), list);
  let clips = [];
  let version = "";

  async function load() {
    clips = await getJson("/api/clips");
    draw();
  }

  async function clear() {
    if (!(await confirm("Delete every recording from the phone? This cannot be undone."))) return;
    await act("/api/clear-clips");
    await load();
  }

  async function remove(clip) {
    if (!(await confirm("Delete this recording from the phone? This cannot be undone."))) return;
    await act(`/api/clips/${clip.id}/delete`);
    await load();
  }

  function draw() {
    const wanted = clips.filter((clip) => filter.value === "all" || clip.kind === filter.value);
    count.textContent = `${wanted.length} of ${clips.length}`;
    list.className = "";
    if (wanted.length === 0) {
      list.replaceChildren(el("p", { className: "empty" }, clips.length === 0 ? "Nothing was recorded yet." : "Nothing of this kind."));
      return;
    }
    const days = new Map();
    for (const clip of wanted) {
      const name = day(clip.time);
      days.set(name, [...(days.get(name) ?? []), clip]);
    }
    list.replaceChildren(...[...days].flatMap(([name, items]) => [el("p", { className: "day" }, name), el("div", { className: "clips" }, items.map(tile))]));
  }

  const tile = (clip) => el("button", { type: "button", className: "clip", onclick: () => play(clip) },
    el("img", { src: `/api/clips/${clip.id}/picture`, alt: "", loading: "lazy" }),
    el("span", { className: "about" }, el("span", { className: `kind ${clip.kind}` }, `${kindName(clip.kind)} ${clip.confidence}%`),
      el("span", { className: "muted" }, `${clock(clip.time)}${clip.size > 0 ? `, ${duration(clip.duration / 1000)}` : ", picture only"}`)));

  function play(clip) {
    const media = clip.size > 0
      ? el("video", { src: `/api/clips/${clip.id}/video`, controls: true, autoplay: true, muted: true, playsInline: true })
      : el("img", { src: `/api/clips/${clip.id}/picture`, alt: "Picture of the event" });
    const close = () => dialog().close();
    open(el("div", { className: "content" }, media,
      el("div", { className: "row spread" },
        el("div", {}, el("strong", { className: `kind ${clip.kind}` }, `${kindName(clip.kind)}, ${clip.confidence}% sure`),
          el("p", { className: "muted" }, `${day(clip.time)}, ${clock(clip.time)}${clip.size > 0 ? `, ${bytes(clip.size)}` : ""}${clip.interrupted ? ", cut short" : ""}`)),
        el("div", { className: "row" },
          clip.size > 0 ? el("button", { type: "button", onclick: () => download(clip) }, "Download") : null,
          el("button", { type: "button", className: "danger", onclick: () => remove(clip) }, "Delete"),
          el("button", { type: "button", className: "primary", onclick: close }, "Close")))));
  }

  return {
    root,
    // Loads the list again only when it changed.
    update(status) {
      const current = `${status.clips} ${status.newestClip}`;
      if (current === version) return;
      version = current;
      load().catch(() => { version = ""; });
    },
  };
}

const dialog = () => byId("player");

function open(content) {
  const window = dialog();
  window.replaceChildren(content);
  // Playing ends with the window.
  window.onclose = () => window.replaceChildren();
  if (!window.open) window.showModal();
}

function download(clip) {
  el("a", { href: `/api/clips/${clip.id}/video?download=1`, download: `vigil-${clip.id}.mp4` }).click();
}

/** Asks inside the page. */
export function confirm(question) {
  return new Promise((resolve) => {
    let answer = false;
    const decide = (value) => () => {
      answer = value;
      dialog().close();
    };
    open(el("div", { className: "content" }, el("p", {}, question), el("div", { className: "row" },
      el("button", { type: "button", className: "danger", onclick: decide(true) }, "Yes"),
      el("button", { type: "button", className: "primary", onclick: decide(false) }, "Cancel"))));
    dialog().onclose = () => {
      dialog().replaceChildren();
      resolve(answer);
    };
  });
}
