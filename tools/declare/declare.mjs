#!/usr/bin/env node
// Every device declared in a device.yaml: its plain form (device.json), then what is written from that.
//   node declare.mjs [device...]            write them
//   node declare.mjs --check                fail where a file is not what its declaration writes
//   node declare.mjs --manifest DEVICE/BOARD  the manifest that build carries, without compiling it
import { existsSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { dirname, join, relative } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { boardHeader, declaredHeader, platformioIni, withTargets } from './emit.mjs';
import { manifest } from './manifest.mjs';
import { DeclarationError, fromYaml, pinned, readEngine, readYaml } from './yaml.mjs';

const here = dirname(fileURLToPath(import.meta.url));
export const ROOT = join(here, '../..');

export const declared = (root = ROOT) => readdirSync(join(root, 'devices')).filter((d) => existsSync(join(root, 'devices', d, 'device.yaml'))).sort();

export function formOf(device, root = ROOT) {
  const d = readYaml(join(root, 'devices', device, 'device.yaml'));
  if (d.device?.id !== device) throw new DeclarationError([`device: id must be "${device}", its folder's name`]);
  const engines = Object.fromEntries((d.engines ?? []).map((e) => [e, readEngine(root, e)]));
  return fromYaml(d, { boards: readYaml(join(here, 'boards.yaml')), engines });
}

/** Lists of plain values on one line, the rest a key a line. */
export const plain = (form) => `${JSON.stringify(form, null, 2).replace(/\[\n\s+([^[\]{}]*?)\n\s+\]/g, (_, s) => `[${s.replace(/\n\s+/g, ' ')}]`)}\n`;

/** path -> contents, for the devices named. */
export function files(devices, root = ROOT) {
  const out = new Map();
  const targetsFile = join(root, 'tools/release/targets.json');
  let targets = JSON.parse(readFileSync(targetsFile, 'utf8'));
  for (const device of devices) {
    const at = (p) => join(root, 'devices', device, p);
    const form = formOf(device, root);
    if (existsSync(at('device.json'))) {
      const broken = pinned(JSON.parse(readFileSync(at('device.json'), 'utf8')), form);
      if (broken.length) throw new DeclarationError(broken.map((b) => `${device}: ${b}`));
    }
    out.set(at('device.json'), plain(form));
    out.set(at('src/declared.h'), declaredHeader(form));
    out.set(at('src/declared_board.h'), boardHeader(form));
    out.set(at('platformio.ini'), platformioIni(form));
    targets = withTargets(targets, form);
  }
  out.set(targetsFile, `${JSON.stringify(targets, null, 2)}\n`);
  return out;
}

function main(args) {
  if (args[0] === '--manifest') {
    const [device, board] = (args[1] ?? '').split('/');
    const form = formOf(device);
    process.stdout.write(manifest(form, board ? form.boards.find((b) => b.board === board) : undefined));
    return 0;
  }
  const check = args.includes('--check');
  const named = args.filter((a) => !a.startsWith('--'));
  let stale = 0;
  for (const [file, text] of files(named.length ? named : declared())) {
    if (existsSync(file) && readFileSync(file, 'utf8') === text) continue;
    console.log(`${check ? 'stale' : 'wrote'} ${relative(ROOT, file)}`);
    if (check) stale++;
    else writeFileSync(file, text);
  }
  if (stale) console.error('run: node tools/declare/declare.mjs');
  return stale ? 1 : 0;
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
  try {
    process.exitCode = main(process.argv.slice(2));
  } catch (e) {
    if (!(e instanceof DeclarationError)) throw e;
    for (const p of e.problems) console.error(p);
    process.exitCode = 1;
  }
}
