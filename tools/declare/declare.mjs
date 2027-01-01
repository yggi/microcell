#!/usr/bin/env node
// Every device declared in a device.microcell or a device.cells: its plain form (device.json), then what is written from that.
//   node declare.mjs [device...]            write them
//   node declare.mjs --check                fail where a file is not what its declaration writes
//   node declare.mjs --manifest DEVICE/BOARD  the manifest that build carries, without compiling it
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { dirname, join, relative } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { loadCells } from './cells.mjs';
import { formFrom, needsCells } from './device.mjs';
import { boardHeader, declaredHeader, deviceSource, pieceHeader, platformioIni, withTargets } from './emit.mjs';
import { isDevice, readDevice, readParts } from './file.mjs';
import { manifest } from './manifest.mjs';
import { DeclarationError, pinned, readEngine, readYaml } from './yaml.mjs';

const here = dirname(fileURLToPath(import.meta.url));
export const ROOT = join(here, '../..');

export const declared = (root = ROOT) => readdirSync(join(root, 'devices')).filter((d) => isDevice(join(root, 'devices', d))).sort();

/** The plain form committed, null where there is none yet. */
const committed = (device, root) => {
  const file = join(root, 'devices', device, 'device.json');
  return existsSync(file) ? JSON.parse(readFileSync(file, 'utf8')) : null;
};

export async function formOf(device, root = ROOT) {
  const decl = readDevice(join(root, 'devices', device));
  if (!decl) throw new DeclarationError([`${device}: no device.microcell and no device.cells`]);
  return formFrom(device, decl, {
    boards: readYaml(join(here, 'boards.yaml')),
    engines: Object.fromEntries((decl.front?.engines ?? []).map((e) => [e, readEngine(root, e)])),
    parts: readParts(root),
    cells: needsCells(decl) ? await loadCells() : null,
    before: committed(device, root),
  });
}

/** Lists of plain values on one line, the rest a key a line. */
export const plain = (form) => `${JSON.stringify(form, null, 2).replace(/\[\n\s+([^[\]{}]*?)\n\s+\]/g, (_, s) => `[${s.replace(/\n\s+/g, ' ')}]`)}\n`;

/** path -> contents, for the devices named. */
export async function files(devices, root = ROOT) {
  const out = new Map();
  const targetsFile = join(root, 'tools/release/targets.json');
  let targets = JSON.parse(readFileSync(targetsFile, 'utf8'));
  for (const device of devices) {
    const at = (p) => join(root, 'devices', device, p);
    const form = await formOf(device, root);
    const before = committed(device, root);
    if (before) {
      const broken = pinned(before, form);
      if (broken.length) throw new DeclarationError(broken.map((b) => `${device}: ${b}`));
    }
    out.set(at('device.json'), plain(form));
    out.set(at('src/declared.h'), declaredHeader(form));
    if (form.play) out.set(at('src/piece.h'), pieceHeader(form)), out.set(at('src/device.cpp'), deviceSource(form));
    else out.set(at('src/declared_board.h'), boardHeader(form));
    out.set(at('platformio.ini'), platformioIni(form));
    targets = withTargets(targets, form);
  }
  out.set(targetsFile, `${JSON.stringify(targets, null, 2)}\n`);
  return out;
}

async function main(args) {
  if (args[0] === '--manifest') {
    const [device, board] = (args[1] ?? '').split('/');
    const form = await formOf(device);
    process.stdout.write(manifest(form, board ? form.boards.find((b) => b.board === board) : undefined));
    return 0;
  }
  const check = args.includes('--check');
  const named = args.filter((a) => !a.startsWith('--'));
  let stale = 0;
  for (const [file, text] of await files(named.length ? named : declared())) {
    if (existsSync(file) && readFileSync(file, 'utf8') === text) continue;
    console.log(`${check ? 'stale' : 'wrote'} ${relative(ROOT, file)}`);
    if (check) stale++;
    else mkdirSync(dirname(file), { recursive: true }), writeFileSync(file, text);
  }
  if (stale) console.error('run: node tools/declare/declare.mjs');
  return stale ? 1 : 0;
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
  try {
    process.exitCode = await main(process.argv.slice(2));
  } catch (e) {
    if (!(e instanceof DeclarationError)) throw e;
    for (const p of e.problems) console.error(p);
    process.exitCode = 1;
  }
}
