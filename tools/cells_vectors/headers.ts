// The header of every vector's bytecode as cells reads it at the pinned tag (`coreHeader`, bytecode.md): its
// signature's parameters and every control (version 2, cells decision 143), one line a vector, into <out>: the
// runner (CELLS_HEADERS) holds bytecode.h's reading of the same bytes to it.
//   node --experimental-transform-types --import <cells>/tools/node-ts.mjs headers.ts <cells> <vectors> <out>
import { readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const [cells, vectors, out] = process.argv.slice(2) as [string, string, string];
const { header } = await import(pathToFileURL(join(cells, 'src/engine/core/bytecode.ts')).href);

const PARAMETER_KINDS = ['meter', 'level', 'notes', 'harmony', 'value'];
const CONTROL_KINDS = ['number', 'choice', 'note', 'braid', 'text'];

// One vector's header as a line: the parameters, then the controls, each field by '|' (the runner writes the same).
interface Control {
  address: string; kind: string; value: number; lo: number; hi: number; unit: string;
  played: boolean; whole: boolean; log: boolean; choices?: string[]; braid?: string; text?: string;
}
function line(h: { parameters: { name: string; kind: string }[]; controls: Control[] }): string {
  const ps = h.parameters.map((p) => `${p.name}:${PARAMETER_KINDS.indexOf(p.kind)}`).join(',');
  const cs = h.controls.map((c) => {
    const flags = (c.played ? 1 : 0) | (c.whole ? 2 : 0) | (c.log ? 4 : 0);
    const tail = c.choices ? c.choices.join(',') : (c.braid ?? c.text ?? '');
    return [c.address, CONTROL_KINDS.indexOf(c.kind), flags, String(c.value), String(c.lo), String(c.hi), c.unit, tail].join('|');
  });
  return [ps, ...cs].join(' ; ');
}

const rows: string[] = [];
for (const f of readdirSync(vectors).sort()) {
  if (!f.endsWith('.json') || f === 'index.json') continue;
  const v = JSON.parse(readFileSync(join(vectors, f), 'utf8')) as { id: string; bytecode?: string };
  if (!v.bytecode) continue;
  rows.push(`${v.id}\t${line(header(new Uint8Array(Buffer.from(v.bytecode, 'base64'))))}`);
}
writeFileSync(out, rows.join('\n') + '\n');
console.log(`headers: ${rows.length} vectors`);
