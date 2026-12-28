// The technical side: how the analysis performs, and when and where something moved.

import { getJson } from "./api.js";
import { card, el, facts, svg } from "./dom.js";
import { bytes, clock, duration, KINDS, kindName } from "./format.js";

const EVERY = 2000; // milliseconds
const HEIGHT = 210, LEFT = 44, RIGHT = 8, TOP = 10, LANE = 168, BASE = 156;
const HEAT_STEPS = 5;

export function createAnalysis() {
  const tiles = el("div", { className: "tiles" });
  const chart = el("div", { className: "chart" });
  const heat = el("div");
  const table = el("div", { className: "scroll" });
  const scene = card("Scene and link");
  const legend = el("div", { className: "row" }, KINDS.map(([id, name]) => el("span", { className: `kind ${id}` }, name)));
  const root = el("div", { className: "stack" }, tiles,
    card("How much of the picture differs from the empty scene", chart, legend, el("details", {}, el("summary", {}, "As a table"), table)),
    el("div", { className: "columns" }, card("Where people and things moved", heat), scene));
  let open = false;

  async function refresh() {
    if (!open) return;
    try {
      if (!document.hidden) draw(await getJson("/api/activity"));
    } catch {
      // The header says that the phone does not answer.
    }
    setTimeout(refresh, EVERY);
  }

  function draw(activity) {
    if (!chart.matches(":hover")) drawChart(chart, activity.points);
    drawHeat(heat, activity);
    if (!table.matches(":hover")) drawTable(table, activity.points);
  }

  return {
    root,
    update(status) {
      const tile = (name, value) => el("div", { className: "tile" }, el("p", { className: "muted" }, name), el("p", { className: "value" }, value));
      tiles.replaceChildren(
        tile("Analysed pictures", `${(status.rate / 10).toFixed(1)} per second`),
        tile("Analysis", `${status.analysisTime} ms`),
        tile("There and back", `${status.roundTrip} ms`),
        tile("Watching for", duration(status.time - status.since)));
      const { device, verdict, settings } = status;
      const rows = [
        ["Camera", status.camera || "off"],
        ["Analysed size", `${status.width} × ${status.height}`],
        ["Pictures so far", status.frames.toLocaleString()],
        ["Brightness", `${Math.round(verdict.brightness / 2.55)}%`],
        ["Camera noise", `${(verdict.noise / 10).toFixed(1)} gray levels`],
        ["Recordings", `${bytes(status.storageUsed)} of ${bytes(settings.storage * 1024 * 1024)}`],
      ];
      if (device.connected) {
        rows.push(["ESP32", `${device.name} at ${device.address}`], ["Free memory", bytes(device.freeMemory)],
          ["Largest picture it takes", `${device.mostPixels.toLocaleString()} pixels`], ["Wi-Fi signal", `${device.signal} dBm`]);
      }
      scene.replaceChildren(el("h2", {}, "Scene and link"), facts(rows));
    },
    show() {
      open = true;
      refresh();
    },
    hide() {
      open = false;
    },
  };
}

function drawChart(chart, points) {
  if (points.length < 2) {
    chart.replaceChildren(el("p", { className: "empty" }, "This fills up while the camera is on."));
    return;
  }
  const first = points[0][0], last = points.at(-1)[0];
  const most = Math.max(50, ...points.map(([, activity]) => activity));
  const step = [50, 100, 200, 250].find((size) => most / size <= 4) ?? 250;
  const top = Math.ceil(most / step) * step;
  const width = Math.max(300, chart.clientWidth);
  const x = (time) => LEFT + ((time - first) / (last - first)) * (width - LEFT - RIGHT);
  const y = (activity) => BASE - (activity / top) * (BASE - TOP);

  const drawing = svg("svg", { viewBox: `0 0 ${width} ${HEIGHT}`, role: "img", "aria-label": "Activity over time" });
  for (let level = 0; level <= top; level += step) {
    drawing.append(svg("line", { class: "grid-line", x1: LEFT, x2: width - RIGHT, y1: y(level), y2: y(level) }),
      svg("text", { x: LEFT - 6, y: y(level) + 4, "text-anchor": "end" }, `${level / 10}%`));
  }
  const line = points.map(([time, activity]) => `${x(time).toFixed(1)},${y(activity).toFixed(1)}`).join(" ");
  drawing.append(svg("polygon", { class: "wash", points: `${x(first)},${BASE} ${line} ${x(last)},${BASE}` }), svg("polyline", { class: "series", points: line }));

  // One lane under the line: what each moment was taken for.
  points.forEach(([time, , kind], index) => {
    if (kind === "none") return;
    const end = points[index + 1]?.[0] ?? last;
    drawing.append(svg("rect", { class: `fill-${kind}`, x: x(time), y: LANE, width: Math.max(2, x(end) - x(time)), height: 12 }));
  });
  drawing.append(svg("text", { x: LEFT, y: HEIGHT - 8 }, clock(first / 1000)), svg("text", { x: width - RIGHT, y: HEIGHT - 8, "text-anchor": "end" }, clock(last / 1000)));

  const crosshair = svg("line", { class: "crosshair", y1: TOP, y2: LANE + 12, visibility: "hidden" });
  const tooltip = el("div", { className: "tooltip", hidden: true });
  drawing.append(crosshair);
  chart.onpointermove = (event) => {
    const box = drawing.getBoundingClientRect();
    const at = ((event.clientX - box.left) / box.width) * width;
    const nearest = points.reduce((best, point) => (Math.abs(x(point[0]) - at) < Math.abs(x(best[0]) - at) ? point : best));
    const place = x(nearest[0]);
    crosshair.setAttribute("x1", place);
    crosshair.setAttribute("x2", place);
    crosshair.setAttribute("visibility", "visible");
    tooltip.replaceChildren(el("strong", {}, `${(nearest[1] / 10).toFixed(1)}%`), ` at ${clock(nearest[0] / 1000)}`,
      nearest[2] === "none" ? "" : `, ${kindName(nearest[2])}`);
    tooltip.hidden = false;
    const pixels = (place / width) * box.width;
    tooltip.style.left = `${Math.max(0, Math.min(pixels + 10, box.width - tooltip.offsetWidth))}px`;
  };
  chart.onpointerleave = () => {
    tooltip.hidden = true;
    crosshair.setAttribute("visibility", "hidden");
  };
  chart.replaceChildren(drawing, tooltip);
}

function drawHeat(target, { cells, columns }) {
  const most = Math.max(...cells);
  const level = (count) => (count === 0 ? 0 : Math.max(1, Math.ceil((count / most) * HEAT_STEPS)));
  const scale = el("div", { className: "scale" }, "Never ", [0, 1, 2, 3, 4, 5].map((step) => el("i", { className: `heat-${step}` })), ` ${most.toLocaleString()} pictures`);
  target.replaceChildren(el("div", { className: "heat" }, cells.map((count, index) =>
    el("i", { className: `heat-${level(count)}`, title: `${count.toLocaleString()} pictures, column ${(index % columns) + 1}, row ${Math.floor(index / columns) + 1}` }))),
  most > 0 ? scale : el("p", { className: "muted" }, "Nothing moved yet."));
}

function drawTable(target, points) {
  target.replaceChildren(el("table", {}, el("tr", {}, ["Time", "Differs", "Event"].map((name) => el("th", {}, name))),
    points.filter(([, , kind]) => kind !== "none").slice(-100).reverse().map(([time, activity, kind]) =>
      el("tr", {}, el("td", { className: "time" }, clock(time / 1000)), el("td", {}, `${(activity / 10).toFixed(1)}%`), el("td", {}, kindName(kind))))));
}
