// Every device's page source, devices/<device>/device.md, read and checked, then joined with what
// the repository already knows of it: its builds (tools/release/targets.json) and, where it has a
// controls table, the manifest its firmware carries (tools/release/release.py manifest --json).
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { execFileSync } from 'node:child_process';
import { parse as parseYaml } from 'yaml';
import { colour } from './chip.mjs';

/** What a device's status says, in order: how far it has come. */
export const STATUSES = {
  built: { label: 'BUILDS, NOT RUN YET', level: 1 },
  running: { label: 'RUNS ON HARDWARE', level: 2 },
  rig: { label: 'PLAYED IN THE RIG', level: 3 },
};

/** An icon's characters: ink.deep, ink, white, the card's own hue deep, black; '.' is clear. */
export const ICON_INKS = ['#', '+', 'o', '-', 'x'];
export const ICON_SIZE = 16;

/** What a screenshot may be: pictures whose size is read from their first bytes. */
export const SHOT_TYPES = /\.(png|gif)$/i;

/** A PNG's or a GIF's width and height, from its header; null when it is neither. */
export function pictureSize(bytes) {
  if (bytes.length >= 24 && bytes.readUInt32BE(0) === 0x89504e47 && bytes.toString('latin1', 12, 16) === 'IHDR')
    return { width: bytes.readUInt32BE(16), height: bytes.readUInt32BE(20) };
  if (bytes.length >= 10 && bytes.toString('latin1', 0, 3) === 'GIF') return { width: bytes.readUInt16LE(6), height: bytes.readUInt16LE(8) };
  return null;
}

/** A page's frontmatter (YAML between two lines `---`) and its body, as cell-universe's library splits a page. */
export function splitPage(text) {
  const m = /^---\r?\n([\s\S]*?)\r?\n---\r?\n?([\s\S]*)$/.exec(text);
  if (!m) return { meta: {}, body: text };
  return { meta: parseYaml(m[1]) ?? {}, body: m[2] };
}

/** The problems with one device's frontmatter, as sentences; none when it is good. */
export function check(meta, folder, pal) {
  const p = [];
  const str = (k) => typeof meta[k] === 'string' && meta[k].trim() !== '';
  if (meta.device !== folder) p.push(`device must be "${folder}", its folder's name`);
  for (const k of ['tagline', 'role']) if (!str(k)) p.push(`${k} is missing`);
  if (!(meta.status in STATUSES)) p.push(`status must be one of ${Object.keys(STATUSES).join(', ')}`);
  if (meta.order !== undefined && !Number.isFinite(meta.order)) p.push('order must be a number');
  if (!meta.look || !colour(pal, meta.look.hue)) p.push('look.hue must be a colour: a hue ("amber"), "hue.row" or "#rrggbb"');
  if (!meta.look || !colour(pal, meta.look.ink)) p.push('look.ink must be a colour');
  const icon = meta.icon;
  if (!Array.isArray(icon) || icon.length !== ICON_SIZE) p.push(`icon must be ${ICON_SIZE} rows`);
  else
    icon.forEach((row, i) => {
      if (typeof row !== 'string' || row.length !== ICON_SIZE) p.push(`icon row ${i + 1} must be ${ICON_SIZE} characters`);
      else if (![...row].every((c) => c === '.' || ICON_INKS.includes(c)))
        p.push(`icon row ${i + 1} may hold only . ${ICON_INKS.join(' ')}`);
    });
  const shots = meta.screenshots;
  if (shots !== undefined) {
    if (!Array.isArray(shots) || !shots.every((e) => e && typeof e.src === 'string' && (e.caption === undefined || typeof e.caption === 'string')))
      p.push('screenshots must be a list of { src, caption }');
    else
      for (const e of shots) {
        if (/^[a-z][a-z0-9+.-]*:/i.test(e.src) || e.src.startsWith('/') || e.src.split('/').includes('..'))
          p.push(`screenshot ${e.src} must sit beside the page`);
        else if (!SHOT_TYPES.test(e.src)) p.push(`screenshot ${e.src} must be a .png or a .gif`);
      }
  }
  for (const k of ['facts', 'links']) {
    const v = meta[k];
    if (v === undefined) continue;
    const field = k === 'facts' ? 'value' : 'href';
    if (!Array.isArray(v) || !v.every((e) => e && typeof e.label === 'string' && typeof e[field] === 'string'))
      p.push(`${k} must be a list of { label, ${field} }`);
  }
  return p;
}

/** The firmware's manifest of a target, compiled from its controls table; null when it has none. */
export function readManifest(root, target) {
  if (!target.controls) return null;
  const out = execFileSync('python3', [join(root, 'tools/release/release.py'), 'manifest', '--target', `${target.device}/${target.board}`, '--version', '0', '--json'], {
    encoding: 'utf8',
    stdio: ['ignore', 'pipe', 'inherit'],
  });
  return JSON.parse(out);
}

/**
 * Every device with a device.md, checked (an error naming every problem), joined with its builds
 * and its manifest, in their order. `manifests: false` skips compiling them (no compiler at hand).
 */
export function readDevices(root, pal, { manifests = true } = {}) {
  const targets = JSON.parse(readFileSync(join(root, 'tools/release/targets.json'), 'utf8')).targets;
  const dir = join(root, 'devices');
  const problems = [];
  const devices = [];
  for (const folder of readdirSync(dir, { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name).sort()) {
    const path = join(dir, folder, 'device.md');
    if (!existsSync(path)) {
      problems.push(`devices/${folder}: no device.md`);
      continue;
    }
    let page;
    try {
      page = splitPage(readFileSync(path, 'utf8'));
    } catch (e) {
      problems.push(`devices/${folder}/device.md: its frontmatter is not YAML: ${e.message.split('\n')[0]}`);
      continue;
    }
    const { meta, body } = page;
    const p = check(meta, folder, pal);
    if (p.length) {
      problems.push(...p.map((s) => `devices/${folder}/device.md: ${s}`));
      continue;
    }
    const screenshots = [];
    for (const e of meta.screenshots ?? []) {
      const file = join(dir, folder, e.src);
      const size = existsSync(file) ? pictureSize(readFileSync(file)) : null;
      if (!existsSync(file)) problems.push(`devices/${folder}/device.md: screenshot ${e.src} is not there`);
      else if (!size) problems.push(`devices/${folder}/device.md: screenshot ${e.src} is not a PNG or a GIF`);
      else screenshots.push({ src: e.src, caption: e.caption ?? '', ...size });
    }
    const builds = targets.filter((t) => t.device === folder);
    const first = builds.find((t) => t.controls) ?? builds[0];
    devices.push({
      ...meta,
      name: meta.name ?? first?.name ?? folder,
      body,
      screenshots,
      model: first?.model,
      builds: builds.map((t) => ({ board: t.board, chip: t.chip, env: t.env })),
      manifest: manifests && first ? readManifest(root, first) : null,
    });
  }
  if (problems.length) throw new Error(`device pages:\n  ${problems.join('\n  ')}`);
  return devices.sort((a, b) => (a.order ?? 99) - (b.order ?? 99) || a.name.localeCompare(b.name));
}
