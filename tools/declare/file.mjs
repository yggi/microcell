// A device's or a part's file, in either of its two forms:
//   <name>.microcell   YAML between two lines of ---, then, where there is one, a piece of cells
//   <name>.cells       a piece of cells alone, as every cells tool reads it
// A .cells file is never given front matter: cells, its studio and its library would refuse it.
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { parse } from 'yaml';

export class DeclarationError extends Error {
  constructor(problems) { super(problems.join('\n')); this.problems = problems; }
}

/** `{ front, cells, line }` of a .microcell's text: its YAML read, its piece ('' for none), the line that starts on. */
export function split(text, name = 'the file') {
  const m = /^---[ \t]*\r?\n([\s\S]*?)\r?\n?^---[ \t]*(?:\r?\n|$)/m.exec(text);
  if (!m || m.index !== 0) throw new DeclarationError([`${name}: starts with --- and ends its YAML with another ---`]);
  const rest = text.slice(m[0].length);
  const blank = /^(?:[ \t]*\r?\n)*/.exec(rest)[0];
  return { front: parse(m[1]) ?? {}, cells: rest.trim(), line: (m[0] + blank).split('\n').length };
}

/** A device's declaration: `{ front, cells, line, file }`, or null where the folder has none. */
export function readDevice(dir) {
  const [yaml, cells] = ['device.microcell', 'device.cells'].map((f) => join(dir, f));
  if (existsSync(yaml) && existsSync(cells)) throw new DeclarationError([`${dir}: a device.microcell and a device.cells: one of them`]);
  if (existsSync(yaml)) return { ...split(readFileSync(yaml, 'utf8'), yaml), file: 'device.microcell' };
  if (existsSync(cells)) return { front: null, cells: readFileSync(cells, 'utf8').trim(), line: 1, file: 'device.cells' };
  return null;
}
export const isDevice = (dir) => ['device.microcell', 'device.cells'].some((f) => existsSync(join(dir, f)));

/** The library's parts, id -> { front, cells }. */
export function readParts(root) {
  const dir = join(root, 'lib/microcell_core/parts');
  return Object.fromEntries(
    readdirSync(dir).filter((f) => f.endsWith('.microcell')).sort().map((f) => [f.slice(0, -'.microcell'.length), split(readFileSync(join(dir, f), 'utf8'), join(dir, f))]),
  );
}
