import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { ROOT, declared, files, formOf } from '../declare.mjs';
import { manifest } from '../manifest.mjs';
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

test('what is written from every declaration is current', () => {
  for (const [file, text] of files(declared())) assert.ok(existsSync(file) && readFileSync(file, 'utf8') === text, `${file} is stale: npm run write`);
});

test('the plain form says the manifest the firmware compiles, byte for byte', () => {
  for (const device of declared()) {
    const form = formOf(device);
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
