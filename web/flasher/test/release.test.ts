import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdtempSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { describe, expect, it } from 'vitest';
import { Releases, fileOf, targetsFor, type Release, type ReleaseFile } from '../src/release';

const root = resolve(import.meta.dirname, '../../..');

/** An app signed with the dev key by the release tool itself, as CI signs one. */
function signed(bytes: Uint8Array): string {
  const f = join(mkdtempSync(join(tmpdir(), 'mc-app-')), 'app.bin');
  writeFileSync(f, bytes);
  return execFileSync('python3', [
    '-I',
    '-c',
    'import sys; sys.path.insert(0, sys.argv[1]); import release as R; from pathlib import Path; print(R.sign(Path(sys.argv[2]), R.KEYS / "dev-signing-key.pem").hex())',
    join(root, 'tools/release'),
    f,
  ])
    .toString()
    .trim();
}

const app = Uint8Array.from({ length: 3000 }, (_, i) => (i * 7) & 0xff);
const sha = (b: Uint8Array) => createHash('sha256').update(b).digest('hex');
const sig = signed(app);

function fixture(over: Partial<ReleaseFile> = {}, served: Uint8Array = app) {
  const file: ReleaseFile = {
    role: 'app',
    path: 'chipcell/s3-supermini/app.bin',
    asset: 'chipcell-s3-supermini-app.bin',
    offset: 0x10000,
    size: app.length,
    sha256: sha(app),
    signature: { key: 'dev', ecdsa_p256: sig },
    ...over,
  };
  const release: Release = {
    schema: 1,
    family: 'microcell',
    version: '0.1.0',
    channel: 'release',
    commit: 'abc',
    date: '2026-12-13',
    targets: [
      { device: 'chipcell', name: 'ChipCell', model: 2, board: 's3-supermini', chip: 'esp32s3', flash_size: '4MB', app: { slot_size: 1310720, headroom: 1, idf: 'v5.3' }, files: [file] },
      { device: 'chromafield', name: 'ChromaField', model: 1, board: 's3-devkitc', chip: 'esp32s3', flash_size: '8MB', app: { slot_size: 1966080, headroom: 1, idf: 'v5.3' }, files: [] },
    ],
  };
  const served_: Record<string, unknown> = {
    'https://x.test/firmware/index.json': { schema: 1, family: 'microcell', latest: '0.1.0', releases: [{ version: '0.1.0', date: '', commit: 'abc', path: 'v0.1.0/release.json', targets: [] }] },
    'https://x.test/firmware/v0.1.0/release.json': release,
    'https://x.test/firmware/v0.1.0/chipcell/s3-supermini/app.bin': served,
  };
  const fetcher = async (u: string) => {
    const body = served_[u];
    if (body === undefined) return new Response('', { status: 404 });
    return body instanceof Uint8Array ? new Response(body as BodyInit) : Response.json(body);
  };
  return new Releases('https://x.test/firmware/', fetcher);
}

describe('releases', () => {
  it('finds a device’s target and fetches its app, hash and signature checked', async () => {
    const rs = fixture();
    const i = await rs.index();
    const r = await rs.release(i.releases[0].path);
    const [t] = targetsFor(r, 2);
    expect(t.board).toBe('s3-supermini');
    expect(targetsFor(r, 2, 's3-devkitc')).toEqual([]);
    expect(await rs.file(r, fileOf(t, 'app'))).toEqual(app);
  });

  it('refuses a file that is not the one named', async () => {
    const other = app.slice();
    other[10] ^= 1;
    const rs = fixture({}, other);
    const r = await rs.release('v0.1.0/release.json');
    await expect(rs.file(r, fileOf(r.targets[0], 'app'))).rejects.toThrow(/SHA-256/);
  });

  it('refuses a bad signature, an unknown key, or none', async () => {
    const bad = sig.slice(0, -2) + (sig.endsWith('00') ? '01' : '00');
    for (const [over, msg] of [
      [{ signature: { key: 'dev', ecdsa_p256: bad } }, /does not verify/],
      [{ signature: { key: 'stranger', ecdsa_p256: sig } }, /unknown key/],
      [{ signature: undefined }, /not signed/],
    ] as const) {
      const rs = fixture(over as Partial<ReleaseFile>);
      const r = await rs.release('v0.1.0/release.json');
      await expect(rs.file(r, fileOf(r.targets[0], 'app'))).rejects.toThrow(msg);
    }
  });
});
