// Renders the examples of profile 1 or less in yggi/cells' native vectors with cells' own player at the pinned tag,
// as a host plays a piece: loaded at 0, the mix's left channel rendered 2,048 frames at a time for 10 s at 48 kHz,
// each into <out>/<id>.f32. The runner holds microcell's live stage (live.h) to these (#63).
//   node --experimental-transform-types --import <cells>/tools/node-ts.mjs pieces.ts <cells> <out>
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const [cells, out] = process.argv.slice(2) as [string, string];
const from = (p: string) => import(pathToFileURL(join(cells, p)).href);
const { createPlayer } = await from('src/engine/player.ts');

const RATE = 48000;
const SECONDS = 10;
const CHUNK = 2048;
const folder = join(cells, 'fixtures/native');
mkdirSync(out, { recursive: true });
let n = 0;
for (const f of readdirSync(folder).sort()) {
  if (!f.endsWith('.json') || f === 'index.json') continue;
  const v = JSON.parse(readFileSync(join(folder, f), 'utf8')) as { id: string; kind: string; core: string; bytecode?: string };
  if (v.kind !== 'example' || !v.bytecode) continue;
  const b = Buffer.from(v.bytecode, 'base64');
  // (the header, bytecode.md: CELB, the version, the dictionary's hash as a varint, then the profile)
  let i = 5;
  while (b[i]! & 0x80) i++;
  if (b[i + 1]! > 1) continue;
  const player = createPlayer();
  if (!player.load(v.core, 0).ok) throw new Error(`${v.id} doesn't load`);
  const total = SECONDS * RATE;
  const mix = new Float32Array(total);
  for (let at = 0; at < total; at += CHUNK) mix.set(player.render(Math.min(CHUNK, total - at)).mix[0], at);
  writeFileSync(join(out, `${v.id}.f32`), new Uint8Array(mix.buffer));
  n++;
}
console.log(`${n} pieces rendered by cells into ${out}`);
