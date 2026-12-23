// A cells instrument (instruments/*.cells) as bytecode in base64, one a line, encoded by yggi/cells at microcell's pin.
//   node --experimental-transform-types --import <cells>/tools/node-ts.mjs tools/encode.ts <cells> <file>...
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const [cells, ...files] = process.argv.slice(2) as [string, ...string[]];
const from = (p: string) => import(pathToFileURL(join(cells, p)).href);
const { encode } = await from('src/engine/core/bytecode.ts');
const { compileSource } = await from('src/engine/compile.ts');
for (const f of files) {
  const core = readFileSync(f, 'utf8').trim();
  const wrong = (compileSource(core).diagnostics ?? []).filter((d: { severity?: string }) => d.severity === 'error');
  if (wrong.length) throw new Error(`${f}: ${JSON.stringify(wrong)}`);
  console.log(Buffer.from(encode(core)).toString('base64'));
}
