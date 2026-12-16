// microcell's homepage into dist/ (or --out <dir>): index.html, a page a device under devices/<device>/
// and site.css, from every devices/<device>/device.md (README.md says what one holds).
// --no-manifests skips compiling the firmware's manifests (they need python3 and g++).
import { copyFileSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { readFont, readPalette } from './src/chip.mjs';
import { readDevices } from './src/read.mjs';
import { paletteCss, renderDevice, renderHome } from './src/render.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const root = resolve(here, '../..');
const args = process.argv.slice(2);
const out = resolve(args.includes('--out') ? args[args.indexOf('--out') + 1] : join(here, 'dist'));
const repo = `https://github.com/${process.env.GITHUB_REPOSITORY ?? 'yggi/microcell'}`;

const font = readFont(root);
const pal = readPalette(root);
let devices;
try {
  devices = readDevices(root, pal, { manifests: !args.includes('--no-manifests') });
} catch (e) {
  console.error(e.message);
  process.exit(1);
}
const css = `${paletteCss(pal)}\n${readFileSync(join(here, 'site.css'), 'utf8')}`;
const ctx = { font, pal, devices, repo, branch: 'main', cssHash: createHash('sha256').update(css).digest('hex').slice(0, 8) };

rmSync(out, { recursive: true, force: true });
mkdirSync(out, { recursive: true });
writeFileSync(join(out, 'site.css'), css);
writeFileSync(join(out, 'index.html'), renderHome(ctx));
for (const d of devices) {
  const dir = join(out, 'devices', d.device);
  mkdirSync(dir, { recursive: true });
  const { html, pictures } = renderDevice(ctx, d);
  writeFileSync(join(dir, 'index.html'), html);
  for (const p of pictures) {
    mkdirSync(dirname(join(dir, p)), { recursive: true });
    copyFileSync(join(root, 'devices', d.device, p), join(dir, p));
  }
}
console.log(`${out}: index.html, site.css, ${devices.length} devices (${devices.map((d) => d.device).join(', ')})`);
