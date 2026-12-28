// Builds the page. Text only ever goes in as text, so nothing the phone or a device sent can become part of the page's code.

const SVG = "http://www.w3.org/2000/svg";

function fill(element, properties, children) {
  for (const [name, value] of Object.entries(properties)) {
    if (name.startsWith("on")) element.addEventListener(name.slice(2), value);
    else if (name in element && !(element instanceof SVGElement) && name !== "list") element[name] = value;
    else element.setAttribute(name, value);
  }
  element.append(...children.flat(Infinity).filter((child) => child !== null && child !== undefined));
  return element;
}

export const el = (tag, properties = {}, ...children) => fill(document.createElement(tag), properties, children);
export const svg = (tag, properties = {}, ...children) => fill(document.createElementNS(SVG, tag), properties, children);
export const byId = (id) => document.getElementById(id);

/** Rows of a name and its value. */
export const facts = (rows) => el("dl", { className: "facts" }, rows.map(([name, value]) => [el("dt", {}, name), el("dd", {}, value)]));

export const card = (title, ...children) => el("section", { className: "card" }, title ? el("h2", {}, title) : null, ...children);

/** A row of buttons, one of them chosen. */
export function choice(options, chosen, onChoose) {
  return el("div", { className: "segmented", role: "group" }, options.map(([value, label]) =>
    el("button", { type: "button", "aria-pressed": String(value === chosen), onclick: () => onChoose(value) }, label)));
}
