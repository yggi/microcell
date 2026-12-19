// The homepage's sources read and checked, and its pages rendered from the repository as it is.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readdirSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { colour, pixelText, readFont, readPalette } from '../src/chip.mjs';
import { check, pictureSize, readDevices, splitPage } from '../src/read.mjs';
import { facts, renderDevice, renderHome } from '../src/render.mjs';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '../../..');
const font = readFont(root);
const pal = readPalette(root);

test('the font and the palette are the picture chip\'s', () => {
  assert.equal(font.size, 95);
  assert.deepEqual(font.get('!'), [0x18, 0x3c, 0x3c, 0x18, 0x18, 0x00, 0x18, 0x00]);
  assert.equal(pal.master.length, 64);
  assert.equal(colour(pal, 'violet'), '#c47cff');
  assert.equal(colour(pal, 'amber.deep'), '#503e00');
  assert.equal(colour(pal, '#ABCDEF'), '#abcdef');
  assert.equal(colour(pal, 'violet.loud'), undefined);
  assert.equal(colour(pal, 'puce'), undefined);
});

test('pixel text is one path in the text\'s colour, named by its words', () => {
  const svg = pixelText(font, 'HI');
  assert.match(svg, /viewBox="0 0 16 8"/);
  assert.match(svg, /aria-label="HI"/);
  assert.match(svg, /fill="currentColor"/);
});

test('a page splits into frontmatter and body', () => {
  const { meta, body } = splitPage('---\ndevice: x\nlook:\n  hue: amber\n---\n\nHello\n');
  assert.equal(meta.device, 'x');
  assert.equal(meta.look.hue, 'amber');
  assert.equal(body.trim(), 'Hello');
});

test('a bad page says each of its problems', () => {
  const p = check({ device: 'y', status: 'maybe', look: { hue: 'puce', ink: 'blue' }, icon: ['....'] }, 'x', pal);
  assert.ok(p.some((s) => s.includes('device must be "x"')));
  assert.ok(p.some((s) => s.startsWith('tagline')));
  assert.ok(p.some((s) => s.startsWith('status')));
  assert.ok(p.some((s) => s.startsWith('look.hue')));
  assert.ok(p.some((s) => s.startsWith('icon must be 16 rows')));
});

test('every device folder has a page that reads, and each renders', () => {
  const folders = readdirSync(join(root, 'devices'), { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name);
  const devices = readDevices(root, pal, { manifests: false });
  assert.deepEqual(devices.map((d) => d.device).sort(), folders.sort());
  const ctx = { font, pal, devices, repo: 'https://github.com/yggi/microcell', branch: 'main', cssHash: 'x' };
  const home = renderHome(ctx);
  for (const d of devices) {
    assert.ok(home.includes(`href="devices/${d.device}/"`), `the home links ${d.device}`);
    const { html } = renderDevice(ctx, d);
    assert.ok(html.includes(`<title>${d.name} · microcell</title>`.replace('&', '&amp;')));
    assert.ok(!/href="(?!https?:|#|\.\.\/|devices\/|flasher\/)[^"]*"/.test(html), `${d.device}: every link resolved`);
  }
});

test('the facts join the builds and the manifest with the page\'s own', () => {
  const [chip] = readDevices(root, pal).filter((d) => d.device === 'chipcell');
  const f = Object.fromEntries(facts(chip).map((r) => [r.label, r.value]));
  assert.equal(f.Identity, 'microcell, model 2');
  assert.match(f.Boards, /s3-supermini \(esp32s3\)/);
  assert.equal(f.Engines, 'chip_melody, chip_rhythm');
  assert.equal(Number(f.Controls), chip.manifest.controls.length);
  assert.ok(f.Sound, 'a fact the page adds');
});

test('screenshots sit beside the page, are sized, and turn on the home and in a gallery', () => {
  const p = check({ screenshots: [{ src: '../x.png' }, { src: 'a.jpg' }] }, 'x', pal);
  assert.ok(p.includes('screenshot ../x.png must sit beside the page'));
  assert.ok(p.includes('screenshot a.jpg must be a .png or a .gif'));
  assert.equal(pictureSize(Buffer.from('GIF89a\x10\x00\x20\x00', 'latin1')).height, 32);
  const devices = readDevices(root, pal, { manifests: false });
  const phone = devices.find((d) => d.device === 'cellphone');
  assert.ok(phone.screenshots.length > 1);
  assert.deepEqual([phone.screenshots[0].width, phone.screenshots[0].height], [240, 320]);
  const ctx = { font, pal, devices, repo: 'https://github.com/yggi/microcell', branch: 'main', cssHash: 'x' };
  const home = renderHome(ctx);
  assert.ok(home.includes(`src="devices/cellphone/${phone.screenshots[1].src}"`), 'the card holds every screenshot');
  assert.match(home, /\.card \.screen/, 'the home turns them');
  const { html, pictures } = renderDevice(ctx, phone);
  assert.equal((html.match(/<figure /g) ?? []).length, phone.screenshots.length);
  assert.ok(phone.screenshots.every((s) => pictures.includes(s.src)), 'every screenshot is copied');
  const bare = devices.find((d) => !d.screenshots.length);
  if (bare) assert.ok(!renderDevice(ctx, bare).html.includes('class="gallery"'), 'no gallery without screenshots');
});
