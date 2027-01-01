// The YAML front: devices/<device>/device.yaml read, checked and turned into the device's plain form (device.json).
// Everything after it (emit.mjs, manifest.mjs) reads the plain form alone, so another front, cells' say, is one more
// module beside this one. Pure but for reading the files.
import { existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { parse } from 'yaml';
import { CHIPS, pinProblems } from './chips.mjs';

export const FORM = 1;
const NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
/** Options said by name. */
export const OPTIONS = { notes: NOTES, 'channels or off': ['Off', ...Array.from({ length: 16 }, (_, i) => String(i + 1))] };
const KINDS = { touch: 'pad', analog: 'unipolar', button: 'gate', encoder: 'relative' };
const TARGETS = ['control', 'mod', 'cc', 'cc_relative', 'nrpn', 'bend', 'note', 'poly_pressure', 'channel_pressure'];
const WITH_NUMBER = ['cc', 'cc_relative', 'nrpn'];

export class DeclarationError extends Error {
  constructor(problems) { super(problems.join('\n')); this.problems = problems; }
}

export const readYaml = (file) => parse(readFileSync(file, 'utf8'));

/** A device's plain form from its declaration. `engines` is id -> an engine file's contents, `boards` boards.yaml's. */
export function fromYaml(d, { boards, engines }) {
  const problems = [];
  const bad = (where, what) => problems.push(`${where}: ${what}`);
  /** Only the keys a place knows: a misspelt one is said, not dropped. */
  const only = (where, o, keys) => {
    for (const k of Object.keys(o ?? {})) if (!keys.includes(k)) bad(where, `"${k}" is not one of ${keys.join(', ')}`);
    return o ?? {};
  };
  only('the file', d, ['microcell', 'device', 'usb', 'network', 'build', 'boards', 'snapshots', 'inputs', 'routes', 'controls', 'engines', 'retired']);
  if (d.microcell !== 1) bad('microcell', 'must be 1, the version of this format');
  const dev = only('device', d.device, ['id', 'label', 'version', 'model', 'about', 'namespace']);
  for (const k of ['id', 'label', 'version', 'model']) if (dev[k] === undefined) bad('device', `${k} is missing`);

  // ---- inputs: what the hands move, each a signal by its id
  const inputs = [];
  const needs = {};
  const drivers = [];
  const pinNames = new Set(Object.values(d.boards ?? {}).flatMap((b) => (b.pins && typeof b.pins === 'object' ? Object.keys(b.pins) : [])));
  for (const [id, raw] of Object.entries(d.inputs ?? {})) {
    const where = `inputs.${id}`;
    const i = only(where, raw, ['is', 'pin', 'pins', 'kind', 'label', 'count']);
    const pins = [i.pin ?? i.pins ?? []].flat();
    if (!(i.is in KINDS)) { bad(where, `is must be one of ${Object.keys(KINDS).join(', ')}`); continue; }
    for (const p of pins) {
      if (!pinNames.has(p)) bad(where, `no board names a pin "${p}"`);
      if (i.is === 'touch' || i.is === 'analog') needs[p] = i.is;
    }
    drivers.push({ id, is: i.is, pins });
    const each = { label: i.label ?? id, kind: i.kind ?? KINDS[i.is] };
    if (i.count) for (let n = 1; n <= i.count; n++) inputs.push({ id: `${id}.${n}`, ...each, label: `${each.label} ${n}` });
    else inputs.push({ id, ...each });
  }

  // ---- controls: the device's own, then each engine's
  const control = (where, id, scope, raw) => {
    const keys = ['nrpn', 'label', 'group', 'type', 'range', 'options', 'default', 'unit', 'cc', 'restart', 'hidden', scope === 'device' ? 'keep' : 'preset'];
    const c = only(where, raw, keys);
    const type = c.type ?? (c.options ? 'enum' : 'float');
    const out = { id, label: c.label, group: c.group, scope, type };
    if (!c.label || !c.group) bad(where, 'needs a label and a group');
    if (type === 'enum') {
      const options = typeof c.options === 'string' ? OPTIONS[c.options] : c.options;
      if (!Array.isArray(options) || !options.length) { bad(where, `options must be a list, or one of ${Object.keys(OPTIONS).join(', ')}`); return out; }
      const names = options.map(String);
      const def = c.default === undefined ? 0 : names.indexOf(String(c.default));
      if (def < 0) bad(where, `default "${c.default}" is not one of its options`);
      Object.assign(out, { lo: 0, hi: names.length - 1, def, options: names });
    } else if (type === 'bool' || type === 'trigger') {
      if (c.default !== undefined && typeof c.default !== 'boolean') bad(where, 'default must be true or false');
      Object.assign(out, { lo: 0, hi: 1, def: c.default ? 1 : 0 });
    } else if (type === 'int' || type === 'float') {
      const [lo, hi] = Array.isArray(c.range) ? c.range : [];
      const pin = /^pin\.(\w+)$/.exec(c.default)?.[1];
      if (pin && !pinNames.has(pin)) bad(where, `default: no board names a pin "${pin}"`);
      if (typeof lo !== 'number' || typeof hi !== 'number' || hi < lo) bad(where, 'range must be [low, high]');
      else if (!pin && !(c.default >= lo && c.default <= hi)) bad(where, `default must lie in ${lo} to ${hi}`);
      Object.assign(out, { lo, hi, def: pin ? { pin } : c.default });
    } else bad(where, `type must be float, int, bool, trigger, or enum (options)`);
    if (!Number.isInteger(c.nrpn) || c.nrpn < 0 || c.nrpn > 16383) bad(where, 'needs its nrpn, 0 to 16383');
    out.nrpn = c.nrpn;
    if (c.cc !== undefined) out.cc = c.cc;
    if (c.unit) out.unit = c.unit;
    if (scope === 'device' ? (c.keep ?? type !== 'trigger') : false) out.persist = true;
    if (scope !== 'device' && (c.preset ?? type !== 'trigger')) out.preset = true;
    if (c.restart) out.reboot = true;
    if (c.hidden) out.hidden = true;
    return out;
  };
  const controls = Object.entries(d.controls ?? {}).map(([id, c]) => control(`controls.${id}`, id, 'device', c));
  const carried = [];
  for (const name of d.engines ?? []) {
    const file = engines[name];
    if (!file) { bad('engines', `no engine "${name}" (lib/microcell_core/engines)`); continue; }
    for (const [id, raw] of Object.entries(file.engines)) {
      const e = only(`${name}.yaml: ${id}`, raw, ['label', 'bank', 'factory', 'controls']);
      carried.push({ id, label: e.label, bank: e.bank, factory: e.factory ?? [] });
      for (const [k, c] of Object.entries(e.controls ?? {})) controls.push(control(`${name}.yaml: ${id}.${k}`, `${id}.${k}`, id, c));
    }
  }
  const seen = new Map();
  for (const c of controls) {
    if (seen.has(c.nrpn)) bad(c.id, `nrpn 0x${c.nrpn?.toString(16)} is ${seen.get(c.nrpn)}'s`);
    seen.set(c.nrpn, c.id);
    if (c.nrpn in (d.retired ?? {})) bad(c.id, `nrpn 0x${c.nrpn.toString(16)} was ${d.retired[c.nrpn]}'s and is not used again`);
  }

  // ---- routes: where the signals go until a host says otherwise
  const routes = [];
  for (const [n, raw] of (d.routes ?? []).entries()) {
    const where = `routes ${n + 1}`;
    const r = only(where, raw, ['from', 'to', 'channel', 'range']);
    const from = String(r.from ?? '');
    const sources = inputs.filter((i) => (from.endsWith('.*') ? i.id.startsWith(from.slice(0, -1)) : i.id === from));
    if (!sources.length) bad(where, `no input "${from}"`);
    for (const s of sources)
      for (const to of [r.to].flat()) {
        const [target, number] = String(to).split(' ');
        if (!TARGETS.includes(target)) { bad(where, `"${target}" is not one of ${TARGETS.join(', ')}`); continue; }
        const route = { source: s.id, target };
        if (target === 'control' || target === 'mod') {
          if (!controls.some((c) => c.id === number)) bad(where, `no control "${number}"`);
          route.control = number;
        } else {
          route.channel = r.channel ?? 1;
          if (WITH_NUMBER.includes(target) && !/^\d+$/.test(number ?? '')) bad(where, `${target} needs its number, "${target} 16"`);
          if (number !== undefined) route.number = Number(number);
          else if (target === 'note' || target === 'poly_pressure') route.number = 'signal';
        }
        [route.lo, route.hi] = r.range ?? [0, 1];
        routes.push(route);
      }
  }

  // ---- the boards, each with its pins
  const network = d.network && only('network', d.network, ['host', 'access_point', 'password', 'power_save', 'updates']);
  const usb = only('usb', d.usb, ['name', 'maker', 'ports']);
  const build = only('build', d.build, ['platform', 'partitions', 'optimize', 'libraries', 'rollback_tests', 'native_tests']);
  for (const k of ['platform', 'partitions']) if (!build[k]) bad('build', `${k} is missing`);
  const built = [];
  for (const [board, raw] of Object.entries(d.boards ?? {})) {
    const where = `boards.${board}`;
    const b = only(where, raw, ['env', 'pins', 'define']);
    const known = boards[board];
    if (!known) { bad(where, `not in tools/declare/boards.yaml (${Object.keys(boards).join(', ')})`); continue; }
    if (!(known.chip in CHIPS)) { bad(where, `chip ${known.chip} has no pin table`); continue; }
    const as = typeof b.pins === 'string' ? built.find((x) => x.board === b.pins) : null;
    if (typeof b.pins === 'string' && !as) { bad(where, `pins: no board "${b.pins}" above it`); continue; }
    const pins = as ? as.pins : Object.fromEntries(Object.entries(b.pins ?? {}).map(([k, v]) => [k, typeof v === 'object' && !Array.isArray(v) ? v : { gpio: v }]));
    for (const p of pinNames) if (!(p in pins)) bad(where, `has no pin "${p}"`);
    for (const p of pinProblems(known.chip, pins, needs, { network: !!network, usb: true, headers: known.headers })) bad(where, p);
    built.push({ board, env: b.env ?? board, chip: known.chip, platformio: known.platformio, usb: known.usb, ...(known.flash ? { flash: known.flash } : {}), pins, define: b.define ?? as?.define ?? {} });
  }
  if (!built.length) bad('boards', 'needs one board at least');
  if (problems.length) throw new DeclarationError(problems);

  return {
    microcell: FORM,
    device: { id: dev.id, label: dev.label, version: dev.version, model: dev.model, namespace: dev.namespace ?? dev.id, about: String(dev.about ?? '').trim() },
    usb: { name: usb.name ?? dev.label, maker: usb.maker ?? 'microcell', ports: usb.ports ?? [dev.label, `${dev.label} Config`] },
    ...(network ? { network: { host: network.host ?? dev.id, access_point: network.access_point ?? `${dev.label}-Setup`, password: String(network.password ?? '12345678'), power_save: network.power_save ?? true, updates: network.updates ?? ['http'] } } : {}),
    build: { platform: build.platform, partitions: build.partitions, optimize: build.optimize ?? 2, libraries: build.libraries ?? [], rollback_tests: build.rollback_tests ?? false, native_tests: build.native_tests ?? false },
    boards: built,
    snapshots: d.snapshots ?? 0,
    drivers,
    inputs,
    routes,
    engines: carried,
    controls,
    retired: d.retired ?? {},
  };
}

/** What a new plain form breaks of the one before it: an address moved, reused or dropped without a word. */
export function pinned(before, now) {
  const out = [];
  const byId = new Map(now.controls.map((c) => [c.id, c]));
  for (const c of before.controls) {
    const n = byId.get(c.id);
    if (n && n.nrpn !== c.nrpn) out.push(`${c.id}: its nrpn was 0x${c.nrpn.toString(16)} and may not move`);
    if (!n && !(c.nrpn in now.retired)) out.push(`${c.id}: gone; say so under retired, "0x${c.nrpn.toString(16)}: ${c.id}", so that its number is not used again`);
  }
  for (const [nrpn, id] of Object.entries(before.retired ?? {})) if (!(nrpn in now.retired)) out.push(`retired ${id} (${nrpn}) may not be dropped`);
  return out;
}

/** An engine file of the library by its name, undefined where there is none. */
export function readEngine(root, name) {
  const file = join(root, 'lib/microcell_core/engines', `${name}.yaml`);
  return existsSync(file) ? readYaml(file) : undefined;
}
