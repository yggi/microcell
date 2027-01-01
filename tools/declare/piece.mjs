// The cells front: a device's piece taken apart into what a device runs. Two ways in, one way on:
//   lines()    YAML's `from` and `through` written as the lines of cells they mean, so both are resolved by cells alone
//   takePiece() the piece read: which parts of the library it takes and on which pins; its voice as an instrument the
//              keys play; what its pads' notes pass before that as a processor; and each slider and pot, what it sets
// Pure: cells (cells.mjs) and the parts (file.mjs) are handed in.
import { DeclarationError } from './file.mjs';

const TURNED = ['lpf', 'lpq', 'hpf', 'hpq', 'bpf', 'bpq', 'delay', 'room']; // what a knob moves while a note sounds (cells decision 123)
const NOTE = /&([A-Za-z_]\w*)/g;
const title = (s) => { const t = String(s).replace(/_/g, ' '); return t[0].toUpperCase() + t.slice(1); };
const slug = (s) => String(s).toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_|_$/g, '');
const round = (x) => Number(x.toPrecision(6));

// ---- YAML's from and through, as cells

/** A YAML value as an argument of cells: a number, a list as a cell of its own, text as it is. */
const step = (v) => (Array.isArray(v) ? `[${v.join(',')}]` : String(v));
const argument = (v) => (Array.isArray(v) ? `&(${v.map(step).join(' ')})` : String(v));
const call = (id, args) => `${id}${Object.keys(args).length ? `(${Object.entries(args).map(([k, v]) => `${k}=${argument(v)}`).join(', ')})` : ''}`;
const taken = (x) => (typeof x === 'string' ? x : Object.entries(x).map(([id, args]) => call(id, args ?? {})).join(' through '));

/** `knob: {from: pot, pin: 10}` is `&knob from pot(pin=10)`; `of` is what it is given, `through` a list. */
export function line(name, { from, of, through = [], ...args }) {
  return [`&${name}`, ...(from ? ['from', call(from, args)] : []), ...(of ? [of] : []), ...[through].flat().map((x) => `through ${taken(x)}`)].join(' ');
}

// ---- the piece read

/** Without its comments (`#` or `//` to the line's end, outside quotes), its lines where they were. */
const bare = (text) =>
  text.split('\n').map((l) => l.replace(/^((?:[^"#/]|"[^"]*"|\/(?!\/)|(?<=\S)#)*?)(?:(?:(?<=^|\s)#|\/\/).*)?$/, '$1').trimEnd()).join('\n');

/** Its cells' lines by name, in order, once every `from` is written out. */
function linesOf(text) {
  const out = new Map();
  let at = null;
  for (const l of text.split('\n')) {
    const name = /^&([A-Za-z_]\w*)/.exec(l)?.[1];
    if (name && !/^&\w+ from \(/.test(l)) out.set((at = name), l);
    else if (at && /^\s+\S/.test(l)) out.set(at, `${out.get(at)}\n${l}`);
  }
  return out;
}
const readsOf = (l) => [...l.replace(/^&\w+/, '').matchAll(NOTE)].map((m) => m[1]);
/** `name` and every cell it reads. */
function closure(lines, name, stop = new Set()) {
  const seen = new Set();
  const visit = (n) => {
    if (seen.has(n) || stop.has(n) || !lines.has(n)) return;
    seen.add(n);
    readsOf(lines.get(n)).forEach(visit);
  };
  visit(name);
  return [...lines.keys()].filter((n) => seen.has(n));
}

/** A list argument's steps, each a list of semitones: `&([0,3,7] 5)`, or a cell of the piece's. */
function steps(value, lines, bad) {
  const text = /^&\((.*)\)$/s.exec(value)?.[1] ?? (value.startsWith('&') ? lines.get(value.slice(1))?.replace(/^&\w+\s+/, '') : value);
  const out = (text?.match(/\[[^\]]*\]|[^\s[\]]+/g) ?? []).map((s) => s.replace(/[[\]]/g, '').split(',').map(Number));
  if (!out.length || out.flat().some((n) => !Number.isFinite(n))) { bad(`${value} is no list of numbers`); return []; }
  return out;
}

/**
 * A device's piece, for the plain form. `said` is cells, `parts` the library's. Gives
 *   board     the part its sound goes through, with the arguments given it; null where it has none
 *   inputs    each part taken that is an input: { id, part, is, pins, plays }
 *   play      bpm, the instrument and the processor as bytecode
 *   controls  what a performer sets, in order: { id, label, group, type, lo, hi, def, options, unit, sets }
 */
export function takePiece(cells, said, parts, { name, where = (l) => `line ${l}` }) {
  const text = bare(said);
  const problems = [];
  const bad = (what) => void problems.push(`${name}: ${what}`);
  const stop = () => { throw new DeclarationError(problems); };
  const resolve = (id, ...rest) => parts[id]?.cells ?? cells.resolveSeed(id, ...rest);
  const O = { resolve, library: cells.LIBRARY };

  const first = cells.compileSource(text, undefined, O);
  for (const d of first.diagnostics ?? []) if (d.severity === 'error') bad(`${where(d.span?.line ?? d.line ?? 1)}: ${d.message}`);
  if (problems.length) stop();

  // ---- the parts it takes
  const written = linesOf(text);
  const inputs = [];
  let board = null;
  for (const r of cells.references(text)) {
    const part = parts[r.id];
    if (!part) continue;
    const args = Object.fromEntries((r.args ?? []).map((a) => [a.name, a.value]));
    const id = r.names?.[0]?.slice(1);
    if (!part.front.input) {
      if (board) bad(`its sound goes through both ${board.part} and ${r.id}`);
      board = { part: r.id, cell: id, args };
      continue;
    }
    const i = part.front.input;
    const list = (k) => (args[i[k]] === undefined ? (bad(`&${id} from ${r.id} needs ${i[k]}=`), []) : steps(args[i[k]], written, bad));
    const pins = list('pins').flat();
    const input = { id, part: r.id, is: i.is, pins };
    if (i.plays) {
      input.plays = list('plays');
      if (input.plays.length !== pins.length) bad(`&${id}: ${pins.length} pins and ${input.plays.length} steps to play: one each`);
    }
    inputs.push(input);
  }

  // ---- `through` on a voice, as the cell it means: what the voice plays goes through it first (cells decision 148)
  const passed = new Map();
  let flat = text;
  for (const t of cells.throughLines(text).reverse()) {
    const ls = flat.split('\n');
    ls[t.span.line - 1] = ls[t.span.line - 1].slice(0, t.span.col - 1);
    flat = ls.join('\n');
    for (const v of t.voices) passed.set(v, t.through);
  }
  const lines = linesOf(cells.expand(flat, resolve));
  const parsed = new Map(cells.parse([...lines.values()].join('\n')).cells.map((c) => [c.name, c]));

  // ---- what is heard: notes * levels * a voice * a level
  const pads = inputs.filter((i) => i.plays), pots = inputs.filter((i) => !i.plays);
  if (pads.length > 1) bad(`its keys are ${pads.map((p) => `&${p.id}`).join(' and ')}: one of them yet`);
  const card = [...parsed.values()].filter((c) => c.map?.kind === 'sample');
  if (card.length !== 1) { bad(card.length ? 'it has more than one cell that is heard (map=sample)' : 'nothing in it is heard: a cell map=sample, or one from a board'); stop(); }
  let heard = card[0];
  const mixOf = (c) => c?.braid?.kind === 'list' && c.braid.tokens.length === 1 && c.braid.tokens[0].atom.kind === 'mix' ? c.braid.tokens[0].atom.exprs : null;
  for (let m = mixOf(heard); m?.length === 1 && m[0].k === 'ref' && mixOf(parsed.get(m[0].ref.name)); m = mixOf(heard)) heard = parsed.get(m[0].ref.name);
  const mix = mixOf(heard);
  const factors = mix?.length === 1 ? (mix[0].k === 'prod' ? mix[0].factors : [mix[0]]) : [];
  const SAYS = 'a device plays [its keys * a voice], with levels beside them';
  const key = pads[0]?.id;
  const voices = [], notes = [];
  let gain = 1;
  for (const f of factors) {
    if (f.k === 'num') { gain *= f.value; continue; }
    const n = f.k === 'ref' ? f.ref.name : null;
    const c = parsed.get(n);
    if (!c) { bad(`${SAYS}; it has a ${f.k} there`); continue; }
    if (c.map?.kind === 'amp') bad(`&${n} is a level in what is heard: a key's own velocity is that yet, a slider (free) the volume`);
    else if (key && closure(lines, n).includes(key)) notes.push(n);
    else voices.push(n);
  }
  if (voices.length !== 1 || notes.length > 1 || (key && !notes.length)) { bad(`&${heard.name}: ${SAYS}`); stop(); }
  const voice = voices[0];
  const bar = [...parsed.values()].find((c) => c.braid?.signature);
  if (problems.length) stop();

  // ---- its sliders as the piece names them
  const sliders = new Map(cells.controlsOf(first, text).map((c) => [c.address, c]));
  const controls = [];
  const used = new Set();
  const control = (said, group, sets, more) => {
    let id = slug(said);
    if (used.has(id)) id = slug(`${sets.cell ?? group} ${said}`);
    if (used.has(id)) bad(`two controls are ${id}: give one a label`);
    used.add(id);
    controls.push({ id, label: title(said), group, type: 'float', ...more, sets });
  };
  const saying = (f, n) => f.label ?? sliders.get(`${n}/param:${f.param}`)?.label ?? (['value', 'by'].includes(f.param) ? n.split('_').pop() : f.param ?? n);

  // the clock's: its bar's rate
  let bpm = 120;
  if (bar) {
    const free = bar.frees?.find((f) => f.key === 'step');
    bpm = round(free ? free.value / 60 : bar.step.perSecond * 60);
    if (free) control(free.label ?? 'Tempo', 'Clock', { what: 'tempo' }, { lo: round(free.lo / 60), hi: round(free.hi / 60), def: bpm, unit: 'bpm' });
  }
  const loud = heard.frees?.find((f) => f.key === 'gain');
  control(loud?.label ?? 'Volume', 'Output', { what: 'volume' }, { lo: loud?.lo ?? 0, hi: loud?.hi ?? 1, def: round(gain) });
  if (!(gain >= 0 && gain <= 1)) bad(`its volume is ${gain}: 0 to 1`);

  // ---- the instrument: the voice and what it reads, each pot and each slider that can move as it sounds a knob
  const mine = closure(lines, voice);
  if (key && mine.includes(key)) bad(`&${voice} reads &${key}: a voice is played by its keys alone`);
  const sound = new Map(mine.map((n) => [n, lines.get(n)]));
  const keep = new Set(mine);
  for (const p of pots) {
    if (!sound.has(p.id)) { bad(`&${p.id} moves nothing of &${voice}: a filter's or a send's range times it, lpf=300..6000 * &${p.id}`); continue; }
    const at = parsed.get(p.id).braid.tokens[0].atom.value;
    sound.set(p.id, `&${p.id} ${at}`);
    control(p.id, 'Inputs', { what: 'knob', cell: p.id }, { lo: 0, hi: 1, def: at, input: p.id });
  }
  for (const n of mine)
    for (const f of parsed.get(n).frees ?? []) {
      if (f.key !== 'param' || !TURNED.includes(f.param) || !(f.hi > f.lo)) continue;
      const knob = `${n}_${f.param}`;
      const value = round((f.value - f.lo) / (f.hi - f.lo));
      sound.set(n, sound.get(n).replace(new RegExp(`(\\s${f.param}=)free\\((?:[^()"]|"[^"]*")*\\)`), (_, k) => `${k}${f.lo}..${f.hi} * &${knob}`));
      sound.set(knob, `&${knob} ${value}`);
      keep.add(knob);
      control(saying(f, n), 'Sound', { what: 'knob', cell: knob, lo: f.lo, hi: f.hi }, { lo: f.lo, hi: f.hi, def: f.value, ...(f.unit ? { unit: f.unit } : {}) });
    }
  const instrument = built(cells, [...sound.values()].join('\n'), [...keep], O, bad, `&${voice}`);
  for (const c of instrument.controls) control(c.label, 'Sound', { what: 'instrument', at: c.at, cell: c.cell }, c.says);

  // ---- the processor: what the keys pass before it, over cells' contract (docs/language/processors.md)
  let processor = null;
  const through = passed.get(voice) ?? [];
  if (key && (through.length || notes[0] !== key)) {
    const ls = new Map(closure(lines, notes[0], new Set([key])).map((n) => [n, lines.get(n)]));
    let last = notes[0];
    for (const t of through) {
      const n = `${voice}_${t.id}`;
      const args = t.args?.length ? `(${t.args.map((a) => `${a.name}=${a.value}`).join(', ')})` : '';
      ls.set(n, `&${n} from ${t.id}${args} &${last}`);
      last = n;
    }
    const renamed = [...ls.values()].map((l) => l.replace(new RegExp(`&${key}\\b`, 'g'), '&in'));
    const time = bar ? lines.get(bar.name).replace(/^&\w+/, '&bar').replace(/\sstep=(free\((?:[^()"]|"[^"]*")*\)|\S+)/, ' step=120bpm') : '&bar meter("4/4") step=120bpm';
    const source = [
      '&keys from (&in, &inLevel, &bar)', time, '&in step=1m [0,4,7] [-3,0,4]', '&inLevel map=amp step=1m 1 .6', '&carrier loop=C4',
      ...renamed.filter((l) => !bar || !new RegExp(`^&${bar.name}\\b`).test(l)), `&keys map=midi [&${last === key ? 'in' : last} * &inLevel * &carrier]`,
    ].join('\n');
    const wrong = (cells.compileSource(source, undefined, O).diagnostics ?? []).filter((d) => d.severity === 'error');
    if (wrong.length) { wrong.forEach((d) => bad(`what its keys pass: ${d.message}`)); stop(); }
    const wide = inPlace(cells.expand(source, resolve));
    processor = built(cells, wide, ['in', 'inLevel', ...cells.parse(wide).cells.filter((c) => c.frees?.length).map((c) => c.name)], O, bad, 'what its keys pass');
    for (const c of processor.controls) control(c.label, 'Notes', { what: 'processor', at: c.at, cell: c.cell }, c.says);
  }
  if (problems.length) stop();
  const code = ({ core, bytes }) => ({ core: core.split('\n'), code: Buffer.from(bytes).toString('base64') });
  return { board, inputs, play: { cells: cells.version, bpm, key: keyOf(instrument.core, voice), voice, instrument: code(instrument), ...(processor ? { processor: code(processor) } : {}) }, controls };
}

/**
 * A number a piece reads from a cell as it is built (a line's word as a choice, a figure's order and laps), written
 * where it is read: microcell's interpreter reads it there, its slider with it, and not yet through a cell.
 */
function inPlace(text) {
  const lines = linesOf(text);
  const number = (n) => /^&\w+\s+(free\(-?[\d.]+,(?:[^()"]|"[^"]*")*\)|-?[\d.]+)\s*$/.exec(lines.get(n) ?? '')?.[1];
  const gone = new Set();
  const put = (said, n) => (number(n) ? (gone.add(n), number(n)) : said);
  const out = [...lines].map(([n, l]) => [n, l
    .replace(/(\s(?:gaps|each|lead|mirror|off|edge|hold|snap)=)(&(\w+))/g, (_, k, said, r) => `${k}${put(said, r)}`)
    .replace(/(\sfigure\()([^()]*)\)/, (_, k, args) => `${k}${args.replace(NOTE, put)})`)]);
  const still = new Set(out.flatMap(([, l]) => readsOf(l)));
  return [...text.split('\n').filter((l) => /^&\w+ from \(/.test(l)), ...out.filter(([n]) => !gone.has(n) || still.has(n)).map(([, l]) => l)].join('\n');
}

/** The MIDI note a voice is written at, which 0 semitones plays: its loop in the core, C4 where it has none. */
function keyOf(core, voice) {
  const hz = Number(new RegExp(`^&${voice}\\b.*\\sloop=([\\d.]+)`, 'm').exec(core)?.[1]);
  return hz > 0 ? Math.round(69 + 12 * Math.log2(hz / 440)) : 60;
}

/** A text as core and bytecode, with its sliders: each what it is for a host, and its place among the bytecode's own. */
function built(cells, text, keep, O, bad, what) {
  const { source: core } = cells.toCore(text, { ...O, interface: keep });
  const bytes = cells.encodeCore(core, { cells: cells.version.slice(1) });
  const known = cells.coreHeader(bytes).controls;
  const controls = cells.controlsOf(cells.compileSource(text, undefined, O), text).flatMap((c) => {
    const at = known.findIndex((k) => k.address === c.address);
    const s = c.spec;
    if (at < 0 || !s || typeof s.value !== 'number') { bad(`${what}: the slider ${c.label} can't be set on a device yet`); return []; }
    const k = known[at];
    const says = c.choices?.length
      ? { type: 'enum', lo: 0, hi: c.choices.length - 1, def: s.value, options: c.choices }
      : { type: k.whole ? 'int' : 'float', lo: s.lo, hi: s.hi, def: s.value, ...(s.unit ? { unit: s.unit } : {}) };
    return [{ label: c.label, cell: c.cell, at, says }];
  });
  return { core, bytes, controls };
}
