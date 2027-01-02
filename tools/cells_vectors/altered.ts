// Pieces nobody wrote, as vectors: the short examples of yggi/cells' native vectors with one or two of their steps
// changed at random, each cored by cells at the pinned tag and laid by it. The examples are pieces microcell was built
// against; these hold it to the forms between them, where a device may play something else and not say so. What it
// refuses is fine, what it plays must be cells' (runner --notes), but for those altered.known.txt lists with an issue.
// The same seed and count write the same pieces, named <seed>.<number>-<example>.
//   node --experimental-transform-types --import <cells>/tools/node-ts.mjs altered.ts <cells> <out> <count> <seed>
import { mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const [cells, out, count, seed0] = process.argv.slice(2) as [string, string, string, string];
const from = (p: string) => import(pathToFileURL(join(cells, p)).href);
const { eventsOf, treeOf } = await from('tools/native-vectors.ts');
const { encode } = await from('src/engine/core/bytecode.ts');
const { toCore } = await from('src/engine/core/index.ts');
const { compileSource } = await from('src/engine/compile.ts');

// What keeps a run short: an example's core (bytes), and the notes a piece lays over its 40 s.
const CORE = 700;
const NOTES = 2500;

// A step `x`, a whole number, changed: `of` is its new text.
const CHANGES: Record<string, (x: number) => string> = {
  maybe: (x) => `${x}?.5`,
  twice: (x) => `${x}!2`,
  long: (x) => `${x}@2`,
  ratchet: (x) => `${x}*3`,
  rest: () => '~',
  choice: (x) => `[${x}|${x + 2}]`,
  bracket: (x) => `[${x} ${x + 2}]`,
  chord: (x) => `[${x},${x + 4}]`,
  turns: (x) => `<${x} ${x + 1}>`,
  moved: (x) => `${x + 7}`,
  'bracket, a rest in it': (x) => `[${x} ~ ${x}]`,
  'bracket, a chance in it': (x) => `[${x} ${x + 1}?.5]`,
};
// A word a line may carry, written after its name.
const WORDS = ['hold', 'mirror'];

let seed = Number(seed0);
const random = () => (seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff) / 0x80000000;
const pick = <T>(a: readonly T[]): T => a[Math.floor(random() * a.length)]!;

/** The line with one change, and the change's name; null where it has no step to change. */
function change(line: string): [string, string] | null {
  if (random() < 0.2) {
    const word = pick(WORDS);
    return new RegExp(`\\b${word}\\b`).test(line) ? null : [line.replace(/^(&\w+) /, `$1 ${word} `), word];
  }
  const tokens = line.split(' ');
  const at = tokens.flatMap((t, i) => (i > 0 && /^\d+$/.test(t) ? [i] : []));
  if (!at.length) return null;
  const i = pick(at), name = pick(Object.keys(CHANGES));
  tokens[i] = CHANGES[name]!(Number(tokens[i]));
  return [tokens.join(' '), name];
}

const failed = (text: string) => compileSource(text).diagnostics.some((d: { severity: string }) => d.severity === 'error');

const folder = join(cells, 'fixtures/native');
const examples = readdirSync(folder)
  .sort()
  .filter((f) => f.endsWith('.json') && f !== 'index.json')
  .map((f) => JSON.parse(readFileSync(join(folder, f), 'utf8')) as { id: string; kind: string; core: string })
  .filter((v) => v.kind === 'example' && v.core.length < CORE);

mkdirSync(out, { recursive: true });
const vectors: { id: string; kind: string }[] = [];
const seen = new Set<string>();
for (let tries = 0; vectors.length < Number(count); tries++) {
  if (tries > 50 * Number(count)) throw new Error(`only ${vectors.length} pieces in ${tries} tries`);
  const { id, core } = pick(examples);
  const lines = core.split('\n');
  // (a line of steps: a card, a scale, a meter and a source take other values)
  const steps = lines.flatMap((l, i) => (/^&\w+ .*\b(step|loop)=/.test(l) && !/map=|scale\(|meter\(|s=/.test(l) ? [i] : []));
  if (!steps.length) continue;
  const names: string[] = [];
  for (let k = random() < 0.5 ? 2 : 1; k > 0; k--) {
    const i = pick(steps), changed = change(lines[i]!);
    if (changed) [lines[i]] = changed, names.push(changed[1]);
  }
  const text = lines.join('\n');
  if (!names.length || seen.has(text) || failed(text)) continue;
  seen.add(text);
  const altered: string = toCore(text, {}).source;
  if (failed(altered)) continue;
  const events: unknown[] = eventsOf(altered);
  if (!events.length || events.length > NOTES) continue;
  const name = `${seed0}.${String(vectors.length).padStart(3, '0')}-${id}`;
  const vector = { id: name, kind: 'example', changes: names, core: altered, bytecode: Buffer.from(encode(altered)).toString('base64'), tree: treeOf(altered), events };
  writeFileSync(join(out, `${name}.json`), JSON.stringify(vector) + '\n');
  vectors.push({ id: name, kind: 'example' });
}
writeFileSync(join(out, 'index.json'), JSON.stringify({ vectors }, null, 1) + '\n');
console.log(`${vectors.length} altered pieces in ${out}`);
