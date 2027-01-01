import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { loadCells } from '../cells.mjs';
import { ROOT, declared, files, formOf } from '../declare.mjs';
import { formFrom } from '../device.mjs';
import { readDevice, readParts, split } from '../file.mjs';
import { manifest } from '../manifest.mjs';
import { line } from '../piece.mjs';
import { DeclarationError, fromYaml, pinned, readEngine, readYaml } from '../yaml.mjs';

const boards = readYaml(join(ROOT, 'tools/declare/boards.yaml'));
const small = () => ({
  microcell: 1,
  device: { id: 'x', label: 'X', version: '0.1.0', model: 99 },
  build: { platform: '53.03.13', partitions: 'default.csv' },
  boards: { 's3-supermini': { pins: { knob: 1, out: 4 } } },
  inputs: { knob: { is: 'analog', pin: 'knob' } },
  routes: [{ from: 'knob', to: 'cc 1' }],
  controls: {
    volume: { nrpn: 1, label: 'Volume', group: 'Out', range: [0, 1], default: 0.5, cc: 7 },
    mode: { nrpn: 2, label: 'Mode', group: 'Out', options: ['A', 'B'], default: 'B' },
  },
});
const read = (change = () => {}) => { const d = small(); change(d); return fromYaml(d, { boards, engines: {} }); };
const refused = (change, what) => assert.throws(() => read(change), (e) => {
  assert.ok(e instanceof DeclarationError);
  assert.match(e.message, what);
  return true;
});

test('what is written from every declaration is current', async () => {
  for (const [file, text] of await files(declared())) assert.ok(existsSync(file) && readFileSync(file, 'utf8') === text, `${file} is stale: npm run write`);
});

test('the plain form says the manifest the firmware compiles, byte for byte', async () => {
  for (const device of declared()) {
    const form = await formOf(device);
    for (const b of form.boards) {
      const compiled = execFileSync('python3', ['tools/release/release.py', 'manifest', '--target', `${device}/${b.board}`, '--version', '9.9.9', '--json'], { cwd: ROOT, encoding: 'utf8' });
      assert.equal(manifest(form, b, '9.9.9').trim(), compiled.trim(), `${device}/${b.board}`);
    }
  }
});

test('a declaration is filled in with what it leaves out', () => {
  const f = read();
  assert.deepEqual(f.usb.ports, ['X', 'X Config']);
  assert.deepEqual(f.controls[1], { id: 'mode', label: 'Mode', group: 'Out', scope: 'device', type: 'enum', lo: 0, hi: 1, def: 1, options: ['A', 'B'], nrpn: 2, persist: true });
  assert.deepEqual(f.routes, [{ source: 'knob', target: 'cc', channel: 1, number: 1, lo: 0, hi: 1 }]);
  assert.deepEqual(JSON.parse(JSON.stringify(f)), f); // plain: nothing JSON can't carry
});

test('mistakes are said where they are', () => {
  refused((d) => { d.controls.volume.defualt = 1; }, /controls\.volume: "defualt" is not one of/);
  refused((d) => { d.controls.volume.default = 2; }, /controls\.volume: default must lie in 0 to 1/);
  refused((d) => { d.controls.mode.default = 'C'; }, /"C" is not one of its options/);
  refused((d) => { d.controls.mode.nrpn = 1; }, /nrpn 0x1 is volume's/);
  refused((d) => { d.routes[0].from = 'fader'; }, /no input "fader"/);
  refused((d) => { d.routes[0].to = 'control tone'; }, /no control "tone"/);
  refused((d) => { delete d.build.platform; }, /build: platform is missing/);
  refused((d) => { d.engines = ['organ']; }, /no engine "organ"/);
});

test('pins are checked against the chip and the board', () => {
  const pins = (p, more = () => {}) => (d) => { Object.assign(d.boards['s3-supermini'].pins, p); more(d); };
  refused(pins({ out: 1 }), /out \(GPIO 1\): taken by knob/);
  refused(pins({ out: 21 }), /the board doesn't bring it out/);
  refused(pins({ out: 3 }), /a strapping pin/);
  assert.ok(read(pins({ out: { gpio: 3, note: 'an output only after boot' } })));
  refused(pins({ knob: 11 }, (d) => { d.network = {}; }), /ADC2/);
  assert.ok(read(pins({ knob: 11 })));
});

test('an address may not move, nor go without a word', () => {
  const before = read();
  assert.deepEqual(pinned(before, read()), []);
  assert.match(pinned(before, read((d) => { d.controls.volume.nrpn = 9; }))[0], /volume: its nrpn was 0x1/);
  assert.match(pinned(before, read((d) => { delete d.controls.mode; }))[0], /mode: gone; say so under retired/);
  const retired = read((d) => { delete d.controls.mode; d.retired = { 2: 'mode' }; });
  assert.deepEqual(pinned(before, retired), []);
  refused((d) => { d.retired = { 2: 'old' }; }, /was old's and is not used again/);
});

test('the library\'s engines are read by name', () => {
  assert.deepEqual(Object.keys(readEngine(ROOT, 'chip').engines), ['chip_melody', 'chip_rhythm']);
  assert.equal(readEngine(ROOT, 'organ'), undefined);
});

// ---- a device with a piece of cells, and the two ways to write one

const cells = await loadCells();
const parts = readParts(ROOT);
const reading = (decl, before = null) => formFrom('pebble', { line: 1, file: 'device.microcell', ...decl }, { boards, engines: {}, parts, cells, before });
const BOARD = { microcell: 1, device: { from: 'protocell_board', model: 8 } };
const PIECE = `&bar meter("4/4") step=free(100, 50..180, unit=bpm)
&pads from touch_keys(pins=&(7 8), plays=&([0,3,7] 5))
&voice s=saw loop=C3 lpf=free(800, 200..4000) env=&env
&env map=adsr .005 .3 .4 free(.4, .02..3, label="Release")
&out map=sample [&pads * &voice * .6]`;
const unread = (decl, what) => assert.throws(() => reading(decl), (e) => {
  assert.ok(e instanceof DeclarationError, e.stack);
  assert.match(e.message, what);
  return true;
});

test('a device in cells alone and the same one in YAML over cells have one plain form', () => {
  const said = readDevice(join(ROOT, 'devices/pebble'));
  delete said.front.inputs.pads.label; // (a pad's name for a host, the prose and its tests are YAML's alone)
  delete said.front.device.about, delete said.front.build;
  const pure = `
&bar meter("4/4") step=free(100, 50..180, unit=bpm, label="Tempo")
&pads from touch_keys(pins=&(7 8 9 11 12 13), plays=&([0,3,7] [-2,2,5] [-4,0,3] [-5,-1,2] [-7,-4,0] [3,7,10]))
&knob from pot(pin=10)
&voice s=saw loop=C3 env=&env lpf=300..6000 * &knob room=free(.2, 0..1, label="Space") through arpeggiator
&env map=adsr .005 .3 .4 free(.4, .02..3, label="Release")
&pebble from protocell_board(model=8) [&pads * &voice * free(.6, 0..1)]`.trim();
  const before = JSON.parse(readFileSync(join(ROOT, 'devices/pebble/device.json'), 'utf8'));
  assert.deepEqual(reading({ front: null, cells: pure, file: 'device.cells' }, before), reading(said, before));
});

test("YAML's from and through are lines of cells", () => {
  assert.equal(line('knob', { from: 'pot', pin: 10 }), '&knob from pot(pin=10)');
  assert.equal(line('pads', { from: 'touch_keys', pins: [7, 8], plays: [[0, 3, 7], 5] }), '&pads from touch_keys(pins=&(7 8), plays=&([0,3,7] 5))');
  assert.equal(line('arp', { from: 'arpeggiator', of: '&pads' }), '&arp from arpeggiator &pads');
  assert.equal(line('lead', { from: 'drone', through: ['arpeggiator', { transpose: { by: 7 } }] }), '&lead from drone through arpeggiator through transpose(by=7)');
});

test('every part of the library is a fragment cells takes as it is', () => {
  const resolve = (id, ...rest) => parts[id]?.cells ?? cells.resolveSeed(id, ...rest);
  for (const [id, p] of Object.entries(parts)) {
    assert.equal(p.front.microcell, 'part', id);
    const taken = `&bar meter("4/4") step=100bpm\n&tone s=sine loop=A3\n&x from ${id}${p.front.input ? '' : ' [&tone]'}`;
    const bad = (cells.compileSource(taken, undefined, { resolve, library: cells.LIBRARY }).diagnostics ?? []).filter((d) => d.severity === 'error');
    assert.deepEqual(bad.map((d) => d.message), [], id);
  }
});

test('comments are left out of a piece, a sharp and a text are not', () => {
  const f = reading({ front: BOARD, cells: `# A name for it\n${PIECE.replace('5))', '5)) # two pads').replace('loop=C3', 'loop=C#3').replace('"Release"', '"Fall # off"')}\n// the end` });
  assert.equal(f.device.about, 'A name for it');
  assert.equal(f.play.keys[0].key, 49);
  assert.ok(f.controls.some((c) => c.label === 'Fall # off'));
});

test('an address stays with its control; one that goes is never given again', () => {
  const first = reading({ front: BOARD, cells: PIECE });
  const at = (f) => Object.fromEntries(f.controls.map((c) => [c.id, c.nrpn]));
  assert.deepEqual(Object.values(at(first)), [1, 2, 3, 4]);
  const less = reading({ front: BOARD, cells: PIECE.replace('lpf=free(800, 200..4000) ', '') }, first);
  assert.equal(at(less).release, at(first).release);
  assert.equal(less.retired[at(first).lpf], 'lpf');
  assert.deepEqual(pinned(first, less), []);
  const more = reading({ front: BOARD, cells: PIECE.replace('lpf=free(800, 200..4000)', 'room=free(.2, 0..1)') }, less);
  assert.equal(at(more).room, 5);
  assert.equal(at(reading({ front: BOARD, cells: PIECE }, more)).lpf, at(first).lpf); // (it is back: its own again)
});

test("a piece's mistakes are said where they are", () => {
  unread({ front: BOARD, line: 10, cells: PIECE.replace('s=saw', 's=sew') }, /line 12: /);
  unread({ front: BOARD, cells: PIECE.replace('7 8', '7 8 9') }, /&pads: 3 pins and 2 steps to play/);
  unread({ front: { ...BOARD, controls: { lfp: { cc: 74 } } }, cells: PIECE }, /controls\.lfp: the piece has no such control \(tempo, volume, lpf, release\)/);
  unread({ front: { ...BOARD, inputs: { knob: { from: 'pot', pin: 10 } } }, cells: PIECE }, /&knob moves nothing of &voice/);
  unread({ front: { ...BOARD, inputs: { knob: { from: 'pott', pin: 10 } } }, cells: PIECE }, /"&knob from pott\(pin=10\)", from its YAML: /);
  unread({ front: BOARD, cells: PIECE.replace('* .6', '* .6, &pads * &voice') }, /a device plays \[its keys \* a voice\]/);
  unread({ front: { ...BOARD, device: { model: 8 } }, cells: PIECE }, /a board's part/);
  unread({ front: BOARD, cells: PIECE.replace('7 8', '2 8') }, /GPIO 2/);
});

test('front matter stands between two lines of ---', () => {
  assert.deepEqual(split('---\na: 1\n---\n\n&x 0\n'), { front: { a: 1 }, cells: '&x 0', line: 5 });
  assert.deepEqual(split('---\na: 1\n---\n').cells, '');
  assert.throws(() => split('a: 1\n'), /starts with ---/);
});
