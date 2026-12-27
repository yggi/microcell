// Renders the examples of profile 4 or less in yggi/cells' native vectors with cells' own player at the pinned tag,
// as a host plays a piece: loaded at 0, the mix rendered 2,048 frames at a time for 10 s at 48 kHz, its left channel
// into <out>/<id>.f32 and its right into <out>/<id>.right.f32; and the MIDI its MIDI cards send in that time into
// <out>/<id>.midi.json (each note's port, channel, key, velocity, bend, and its frames on and off; -1: held, or still
// sounding at the end; then its bends while it sounds, a frame and a value each). The runner holds microcell's live stage (live.h) to these (#63).
//   node --experimental-transform-types --import <cells>/tools/node-ts.mjs pieces.ts <cells> <out> [<vectors>]
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const [cells, out, vectors] = process.argv.slice(2) as [string, string, string?];
const from = (p: string) => import(pathToFileURL(join(cells, p)).href);
const { createPlayer } = await from('src/engine/player.ts');
const { compileSource } = await from('src/engine/compile.ts');
const { codeShifts } = await from('src/engine/program.ts');
const { eventsBetween, plan } = await from('src/engine/realize.ts');
const { channelTable, router, routesOf, legatoNotes, midiNote } = await from('src/engine/midi.ts');

const RATE = 48000;
const SECONDS = 10;
const CHUNK = 2048;
const folder = vectors ?? join(cells, 'fixtures/native');  // (or another folder of vectors: live.ts's)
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
  if (b[i + 1]! > 4) continue;  // (profile 2 too, #64; profiles 3 and 4, what of them the planner lays)
  const player = createPlayer();
  if (!player.load(v.core, 0).ok) {
    // (a core keeps its `through`s, cells decision 148: with no library of processors to read them from it plays nowhere)
    if (/ through /.test(v.core)) {
      console.log(`${v.id} skipped: its core plays through processors of cells' library`);
      continue;
    }
    throw new Error(`${v.id} doesn't load`);
  }
  const total = SECONDS * RATE;
  const mix = new Float32Array(total), right = new Float32Array(total);
  for (let at = 0; at < total; at += CHUNK) {
    const r = player.render(Math.min(CHUNK, total - at));
    mix.set(r.mix[0], at);
    right.set(r.mix[1], at);
  }
  writeFileSync(join(out, `${v.id}.f32`), new Uint8Array(mix.buffer));
  writeFileSync(join(out, `${v.id}.right.f32`), new Uint8Array(right.buffer));
  // its MIDI, where its MIDI cards send it (midi.ts, as midiexport.ts lays a file): each note's entry, key, velocity,
  // bend, and its frames on and off, sorted
  const result = compileSource(v.core);
  const table = channelTable(result);
  const sent: number[][] = [];
  if (table.byPiece) {
    const route = router(result, table);
    const frame = (t: number) => Math.ceil(t * RATE - 1e-6);
    for (const e of eventsBetween(plan(result, codeShifts(result)), 0, SECONDS, true).flatMap(legatoNotes))
      for (const r of routesOf(route(e))) {
        const m = midiNote(e, r);
        if (!m) continue;
        const off = Math.max(frame(m.at) + 1, frame(m.end));
        // (then its bends while it sounds, each its frame and value, those inside the render)
        const bends = m.bends.filter((x) => frame(x.at) < SECONDS * RATE).flatMap((x) => [frame(x.at), x.value]);
        sent.push([r.port ?? 1, m.channel, m.note, m.velocity, m.bend, frame(m.at), e.held || off >= SECONDS * RATE ? -1 : off, ...bends]);
      }
  }
  sent.sort((a, b) => { for (let k = 0; k < a.length; k++) if (a[k] !== b[k]) return a[k]! - b[k]!; return 0; });
  writeFileSync(join(out, `${v.id}.midi.json`), JSON.stringify(sent) + '\n');
  n++;
}
console.log(`${n} pieces rendered by cells into ${out}`);
