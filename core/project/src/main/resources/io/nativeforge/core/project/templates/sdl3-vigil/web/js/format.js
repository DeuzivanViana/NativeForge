// Numbers and names as people read them.

export const KINDS = [
  ["person", "Person", 8],
  ["motion", "Movement", 4],
  ["light", "Light", 2],
  ["tamper", "Camera covered or turned", 16],
];
const names = Object.fromEntries(KINDS.map(([id, name]) => [id, name]));

export const kindName = (kind) => names[kind] ?? "Nothing";

export const clock = (seconds) => new Date(seconds * 1000).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" });
export const day = (seconds) => new Date(seconds * 1000).toLocaleDateString([], { weekday: "long", day: "numeric", month: "long" });
export const dateTime = (seconds) => new Date(seconds * 1000).toLocaleString([], { dateStyle: "medium", timeStyle: "medium" });

export function bytes(count) {
  if (count < 1024) return `${count} B`;
  const units = ["KB", "MB", "GB"];
  let value = count / 1024;
  let unit = 0;
  for (; value >= 1024 && unit < units.length - 1; unit++) value /= 1024;
  return `${value.toFixed(value < 10 ? 1 : 0)} ${units[unit]}`;
}

export function duration(seconds) {
  const whole = Math.round(seconds);
  if (whole < 60) return `${whole} s`;
  if (whole < 3600) return `${Math.floor(whole / 60)} min ${whole % 60} s`;
  return `${Math.floor(whole / 3600)} h ${Math.floor((whole % 3600) / 60)} min`;
}

export function signalName(dbm) {
  if (dbm >= -60) return `strong (${dbm} dBm)`;
  if (dbm >= -75) return `fair (${dbm} dBm)`;
  return `weak (${dbm} dBm)`;
}
