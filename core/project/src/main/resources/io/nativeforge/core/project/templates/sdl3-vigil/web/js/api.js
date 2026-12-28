// Talks to the phone. Every request goes to where the page came from; the cookie is out of reach of scripts.

let guard = "";
let onLoggedOut = () => {};

export class Refusal extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

async function ask(path, options = {}) {
  const response = await fetch(path, { cache: "no-store", credentials: "same-origin", redirect: "error", ...options });
  if (response.ok) return response;
  const message = await response.text();
  if (response.status === 401) onLoggedOut();
  throw new Refusal(response.status, message);
}

async function post(path, fields = {}) {
  const headers = { "X-Vigil": "1", "X-Vigil-Guard": guard, "Content-Type": "application/x-www-form-urlencoded" };
  return ask(path, { method: "POST", headers, body: new URLSearchParams(fields) });
}

export function whenLoggedOut(action) {
  onLoggedOut = action;
}

/** True when this browser is still logged in from before. */
export async function resume() {
  try {
    guard = (await getJson("/api/session")).guard;
    return true;
  } catch (problem) {
    if (problem.status === 401) return false;
    throw problem;
  }
}

export async function login(code, trust) {
  const response = await post("/api/login", trust ? { code, trust: 1 } : { code });
  guard = (await response.json()).guard;
}

export const getJson = async (path) => (await ask(path)).json();

/** The newest picture and what was found in it. */
export async function getPicture(view) {
  const response = await ask(`/api/live?view=${view}`);
  return { blob: await response.blob(), detections: JSON.parse(response.headers.get("X-Vigil-Detections") ?? "[]") };
}

export const act = async (path, fields) => void (await post(path, fields));
