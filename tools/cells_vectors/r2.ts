// Renders microcell's own cases (r2.json: cores using the forms the seed instruments don't, FM, the ladder, 24 dB
// filters, a compressor, pink and brown noise, pan, a softer key, knobs turned mid-note) with yggi/cells at the pinned tag, written as cells'
// native vectors are (fixtures/native/), into the folder given second: each core, its bytecode, its tree, the key
// pressed at 0 into the core on a card of its own under a resting line (cells' `pressedPiece`, yggi/cells#1198) and
// let go at 0.25 s, the mix's left channel for 0.5 s at 48 kHz.
//   node --experimental-transform-types --import <cells>/tools/node-ts.mjs r2.ts <cells> <out>
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const [cells, out] = process.argv.slice(2) as [string, string];
const from = (p: string) => import(pathToFileURL(join(cells, p)).href);
const { encode, BYTECODE_VERSION, dictionaryHash } = await from('src/engine/core/bytecode.ts');
const { createPlayer } = await from('src/engine/player.ts');
const { treeOf } = await from('tools/native-vectors.ts');

const RATE = 48000;
const SECONDS = 0.5;
const RELEASE = 0.25;
const CHUNK = 2048;
const cases = JSON.parse(readFileSync(new URL('./r2.json', import.meta.url), 'utf8')) as { id: string; voice: string; core: string; velocity?: number; turns?: [string, number, number][] }[];
mkdirSync(out, { recursive: true });
const vectors: { id: string; kind: string; voice: string }[] = [];
for (const c of cases) {
  const load = `${c.core}\n&pressRest step=1 ~\n&pressOut map=sample postgain=.4 [&pressRest * &${c.voice}]`;  // (.4: a master of 1 at the card's scale, as cells' pressedPiece)
  const velocity = c.velocity ?? 1;
  const player = createPlayer();
  if (!player.load(load, 0).ok) throw new Error(`${c.id} doesn't load`);
  if (!player.press(c.voice, undefined, velocity, 0).ok) throw new Error(`${c.id}: &${c.voice} takes no key`);
  const total = Math.round(SECONDS * RATE);
  const mix = new Float32Array(total);
  let released = false;
  const turns = [...(c.turns ?? [])];
  for (let at = 0; at < total; at += CHUNK) {
    const n = Math.min(CHUNK, total - at);
    // (a knob turned as a host turns it: before the chunk its time falls in, for that time)
    while (turns.length && turns[0]![2] < (at + n) / RATE) {
      const [cell, value, when] = turns.shift()!;
      if (!player.knob(cell, value, when)) throw new Error(`${c.id}: no knob ${cell}`);
    }
    if (!released && (at + n) / RATE > RELEASE) released = player.release(c.voice, undefined, RELEASE) || true;
    mix.set(player.render(n).mix[0], at);
  }
  const press = { voice: c.voice, load, key: null, velocity, at: 0, release: RELEASE, seconds: SECONDS, rate: RATE, turns: c.turns ?? [] };
  const bytecode = Buffer.from(encode(c.core)).toString('base64');
  writeFileSync(join(out, `${c.id}.json`), JSON.stringify({ id: c.id, kind: 'instrument', core: c.core, bytecode, tree: treeOf(c.core), press }) + '\n');
  writeFileSync(join(out, `${c.id}.f32`), new Uint8Array(mix.buffer));
  vectors.push({ id: c.id, kind: 'instrument', voice: c.voice });
}
const index = { bytecode: BYTECODE_VERSION, dictionary: dictionaryHash().toString(16), render: { rate: RATE, seconds: SECONDS, release: RELEASE }, vectors };
writeFileSync(join(out, 'index.json'), JSON.stringify(index, null, 1) + '\n');
console.log(`${vectors.length} cases rendered by cells into ${out}`);
