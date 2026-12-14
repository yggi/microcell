// The flasher page end to end in headless Chromium: dist/ served beside a fake firmware/ site, and
// Web MIDI handed a device that is the firmware's own receiver and setup compiled natively
// (test/fake_device.cpp). Walks the seven steps of an update over MIDI, then sets Wi-Fi and opens it.
//   npm run build && node test/e2e.mjs [screenshots dir]
// Web Serial (a full flash) is not driven here: it needs a chip in download mode.
import { execFileSync, spawn } from 'node:child_process';
import { createHash } from 'node:crypto';
import { cpSync, mkdirSync, mkdtempSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { extname, join, resolve } from 'node:path';
import { createRequire } from 'node:module';

// Playwright as installed on the machine (not a dependency of the flasher): `npm i -g playwright` and its Chromium.
const { chromium } = createRequire(import.meta.url)('playwright');

const here = resolve(import.meta.dirname);
const root = resolve(here, '../../..');
const shots = process.argv[2];
if (shots) mkdirSync(shots, { recursive: true });

// ---- the device: fake_device built once, restarted on its reboot as the new version
const exe = join(mkdtempSync(join(tmpdir(), 'mc-e2e-')), 'fake_device');
execFileSync('g++', ['-std=c++17', '-O1', `-I${join(root, 'lib/microcell_core/src')}`, join(here, 'fake_device.cpp'), '-o', exe]);

// ---- the site: /flasher/ (dist) and /firmware/ (one release and next, chipcell on two boards)
const site = mkdtempSync(join(tmpdir(), 'mc-site-'));
cpSync(join(here, '../dist'), join(site, 'flasher'), { recursive: true });
const app = Uint8Array.from({ length: 60_000 }, (_, i) => (i * 131 + 7) & 0xff);
app[0] = 0xe9; app[12] = 9; app[13] = 0;
app.set(new TextEncoder().encode('MCIMG1:chipcell\0'), 30_000);
const appFile = join(site, 'app.bin');
writeFileSync(appFile, app);
const sig = execFileSync('python3', ['-I', '-c',
  'import sys; sys.path.insert(0, sys.argv[1]); import release as R; from pathlib import Path; print(R.sign(Path(sys.argv[2]), R.KEYS / "dev-signing-key.pem").hex())',
  join(root, 'tools/release'), appFile]).toString().trim();
const sha = (b) => createHash('sha256').update(b).digest('hex');
const tgt = (board, flash) => ({
  device: 'chipcell', name: 'ChipCell', model: 2, board, chip: 'esp32s3', env: board, flash_size: flash,
  app: { project: 'arduino-lib-builder', idf: 'v5.3.2', built: '', slot_size: 1310720, headroom: 1310720 - app.length },
  partitions: [
    { label: 'nvs', type: 1, subtype: 2, offset: 0x9000, size: 0x5000 },
    { label: 'otadata', type: 1, subtype: 0, offset: 0xe000, size: 0x2000 },
    { label: 'app0', type: 0, subtype: 0x10, offset: 0x10000, size: 0x140000 },
    { label: 'app1', type: 0, subtype: 0x11, offset: 0x150000, size: 0x140000 },
  ],
  files: [{ role: 'app', path: `chipcell/${board}/app.bin`, asset: 'a', offset: 0x10000, size: app.length, sha256: sha(app), signature: { key: 'dev', ecdsa_p256: sig } }],
});
// fifth on both P4 revisions, every file of a full flash (bootloader at 0x2000 on a P4)
const blob = new Uint8Array(4096).fill(0xab);
const fifth = (board) => ({
  device: 'fifth', name: 'fifth', model: 0, board, chip: 'esp32p4', env: board, flash_size: '16MB',
  app: { project: 'arduino-lib-builder', idf: 'v5.5', built: '', slot_size: 0x640000, headroom: 0x640000 - blob.length },
  partitions: [
    { label: 'nvs', type: 1, subtype: 2, offset: 0x9000, size: 0x5000 },
    { label: 'otadata', type: 1, subtype: 0, offset: 0xe000, size: 0x2000 },
    { label: 'app0', type: 0, subtype: 0x10, offset: 0x10000, size: 0x640000 },
    { label: 'app1', type: 0, subtype: 0x11, offset: 0x650000, size: 0x640000 },
  ],
  files: [['bootloader', 0x2000], ['partitions', 0x8000], ['otadata', 0xe000], ['app', 0x10000]].map(([role, offset]) => ({
    role, path: `fifth/${board}/${role}.bin`, asset: 'a', offset, size: blob.length, sha256: sha(blob),
  })),
});
const rel = (version, channel, date, notes) => ({ schema: 1, family: 'microcell', version, channel, commit: 'abcdef1234567', date, notes,
  targets: [tgt('s3-devkitc', '8MB'), tgt('s3-supermini', '4MB'), fifth('tab5'), fifth('tab5x')] });
for (const [dir, r] of [['v0.2.0', rel('0.2.0', 'release', '2026-12-14T10:00:00Z', 'A louder output and a piezo driven hard.\n\nDetails…')], ['next', rel('0.0.0-next.41', 'next', '2026-12-14T12:00:00Z', '')]]) {
  for (const b of ['s3-devkitc', 's3-supermini']) {
    mkdirSync(join(site, 'firmware', dir, 'chipcell', b), { recursive: true });
    writeFileSync(join(site, 'firmware', dir, 'chipcell', b, 'app.bin'), app);
  }
  for (const b of ['tab5', 'tab5x']) {
    mkdirSync(join(site, 'firmware', dir, 'fifth', b), { recursive: true });
    for (const role of ['bootloader', 'partitions', 'otadata', 'app']) writeFileSync(join(site, 'firmware', dir, 'fifth', b, `${role}.bin`), blob);
  }
  writeFileSync(join(site, 'firmware', dir, 'release.json'), JSON.stringify(r));
}
writeFileSync(join(site, 'firmware/index.json'), JSON.stringify({
  schema: 1, family: 'microcell', latest: '0.2.0',
  releases: [{ version: '0.2.0', date: '2026-12-14T10:00:00Z', commit: 'abcdef1', path: 'v0.2.0/release.json', targets: ['chipcell/s3-devkitc', 'chipcell/s3-supermini', 'fifth/tab5', 'fifth/tab5x'] }],
  next: { version: '0.0.0-next.41', date: '2026-12-14T12:00:00Z', commit: 'abcdef1', path: 'next/release.json' },
}));
const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.map': 'application/json' };
const server = createServer(async (req, res) => {
  try {
    const p = join(site, decodeURIComponent(new URL(req.url, 'http://x').pathname).replace(/\/$/, '/index.html'));
    res.writeHead(200, { 'content-type': types[extname(p)] ?? 'application/octet-stream' }).end(await readFile(p));
  } catch {
    res.writeHead(404).end();
  }
}).listen(0);
const base = `http://localhost:${server.address().port}`;

// ---- the browser, with Web MIDI handed to the fake
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 900, height: 1000 }, deviceScaleFactor: shots ? 2 : 1 });
const errors = [];
page.on('pageerror', (e) => errors.push(e.message));
let fake = null;
let version = '0.1.0';
const PORT = 'ChipCell Config';
function boot(args) {
  fake = spawn(exe, [join(site, 'slot.bin'), '--device', 'chipcell', '--version', version, '--flash', String(4 << 20), ...args]);
  let buf = '';
  const me = fake;
  fake.stdout.on('data', (c) => {
    buf += c;
    let nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
      const line = buf.slice(0, nl).trim();
      buf = buf.slice(nl + 1);
      if (line === '#reboot') void reboot(me);
      else if (line && me === fake) void page.evaluate(([n, h]) => window.__midiIn(n, h), [PORT, line]).catch(() => {});
    }
  });
}
async function reboot(old) {
  old.kill();
  fake = null;
  await page.evaluate((n) => window.__midiPort(n, false), PORT);
  version = '0.2.0';
  await new Promise((r) => setTimeout(r, 800));
  boot(['--pending', '1']);
  await page.evaluate((n) => window.__midiPort(n, true), PORT);
}
await page.exposeFunction('__midiOut', (name, hex) => {
  if (name === PORT && fake) fake.stdin.write(`1 ${hex}\n`);
});
const midiMock = (names) => {
  const inputs = new Map();
  const outputs = new Map();
  const access = new EventTarget();
  access.inputs = inputs;
  access.outputs = outputs;
  access.sysexEnabled = true;
  let granted = false;
  const hex = (d) => Array.from(d, (b) => b.toString(16).padStart(2, '0')).join('');
  window.__midiPort = (name, on) => {
    if (on) {
      const input = Object.assign(new EventTarget(), { id: `in-${name}`, name, state: 'connected', type: 'input' });
      const output = { id: `out-${name}`, name, state: 'connected', type: 'output', send: (d) => window.__midiOut(name, hex(d)) };
      inputs.set(input.id, input);
      outputs.set(output.id, output);
    } else {
      inputs.delete(`in-${name}`);
      outputs.delete(`out-${name}`);
    }
    access.dispatchEvent(new Event('statechange'));
  };
  window.__midiIn = (name, h) => {
    const input = inputs.get(`in-${name}`);
    if (!input) return;
    const e = new Event('midimessage');
    e.data = Uint8Array.from(h.match(/../g).map((x) => parseInt(x, 16)));
    input.dispatchEvent(e);
  };
  for (const n of names) window.__midiPort(n, true);
  navigator.requestMIDIAccess = async () => ((granted = true), access);
  const q = navigator.permissions.query.bind(navigator.permissions);
  navigator.permissions.query = (d) => (d.name === 'midi' ? Promise.resolve({ state: granted ? 'granted' : 'prompt' }) : q(d));
};
// a port that isn't a microcell device, as a computer has, and the device's
await page.addInitScript(midiMock, ['Midi Through Port-0', 'ChipCell Config']);
boot([]);

const shot = async (name) => shots && page.screenshot({ path: join(shots, `${name}.png`), fullPage: true });
const step = (n) => page.locator(`section.step[data-step="${n}"]`);
const expectText = async (sel, re, timeout = 15000) => {
  await page.locator(sel).filter({ hasText: re }).first().waitFor({ timeout });
};

try {
  await page.goto(`${base}/flasher/`);
  // 1: the browser
  await expectText('#caps', /2 builds published/);
  await expectText('#caps', /Needs your permission/);
  await shot('1-browser');
  await page.click('#allow-midi');
  await expectText('#caps', /Allowed, with SysEx/);
  await page.click('#to-2');
  // 2: the device, over MIDI
  await expectText('#ports', /ChipCell 0\.1\.0/);
  await expectText('#ports', /not a microcell device/);
  await page.locator('#to-3:not([disabled])').waitFor();
  await shot('2-device');
  await page.click('#to-3');
  // 3: the device and its firmware: the board from its flash (4 MB: the Super Mini)
  await expectText('#device-card', /dc:54:75:c1:02:ff/);
  await expectText('#board-why', /Matches: its chip is an esp32s3, 4MB of flash/);
  if ((await page.inputValue('#board')) !== 's3-supermini') throw new Error('board not guessed');
  await expectText('#firmware', /ChipCell 0\.2\.0newer/);
  await expectText('#firmware', /A louder output/);
  await shot('3-firmware');
  await page.click('#to-4');
  // 4: confirm
  await expectText('#headline', /Flashing ChipCell 0\.2\.0 for s3-supermini .* to ChipCell on “ChipCell Config” \(running 0\.1\.0, esp32s3, 4 MB flash\) over USB MIDI \(an update\)\./);
  await expectText('#overwrites', /The spare app slot/);
  if (!(await page.isDisabled('#go'))) throw new Error('flash allowed before confirming');
  await page.check('#understood');
  await shot('4-confirm');
  await page.click('#go');
  // 5: the flash
  await expectText('#phase', /Done: ChipCell 0\.2\.0 is running and kept/, 60000);
  if ((await page.textContent('#percent')) !== '100 %') throw new Error('progress not at 100 %');
  await page.click('#flash-details summary');
  await expectText('#flash-log', /Sending 59 KB/);
  await shot('5-flash');
  await page.click('#to-6');
  // 6: restart checked, Wi-Fi set
  await expectText('#restart', /It restarted into 0\.2\.0, passed its checks and is kept/);
  await page.locator('#wifi:not([hidden])').waitFor();
  await page.fill('#host', 'studio-chip');
  await page.fill('#ssid', 'Home 5G');
  await page.fill('#pass', 'correct-horse');
  await page.click('#join');
  await expectText('#join-state', /✓ It is on “Home 5G” as studio-chip\.local, 192\.168\.1\.23, signal -58 dBm/);
  await shot('6-wifi');
  await page.click('#to-7');
  // 7: open it
  await expectText('#connectivity', /says it is on “Home 5G”/);
  const href = await page.getAttribute('#links a.primary', 'href');
  if (href !== 'http://studio-chip.local/') throw new Error(`link ${href}`);
  await shot('7-open');
  console.log('e2e: all seven steps of an update passed');

  // fifth: known by its ports' names, a full flash over serial, the build by its P4's revision
  const p2 = await browser.newPage({ viewport: { width: 900, height: 1000 }, deviceScaleFactor: shots ? 2 : 1 });
  p2.on('pageerror', (e) => errors.push(e.message));
  await p2.exposeFunction('__midiOut', () => {});
  await p2.addInitScript(midiMock, ['fifth', 'fifth Config']);
  await p2.goto(`${base}/flasher/`);
  await p2.click('#allow-midi');
  await p2.click('#to-2');
  await p2.locator('#found').filter({ hasText: /fifth, known by its ports’ names/ }).waitFor({ timeout: 15000 });
  if ((await p2.locator('#found .choice').count()) !== 1) throw new Error('fifth listed twice');
  await p2.click('#to-3');
  await p2.locator('#board').filter({ hasText: /tab5x \(esp32p4, 16MB\)/ }).waitFor();
  await p2.locator('#firmware').filter({ hasText: /fifth 0\.2\.0/ }).waitFor();
  await p2.click('#to-4');
  await p2.locator('#headline').filter({ hasText: /Flashing fifth 0\.2\.0 for tab5 .* over USB serial \(a full flash\)\./ }).waitFor();
  await p2.locator('#overwrites').filter({ hasText: /Bootloader0x2000/ }).waitFor();
  await p2.locator('#warnings').filter({ hasText: /power button until the green LED blinks/ }).waitFor();
  await p2.locator("#warnings").filter({ hasText: /checked before anything is written/ }).waitFor();
  if (shots) await p2.screenshot({ path: join(shots, 'fifth-confirm.png'), fullPage: true });
  if (errors.length) throw new Error(`page errors: ${errors.join('; ')}`);
  console.log('e2e: fifth found and offered a full flash');
} catch (e) {
  await page.screenshot({ path: join(tmpdir(), 'flasher-e2e-failure.png'), fullPage: true });
  console.error(`e2e failed: ${e.message}\n(screenshot: ${join(tmpdir(), 'flasher-e2e-failure.png')})`);
  console.error(await page.textContent('#log'));
  process.exitCode = 1;
} finally {
  fake?.kill();
  await browser.close();
  server.close();
}
