// The reference for golden.cpp: cells' own live player (yggi/cells, the clone given as the first
// argument) plays the seed's saw bass by hand, as cell-universe's hands do (src/core/cells/hands.ts:
// a resting line, the voice at a quarter in the mix), one key pressed and let go. Writes the mix's
// left channel (ref.f32) and the note as cells lays it (note.txt), into the folder given second.
import { writeFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const [cells, out] = process.argv.slice(2);
const at = (p) => import(pathToFileURL(`${cells}/dist/${p}`).href);
const { createPlayer } = await at('index.js');
const { plan, pressedNote } = await at('engine/realize.js');
const { codeShifts } = await at('engine/program.js');

// cell-universe src/core/seed/instruments.ts, the saw bass (its style line left out: it sounds nothing)
const text = [
  '&bar meter("4/4") step=120bpm',
  '&l step=4n ~',
  '&out map=sample [&l * &bass * .25]',
  '&bass s=saw loop=C2 range=E1..G3 lpf=60..3000 * &cutoff * &contour lpq=1..18 * &res env=&(map=adsr .004 .25 .6 .08)',
  '&contour map=adsr .003 .3 .35 .08',
  '&cutoff .4',
  '&res .3',
].join('\n');
const KEY = -24; // C2, in semitones from C4
const WINDOW = 2048;
const HELD_WINDOWS = 12; // let go on a window's edge: the player lays a key let go at the next one

const pl = createPlayer();
pl.load(text, 0);
const chunks = [];
const take = (n) => chunks.push(Float32Array.from(pl.render(n).mix[0]));
take(WINDOW); // the load takes over
const t0 = pl.position / pl.sampleRate;
pl.press('bass', KEY, 1, t0);
take(WINDOW * HELD_WINDOWS);
const gate = pl.position / pl.sampleRate;
pl.release('bass', KEY, gate);
take(WINDOW * 24);
const all = new Float32Array(chunks.reduce((a, c) => a + c.length, 0));
chunks.reduce((o, c) => (all.set(c, o), o + c.length), 0);
writeFileSync(`${out}/ref.f32`, Buffer.from(all.buffer));

const result = pl.result;
const n = pressedNote(plan(result, codeShifts(result)), { voice: 'bass', key: KEY, velocity: 1, at: 0 });
if (typeof n === 'string') throw new Error(n);
const lpf = n.params.lpf;
const lpq = n.params.lpq;
if (lpf.kind !== 'env' || lpq.kind !== 'points' || lpq.points.length !== 1) throw new Error('the saw bass changed shape');
const size = Math.max(...n.gains.map(Math.abs));
const e = n.env;
writeFileSync(
  `${out}/note.txt`,
  [all.length, t0, gate, n.freq, size, e.attack, e.decay, e.sustain, e.release, lpf.from, lpf.peak, lpf.attack, lpf.decay, lpf.sustain, lpf.release, lpq.points[0].value].join(' ') + '\n',
);
console.log(`cells: ${all.length} frames, note ${n.freq.toFixed(2)} Hz at ${t0.toFixed(4)} s let go at ${gate.toFixed(4)} s`);
