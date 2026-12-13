// The standalone page into dist/: index.html, flasher.css, and src/page.ts bundled (esptool-js included).
import { build } from 'esbuild';
import { copyFileSync, mkdirSync } from 'node:fs';

mkdirSync('dist', { recursive: true });
await build({
  entryPoints: ['src/page.ts'],
  bundle: true,
  format: 'esm',
  target: 'es2022',
  minify: true,
  sourcemap: true,
  outfile: 'dist/flasher.js',
  legalComments: 'linked',
});
copyFileSync('index.html', 'dist/index.html');
copyFileSync('flasher.css', 'dist/flasher.css');
console.log('dist/: index.html, flasher.css, flasher.js');
