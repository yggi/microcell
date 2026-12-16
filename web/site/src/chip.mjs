// The picture chip's font and colours, read from the firmware's own headers, so the homepage is
// drawn with what cell-phone draws its screens with: the 8x8 VGA font (ppu/font8x8.h), the master
// palette (ppu/ppu.h) and its hues by name (ui/hues.h, "amber", "violet.pale").
import { readFileSync } from 'node:fs';
import { join } from 'node:path';

const PPU = 'lib/microcell_core/src/microcell/ppu';
const UI = 'lib/microcell_core/src/microcell/ui';

/** The font as glyphs by character: 8 rows, a byte a row, bit 0 the leftmost pixel. */
export function readFont(root) {
  const text = readFileSync(join(root, PPU, 'font8x8.h'), 'utf8');
  const first = Number(/FONT_FIRST\s*=\s*(0x[0-9A-Fa-f]+|\d+)/.exec(text)?.[1]);
  const rows = [...text.matchAll(/\{((?:\s*0x[0-9A-Fa-f]{2}\s*,?){8})\}/g)].map((m) =>
    m[1].split(',').map((b) => Number(b.trim())),
  );
  if (!Number.isFinite(first) || rows.length < 95) throw new Error(`${PPU}/font8x8.h: no font read`);
  const glyphs = new Map();
  rows.forEach((r, i) => glyphs.set(String.fromCharCode(first + i), r));
  return glyphs;
}

/** The master palette (64 colours, 4 rows of 16) and the hue names, as cell-phone and fifth use them. */
export function readPalette(root) {
  const ppu = readFileSync(join(root, PPU, 'ppu.h'), 'utf8');
  const body = /MASTER_RGB\[64\]\s*=\s*\{([\s\S]*?)\};/.exec(ppu)?.[1] ?? '';
  const master = [...body.replace(/\/\/[^\n]*/g, '').matchAll(/0x([0-9A-Fa-f]{6})/g)].map((m) => `#${m[1].toLowerCase()}`);
  const hues = readFileSync(join(root, UI, 'hues.h'), 'utf8');
  const names = /NAMES\[16\]\s*=\s*\{([\s\S]*?)\};/.exec(hues)?.[1].match(/"[^"]*"/g)?.map((s) => s.slice(1, -1));
  const rows = /ROWS\[4\]\s*=\s*\{([\s\S]*?)\};/.exec(hues)?.[1].match(/"[^"]*"/g)?.map((s) => s.slice(1, -1));
  if (master.length !== 64 || names?.length !== 16 || rows?.length !== 4) throw new Error('the palette or its hue names were not read');
  return { master, names, rows };
}

/** "#rrggbb", "hue" (neon) or "hue.row" as "#rrggbb"; undefined when it is none of them (as ui/hues.h parses). */
export function colour(pal, spec) {
  if (typeof spec !== 'string') return undefined;
  if (/^#[0-9a-fA-F]{6}$/.test(spec)) return spec.toLowerCase();
  const [name, row = 'neon', extra] = spec.split('.');
  const c = pal.names.indexOf(name);
  const r = pal.rows.indexOf(row);
  if (!name || c < 0 || r < 0 || extra !== undefined) return undefined;
  return pal.master[r * 16 + c];
}

const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);

/** Runs of set pixels as one path: `cell(x, y)` true where a pixel is set, over w × h. */
function runsPath(w, h, cell) {
  let d = '';
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; ) {
      if (!cell(x, y)) { x++; continue; }
      let e = x;
      while (e < w && cell(e, y)) e++;
      d += `M${x} ${y}h${e - x}v1h${x - e}z`;
      x = e;
    }
  }
  return d;
}

/**
 * A line of text in the VGA font as an inline SVG one em high, in the text's colour (currentColor),
 * crisp at any size; the words are its accessible name.
 */
export function pixelText(font, text, cls = 'px') {
  const chars = [...String(text)];
  const w = Math.max(1, chars.length * 8);
  const d = runsPath(w, 8, (x, y) => {
    const g = font.get(chars[x >> 3]) ?? font.get('?');
    return ((g[y] >> (x & 7)) & 1) === 1;
  });
  return `<svg class="${cls}" viewBox="0 0 ${w} 8" width="${chars.length}em" height="1em" role="img" aria-label="${esc(text)}" shape-rendering="crispEdges"><path fill="currentColor" d="${d}"/></svg>`;
}

/** Text that may wrap: a pixelText a word, the words in a span with spaces between. */
export function pixelWords(font, text, cls = 'px') {
  const words = String(text).split(/\s+/).filter(Boolean);
  return `<span class="words" role="img" aria-label="${esc(text)}">${words.map((w) => pixelText(font, w, cls).replace(/ role="img" aria-label="[^"]*"/, ' aria-hidden="true"')).join(' ')}</span>`;
}

/**
 * A device's icon: rows of characters, one a pixel, each character's colour from `inks`
 * ('.' and ' ' are clear), as an SVG.
 */
export function pixelIcon(rows, inks, cls = 'icon') {
  const h = rows.length;
  const w = Math.max(...rows.map((r) => r.length));
  const paths = Object.entries(inks)
    .map(([ch, fill]) => {
      const d = runsPath(w, h, (x, y) => rows[y][x] === ch);
      return d ? `<path fill="${fill}" d="${d}"/>` : '';
    })
    .join('');
  return `<svg class="${cls}" viewBox="0 0 ${w} ${h}" aria-hidden="true" shape-rendering="crispEdges">${paths}</svg>`;
}
