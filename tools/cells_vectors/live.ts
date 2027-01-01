// Writes microcell's own live cases (live.json: pieces of profile 1 or less for the forms the examples don't cover,
// MIDI on several channels and slots, bends off a key, velocities from levels, a kit's drum notes, noise of a seed,
// voices panned and sent to an echo and the reverb; a mix a tape records or a resonator is driven by, at levels of its own;
// a sum past 1 as a share, as a level and as hertz; lengths given as times, named sums of notes in a mix, comparisons and
// digits in a sum of values, a line over a melody that rests; choices of cells and of lines, chances read from cells or
// with no seed written, lines held, gliding, moving and counted on a section's clock: yggi/microcell#245)
// as cells' native vectors are written (fixtures/native/: core, bytecode, tree, events), into the folder given second,
// with cells' own player's render and MIDI of each beside them, as pieces.ts writes the examples'.
//   node --experimental-transform-types --import <cells>/tools/node-ts.mjs live.ts <cells> <out>
import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const [cells, out] = process.argv.slice(2) as [string, string];
const from = (p: string) => import(pathToFileURL(join(cells, p)).href);
const { encode, BYTECODE_VERSION, dictionaryHash } = await from('src/engine/core/bytecode.ts');
const { treeOf, eventsOf } = await from('tools/native-vectors.ts');
const cases = JSON.parse(readFileSync(new URL('./live.json', import.meta.url), 'utf8')) as { id: string; core: string }[];
mkdirSync(out, { recursive: true });
const vectors: { id: string; kind: string }[] = [];
for (const c of cases) {
  const bytecode = Buffer.from(encode(c.core)).toString('base64');
  writeFileSync(join(out, `${c.id}.json`), JSON.stringify({ id: c.id, kind: 'example', core: c.core, bytecode, tree: treeOf(c.core), events: eventsOf(c.core) }) + '\n');
  vectors.push({ id: c.id, kind: 'example' });
}
writeFileSync(join(out, 'index.json'), JSON.stringify({ bytecode: BYTECODE_VERSION, dictionary: dictionaryHash().toString(16), vectors }, null, 1) + '\n');
// (each one's render and MIDI, by pieces.ts over this folder)
const pieces = fileURLToPath(new URL('./pieces.ts', import.meta.url));
execFileSync(process.execPath, ['--experimental-transform-types', '--no-warnings', '--import', join(cells, 'tools/node-ts.mjs'), pieces, cells, out, out], { stdio: 'inherit' });
console.log(`${vectors.length} live cases written by cells into ${out}`);
