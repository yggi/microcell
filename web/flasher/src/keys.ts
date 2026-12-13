// The keys a firmware may be signed by (docs/releases.md, "Signing"). Written by
// tools/release/release.py keys-header from tools/release/keys/*.pub.pem; never edit by hand.

/** Each key's uncompressed P-256 point, in hex. */
export const KEYS: Record<string, string> = {
  dev: '042b8ebb644e417bfaf4db7857e3e9dde733766a3e718b06e063883e2e1e6a9d64977ae7703922c9f605e534a9cf8db06069c492c30cc7797c46611da2e8b0330a',
};
