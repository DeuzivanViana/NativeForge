// Build output with the compiler's colors: the server parses the escape codes (AnsiText) and
// sends spans; the 16 base colors come from the theme, as in the terminal.
import { h } from './util.js';
import { terminalTheme } from './theme.js';

const NAMES = ['black', 'red', 'green', 'yellow', 'blue', 'magenta', 'cyan', 'white'];
const hex = (n) => n.toString(16).padStart(2, '0');

function color(value, theme) {
  if (typeof value === 'string') return /^#[0-9A-F]{6}$/i.test(value) ? value : null;
  if (typeof value !== 'number') return null;
  if (value < 16) {
    const name = NAMES[value % 8];
    return terminalTheme(theme)[value < 8 ? name : `bright${name[0].toUpperCase()}${name.slice(1)}`];
  }
  if (value >= 232) return `#${hex(8 + (value - 232) * 10).repeat(3)}`;
  const level = (n) => (n ? 55 + n * 40 : 0);
  const n = value - 16;
  return `#${hex(level(Math.floor(n / 36)))}${hex(level(Math.floor(n / 6) % 6))}${hex(level(n % 6))}`;
}

/** The pieces of [line], each with the style of its span. */
export function styledLine(line, spans, theme) {
  const out = [];
  let at = 0;
  for (const s of spans) {
    if (s.s > at) out.push(line.slice(at, s.s));
    let fg = color(s.fg, theme);
    let bg = color(s.bg, theme);
    if (s.x) [fg, bg] = [bg || 'var(--bg)', fg || 'var(--text)'];
    out.push(h('span', {
      style: {
        color: fg || '', background: bg || '', fontWeight: s.b ? '600' : '', fontStyle: s.i ? 'italic' : '', opacity: s.d ? '.65' : '', textDecoration: s.u ? 'underline' : '',
      },
    }, line.slice(s.s, s.e)));
    at = s.e;
  }
  if (at < line.length) out.push(line.slice(at));
  return out;
}
