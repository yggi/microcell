// Resonators whose parameters knobs move, two of them coupled, with an echo and a room, as cells at the pinned tag
// renders them struck by keys (bodies.json): what bodies.cpp holds instrument.h to. cells moves some of them by loading
// the text again alone (loop= and a share of a mix), so each case's knobs are written into its text; `turns` are those
// it moves live.
//   node … bodies.ts <cells> <out>
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const [cells, out] = process.argv.slice(2) as [string, string];
const here = dirname(fileURLToPath(import.meta.url));
const from = (path: string) => import(pathToFileURL(join(cells, path)).href);
const { createPlayer } = await from('src/engine/player.ts');
const { encode } = await from('src/engine/core/bytecode.ts');

interface Case {
  readonly id: string;
  readonly head: string;
  /** The voices a key strikes. */
  readonly voices: readonly string[];
  readonly file?: string;
  readonly core?: string;
  /** The gain= its resonators are written with, where not 1: cells passes it over on a resonator, instrument.h plays it. */
  readonly gain?: number;
  /** (bend by less than half a step: cells takes a key for the exciter nearest as bent, instrument.h for the one it always had.) */
  readonly knobs?: Readonly<Record<string, number>>;
  /** MIDI note, second. */
  readonly keys: readonly (readonly [number, number])[];
  /** Knob, second, value: before the first key, as a knob glides here and steps in cells. */
  readonly turns?: readonly (readonly [string, number, number])[];
}
const SECONDS = 2;
mkdirSync(out, { recursive: true });
const list: string[] = [];
for (const c of JSON.parse(readFileSync(join(here, 'bodies.json'), 'utf8')) as Case[]) {
  let text = (c.core ?? readFileSync(join(here, '../..', c.file!), 'utf8')).trim();
  for (const [k, v] of Object.entries(c.knobs ?? {})) text = text.replace(new RegExp(`^&${k} [\\d.]+$`, 'm'), `&${k} ${v}`);
  const player = createPlayer({ sampleRate: 48000 });
  const loaded = player.load(`${text}\n&quiet step=1 ~\n&heard map=sample postgain=.4 [&quiet * &${c.head}]`, 0);
  if (!loaded.ok) throw new Error(`${c.id}: ${JSON.stringify(loaded.diagnostics)}`);
  for (const [note, at] of c.keys)
    for (const v of c.voices) if (!player.press(v, note - 60, 1, at).ok) throw new Error(`${c.id}: no key ${note} on &${v}`);
  for (const [k, at, v] of c.turns ?? []) if (!player.knob(k, v, at)) throw new Error(`${c.id}: &${k} doesn't move live`);
  writeFileSync(join(out, `${c.id}.f32`), Float32Array.from(player.render(SECONDS * 48000).mix[0]));
  writeFileSync(join(out, `${c.id}.bin`), encode(text));
  list.push([c.id, c.gain ?? 1, c.keys.length, ...c.keys.flat(), c.turns?.length ?? 0, ...(c.turns ?? []).flat()].join(' '));
}
writeFileSync(join(out, 'cases.txt'), list.join('\n') + '\n');
console.log(`${list.length} resonators`);
