// yggi/cells at the tag microcell's interpreter is held to (tools/cells_vectors/pin.txt), fetched once into .cache/.
// Only a device with a piece asks for it.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const vectors = join(dirname(fileURLToPath(import.meta.url)), '../cells_vectors');
let loaded;

export async function loadCells() {
  if (loaded) return loaded;
  const dir = execFileSync(join(vectors, 'fetch.sh'), { encoding: 'utf8' }).trim();
  const from = (p) => import(pathToFileURL(join(dir, 'dist', p)).href);
  const [index, edit] = await Promise.all([from('index.js'), from('edit.js')]);
  return (loaded = { ...index, controlsOf: edit.controlsOf, version: readFileSync(join(vectors, 'pin.txt'), 'utf8').trim() });
}
