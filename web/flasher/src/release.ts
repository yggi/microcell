/**
 * Releases as CI publishes them (docs/releases.md): the index, a release.json, its files. Every file
 * is checked against its SHA-256, and an app against its signature, before anything goes to a device.
 */
import { KEYS } from './keys';

export interface ReleaseFile {
  readonly role: 'bootloader' | 'partitions' | 'otadata' | 'app';
  readonly path: string;
  readonly asset: string;
  readonly offset: number;
  readonly size: number;
  readonly sha256: string;
  readonly signature?: { readonly key: string; readonly ecdsa_p256: string };
}

export interface Target {
  readonly device: string;
  readonly name: string;
  readonly model: number;
  readonly board: string;
  readonly chip: string;
  readonly flash_size: string;
  readonly app: { readonly slot_size: number; readonly headroom: number; readonly idf: string };
  readonly files: readonly ReleaseFile[];
  readonly partitions?: readonly { label: string; type: number; subtype: number; offset: number; size: number }[];
  readonly manifest?: { readonly hash: string; readonly path: string; readonly sha256: string };
}

export interface Release {
  readonly schema: 1;
  readonly family: string;
  readonly version: string;
  readonly channel: 'release' | 'next' | 'pr';
  readonly commit: string;
  readonly date: string;
  readonly notes?: string;
  readonly targets: readonly Target[];
}

export interface Index {
  readonly schema: 1;
  readonly family: string;
  readonly latest: string | null;
  readonly releases: readonly { version: string; date: string; commit: string; path: string; targets: string[] }[];
  readonly next?: { version: string; date: string; commit: string; path: string };
}

export class ReleaseError extends Error {}

type Fetch = (url: string) => Promise<Response>;

/** Where the releases are: the `firmware/` folder on microcell's Pages, by default beside this page. */
export class Releases {
  constructor(
    readonly base: string,
    private readonly fetcher: Fetch = (u) => fetch(u),
  ) {}

  async index(): Promise<Index> {
    const i = await this.json<Index>('index.json');
    if (i.schema !== 1) throw new ReleaseError(`index schema ${i.schema}: this flasher reads 1`);
    return i;
  }

  /** A release by its path in the index (`v0.1.0/release.json`, `next/release.json`). */
  async release(path: string): Promise<Release & { readonly dir: string }> {
    const r = await this.json<Release>(path);
    if (r.schema !== 1) throw new ReleaseError(`release schema ${r.schema}: this flasher reads 1`);
    return { ...r, dir: path.slice(0, path.lastIndexOf('/') + 1) };
  }

  /** A file of a release, its SHA-256 checked, and an app's signature too. */
  async file(release: { dir: string }, f: ReleaseFile): Promise<Uint8Array> {
    const res = await this.fetcher(new URL(release.dir + f.path, this.base).href);
    if (!res.ok) throw new ReleaseError(`${f.path}: ${res.status}`);
    const bytes = new Uint8Array(await res.arrayBuffer());
    if (bytes.length !== f.size) throw new ReleaseError(`${f.path}: ${bytes.length} bytes, release.json says ${f.size}`);
    const hash = await sha256(bytes);
    if (hex(hash) !== f.sha256) throw new ReleaseError(`${f.path}: not the file release.json names (SHA-256)`);
    if (f.role === 'app') await checkSignature(f, bytes);
    return bytes;
  }

  private async json<T>(path: string): Promise<T> {
    const res = await this.fetcher(new URL(path, this.base).href);
    if (!res.ok) throw new ReleaseError(`${path}: ${res.status}`);
    return (await res.json()) as T;
  }
}

/** The targets of a release a device can take: its model, and its board where it is known. */
export function targetsFor(r: Release, model: number, board?: string): Target[] {
  return r.targets.filter((t) => t.model === model && (!board || t.board === board));
}

export const fileOf = (t: Target, role: ReleaseFile['role']) => {
  const f = t.files.find((f) => f.role === role);
  if (!f) throw new ReleaseError(`${t.device}/${t.board}: no ${role}`);
  return f;
};

export async function sha256(bytes: Uint8Array): Promise<Uint8Array> {
  return new Uint8Array(await crypto.subtle.digest('SHA-256', bytes as BufferSource));
}

/**
 * Verifies an app's signature against the key it names, which must be one this flasher knows. The
 * signature is ECDSA P-256 over the image's SHA-256 (as openssl dgst -sha256 -sign makes it and the
 * device checks it); WebCrypto hashes what it is given, so it is handed the image itself.
 */
export async function checkSignature(f: ReleaseFile, image: Uint8Array): Promise<void> {
  if (!f.signature) throw new ReleaseError(`${f.path}: not signed`);
  const point = KEYS[f.signature.key];
  if (!point) throw new ReleaseError(`${f.path}: signed by an unknown key (${f.signature.key})`);
  const key = await crypto.subtle.importKey('raw', unhex(point) as BufferSource, { name: 'ECDSA', namedCurve: 'P-256' }, false, ['verify']);
  const ok = await crypto.subtle.verify({ name: 'ECDSA', hash: 'SHA-256' }, key, unhex(f.signature.ecdsa_p256) as BufferSource, image as BufferSource);
  if (!ok) throw new ReleaseError(`${f.path}: its signature does not verify against the ${f.signature.key} key`);
}

export const hex = (b: Uint8Array) => Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
export const unhex = (s: string) => Uint8Array.from(s.match(/../g) ?? [], (h) => parseInt(h, 16));
