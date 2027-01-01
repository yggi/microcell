// A device's declaration, in either form, to its plain form. YAML alone goes to yaml.mjs as it is. Where there is a piece
// of cells, or the YAML takes a part of the library (`from`), the two are joined first:
//   1. the YAML's `from` and `through` lines are written as cells, under the piece (piece.mjs line())
//   2. cells resolves them, the library's parts beside its own fragments, and the piece is taken apart (takePiece())
//   3. what the parts say of their pins, and the board's part of everything else, is filled in, and yaml.mjs checks it all
// So a device written in cells alone and the same one in YAML over cells have the same plain form.
import { DeclarationError } from './file.mjs';
import { line, takePiece } from './piece.mjs';
import { fromYaml } from './yaml.mjs';

const title = (s) => s[0].toUpperCase() + s.slice(1);
/** What a board's part may say for the device that takes it, under what the device says itself. */
const PACKED = ['build', 'usb', 'network', 'boards', 'output'];

/** The comment a piece starts with. */
const opening = (text) => {
  const out = [];
  for (const l of text.split('\n')) {
    const m = /^\s*(?:#+|\/\/)\s?(.*)$/.exec(l);
    if (!m) break;
    out.push(m[1]);
  }
  return out.join('\n').trim();
};

/** The addresses of a piece's controls: each as it was, a new one the next that nothing ever had. */
function addressed(controls, before, retired) {
  const was = new Map([...Object.entries(before?.retired ?? {}).map(([n, id]) => [id, Number(n)]), ...(before?.controls ?? []).map((c) => [c.id, c.nrpn])]);
  let next = Math.max(0, ...was.values(), ...Object.keys(retired).map(Number), ...controls.map((c) => c.nrpn ?? 0)) + 1;
  return controls.map((c) => ({ ...c, nrpn: c.nrpn ?? was.get(c.id) ?? next++ }));
}

/**
 * `decl` is file.mjs's readDevice(), `before` the plain form committed (null: none), `parts` the library's, `cells` what
 * loadCells() gives (needed only where needsCells() says so).
 */
export function formFrom(id, decl, { boards, engines, parts, cells, before = null }) {
  const front = structuredClone(decl.front ?? { microcell: 1, device: {} });
  front.device = { id, label: title(id), version: '0.1.0', ...front.device };
  if (front.device.id !== id) throw new DeclarationError([`device: id must be "${id}", its folder's name`]);
  const { from, ...device } = front.device;
  front.device = device;
  if (!needsCells(decl)) return packed(front, from, parts, boards, engines);

  // ---- 1. the YAML's lines of cells
  const { inputs = {}, voices = {}, controls: said = {}, ...rest } = front;
  const plainInputs = Object.entries(inputs).filter(([, i]) => !i?.from);
  if (plainInputs.length) throw new DeclarationError(plainInputs.map(([k]) => `inputs.${k}: from is missing: the library's part it is (${Object.keys(parts).join(', ')})`));
  const shown = {};
  const added = [...Object.entries(inputs), ...Object.entries(voices)].map(([name, { label, ...i }]) => {
    if (label) shown[name] = label;
    return line(name, i);
  });
  const text = [decl.cells, ...added].filter(Boolean).join('\n');
  const own = decl.cells.split('\n').length;

  // ---- 2. the piece
  const where = (l) => (l <= own ? `line ${decl.line + l - 1}` : `"${added[l - own - 1]}", from its YAML`);
  const piece = takePiece(cells, text, parts, { name: decl.file, where });
  const board = piece.board?.part ?? from;
  if (from && from !== board) throw new DeclarationError([`device: from ${from}, but its piece is heard through ${board}`]);
  const problems = [];
  for (const [k, v] of Object.entries(piece.board?.args ?? {})) {
    const value = /^".*"$/.test(v) ? v.slice(1, -1) : Number(v);
    if (front.device[k] !== undefined && decl.front?.device?.[k] !== undefined && front.device[k] !== value) problems.push(`device: ${k} is ${front.device[k]} and, in its piece, ${v}`);
    front.device[k] = value;
  }
  if (!front.device.about) front.device.about = opening(decl.cells);

  // ---- 3. filled in
  for (const k of Object.keys(said)) if (!piece.controls.some((c) => c.id === k)) problems.push(`controls.${k}: the piece has no such control (${piece.controls.map((c) => c.id).join(', ')})`);
  for (const [k, c] of Object.entries(said))
    for (const key of Object.keys(c)) if (!['nrpn', 'cc', 'label', 'group', 'hidden', 'unit'].includes(key)) problems.push(`controls.${k}: "${key}" is the piece's to say, or not one of nrpn, cc, label, group, hidden, unit`);
  if (problems.length) throw new DeclarationError(problems);
  const controls = addressed(piece.controls.map((c) => ({ ...(c.sets.what === 'volume' ? { cc: 7 } : {}), ...c, ...(c.input && shown[c.input] ? { label: shown[c.input] } : {}), ...said[c.id] })), before, front.retired ?? {});
  const retired = { ...before?.retired, ...front.retired };
  for (const c of before?.controls ?? []) if (!controls.some((n) => n.id === c.id || n.nrpn === c.nrpn)) retired[c.nrpn] = c.id;
  for (const c of controls) if (retired[c.nrpn] === c.id) delete retired[c.nrpn];

  const pins = Object.fromEntries(piece.inputs.map((i) => [i.id, i.pins.length === 1 && !i.plays ? i.pins[0] : i.pins]));
  const d = {
    ...rest,
    inputs: Object.fromEntries(piece.inputs.map((i) => [i.id, { is: i.is, pins: [i.id], ...(i.plays ? { count: i.pins.length } : {}), label: shown[i.id] ?? title(i.id) }])),
    routes: rest.routes ?? controls.filter((c) => c.input).map((c) => ({ from: c.input, to: `control ${c.id}` })),
    controls: Object.fromEntries(controls.map(({ id: cid, lo, hi, def, options, sets, input, ...c }) => [
      cid,
      { ...c, ...(options ? { options, default: options[def] } : { range: [lo, hi], default: def }), ...(input ? { keep: false } : {}) },
    ])),
    retired,
  };
  const output = parts[board]?.front.output;
  if (output !== 'i2s') throw new DeclarationError([`device: a piece is heard through a board's part that says how, output: i2s (device: {from: protocell_board})`]);
  const form = packed(d, board, parts, boards, engines, pins);
  for (const b of form.boards)
    for (const need of ['i2s_data', 'i2s_bit_clock', 'i2s_word_clock'])
      if (!b.pins[need]) throw new DeclarationError([`boards.${b.board}: output i2s needs a pin ${need}`]);
  const { bpm, key, voice, instrument, processor, cells: version } = piece.play;
  return {
    ...form,
    play: {
      cells: version, output, bpm, voice, instrument, ...(processor ? { processor } : {}),
      keys: piece.inputs.filter((i) => i.plays).map((i) => ({ input: i.id, key, plays: i.plays })),
      sets: Object.fromEntries(controls.map((c) => [c.id, c.sets])),
    },
  };
}

/** Whether a declaration takes cells to read: it has a piece, or an input from the library beside one. */
export const needsCells = (decl) => !!decl.cells || !!decl.front?.voices;

/** yaml.mjs's reading, with what the board's part says under what the device says, and the inputs' own pins on each board. */
function packed(d, from, parts, boards, engines, pins = {}) {
  let out = { ...d };
  if (from) {
    const part = parts[from];
    if (!part || part.front.input) throw new DeclarationError([`device: no board "${from}" among the library's parts (${Object.keys(parts).filter((p) => !parts[p].front.input).join(', ')})`]);
    for (const k of PACKED) {
      if (k === 'output' || part.front[k] === undefined) continue;
      out[k] = k === 'boards' ? (d.boards ?? part.front.boards) : { ...part.front[k], ...d[k] };
    }
  }
  // (YAML alone may take an input's part too: its driver, on the pins it names)
  if (out.inputs)
    out.inputs = Object.fromEntries(
      Object.entries(out.inputs).map(([id, i]) => {
        if (!i?.from) return [id, i];
        const part = parts[i.from]?.front.input;
        if (!part) throw new DeclarationError([`inputs.${id}: no input "${i.from}" among the library's parts (${Object.keys(parts).filter((p) => parts[p].front.input).join(', ')})`]);
        const { from: _, [part.pins]: on, ...more } = i;
        return [id, { is: part.is, pins: [on ?? []].flat(), ...more }];
      }),
    );
  if (Object.keys(pins).length) {
    const taken = Object.entries(out.boards ?? {}).flatMap(([b, x]) => Object.keys(x.pins ?? {}).filter((p) => p in pins).map((p) => `boards.${b}: its pin ${p} has an input's name`));
    if (taken.length) throw new DeclarationError(taken);
    out.boards = Object.fromEntries(Object.entries(out.boards ?? {}).map(([b, x]) => [b, { ...x, pins: typeof x.pins === 'string' ? x.pins : { ...x.pins, ...pins } }]));
  }
  return fromYaml(out, { boards, engines });
}
