#!/usr/bin/env python3
"""Firmware releases for the microcell family: what CI builds, checks and publishes (docs/releases.md).

Standard library only. Subcommands:
  matrix                          the build matrix (targets.json) for GitHub Actions
  flags DEVICE ENV                the -D flags an env's build_flags resolve to (platformio.ini)
  manifest  --target D/B ...      the controls manifest a build carries, by the native compiler
  collect   --target D/B ...      a build's images checked, signed and described (target.json)
  keys-header [--check]           ota/keys.h and the flasher's keys.ts from tools/release/keys/*.pub.pem
  assemble  --version V ...       every target into one release: release.json and flat assets
  site      --release DIR ...     the Pages tree firmware/: each release, index.json
"""
from __future__ import annotations

import argparse
import base64
import configparser
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TARGETS = Path(__file__).resolve().parent / "targets.json"
KEYS = Path(__file__).resolve().parent / "keys"
KEYS_HEADER = ROOT / "lib/microcell_core/src/microcell/ota/keys.h"
KEYS_TS = ROOT / "web/flasher/src/keys.ts"
# SubjectPublicKeyInfo of a P-256 key, before its 65-byte uncompressed point.
P256_SPKI = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d030107034200")
SCHEMA = 1

# Where the ROM loads the second-stage bootloader, by chip; the partition table's offset (Arduino's).
BOOTLOADER_OFFSET = {"esp32": 0x1000, "esp32s2": 0x1000, "esp32s3": 0x0, "esp32c3": 0x0, "esp32p4": 0x2000}
PARTITIONS_OFFSET = 0x8000
# esp_image_header_t.chip_id.
CHIP_ID = {"esp32": 0, "esp32s2": 2, "esp32c3": 5, "esp32s3": 9, "esp32p4": 18}
# The high nibble of the image header's fourth byte.
FLASH_SIZES = {0: "1MB", 1: "2MB", 2: "4MB", 3: "8MB", 4: "16MB", 5: "32MB"}


class ReleaseError(Exception):
    pass


# ---------------------------------------------------------------- targets


def load_targets(path: Path = TARGETS) -> dict:
    data = json.loads(path.read_text())
    seen = set()
    for t in data["targets"]:
        key = (t["device"], t["board"])
        if key in seen:
            raise ReleaseError(f"target {t['device']}/{t['board']} twice")
        seen.add(key)
        if t["chip"] not in CHIP_ID:
            raise ReleaseError(f"unknown chip {t['chip']}")
    return data


def find_target(spec: str, data: dict | None = None) -> dict:
    data = data or load_targets()
    device, _, board = spec.partition("/")
    for t in data["targets"]:
        if t["device"] == device and t["board"] == board:
            return t
    raise ReleaseError(f"no target {spec}")


# ---------------------------------------------------------------- platformio.ini


def _read_ini(path: Path) -> configparser.ConfigParser:
    cp = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=(";",))
    cp.optionxform = str
    cp.read(path)
    return cp


def ini_option(cp: configparser.ConfigParser, section: str, option: str, depth: int = 0) -> str | None:
    """An option as PlatformIO reads it: the section, then what it extends, then [env]; ${sec.opt} expanded."""
    if depth > 16:
        raise ReleaseError("platformio.ini: references nest too deep")
    chain, s = [], section
    while s and s not in chain:
        chain.append(s)
        s = cp.get(s, "extends", fallback=None) if cp.has_section(s) else None
        s = s.strip() if s else None
    if section.startswith("env:") and "env" not in chain:
        chain.append("env")
    for s in chain:
        if cp.has_section(s) and cp.has_option(s, option):
            raw = cp.get(s, option)
            return _expand(cp, raw, depth)
    return None


def _expand(cp: configparser.ConfigParser, raw: str, depth: int) -> str:
    def sub(m: re.Match) -> str:
        sec, _, opt = m.group(1).rpartition(".")
        return ini_option(cp, sec, opt, depth + 1) or ""

    return re.sub(r"\$\{([^}]+)\}", sub, raw)


def defines(device: str, env: str, root: Path = ROOT) -> list[str]:
    """The -D flags of an env's build_flags, less its build_unflags: what the controls see."""
    cp = _read_ini(root / "devices" / device / "platformio.ini")
    flags = (ini_option(cp, f"env:{env}", "build_flags") or "").split()
    unflags = set((ini_option(cp, f"env:{env}", "build_unflags") or "").split())
    return [f for f in flags if f.startswith("-D") and f not in unflags]


# ---------------------------------------------------------------- the manifest

_DUMP = r"""
#include <cstdio>
#include <string>
#include MC_CONTROLS
int main() {
  const mc::ControlTable t(MC_DECL);
  if (t.firstProblem() >= 0) { std::fprintf(stderr, "control %d is unsound\n", t.firstProblem()); return 1; }
  std::string m;
  t.appendManifest(m);
  std::printf("%08x\n%s", (unsigned)t.manifestHash(), m.c_str());
  return 0;
}
"""


def manifest(target: dict, version: str, root: Path = ROOT, cxx: str = "g++") -> tuple[str, str]:
    """(hash, text) of the manifest the build carries, compiled natively with the env's defines."""
    header = root / "devices" / target["device"] / target["controls"]
    flags = defines(target["device"], target["env"], root)
    flags.append(f'-D{target["version_macro"]}="{version}"')
    with tempfile.TemporaryDirectory() as tmp:
        src, exe = Path(tmp) / "dump.cpp", Path(tmp) / "dump"
        src.write_text(_DUMP)
        cmd = [cxx, "-std=c++17", "-O0", f"-I{root / 'lib/microcell_core/src'}",
               f'-DMC_CONTROLS="{header}"', f"-DMC_DECL={target['decl']}", *flags, str(src), "-o", str(exe)]
        subprocess.run(cmd, check=True)
        out = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout
    h, _, text = out.partition("\n")
    return h, text


# ---------------------------------------------------------------- signing


def public_point(pem: str) -> bytes:
    """The uncompressed point (65 bytes) of a P-256 public key in PEM."""
    body = "".join(l for l in pem.strip().splitlines() if not l.startswith("-----"))
    der = base64.b64decode(body)
    if len(der) != len(P256_SPKI) + 65 or not der.startswith(P256_SPKI) or der[len(P256_SPKI)] != 4:
        raise ReleaseError("not a P-256 public key")
    return der[len(P256_SPKI):]


def keys_header(keys_dir: Path = KEYS) -> str:
    """ota/keys.h: every <name>.pub.pem in keys_dir, the dev key trusted only where MC_OTA_TRUST_DEV."""
    pems = sorted(keys_dir.glob("*.pub.pem"))
    names = [p.name[: -len(".pub.pem")] for p in pems]
    if "dev" not in names:
        raise ReleaseError("keys: no dev.pub.pem")
    lines = [
        "#pragma once",
        "// The keys an update may be signed by (docs/releases.md, \"Signing\"). Written by",
        "// tools/release/release.py keys-header from tools/release/keys/*.pub.pem; never edit by hand.",
        "#include <cstdint>",
        "",
        "#ifndef MC_OTA_TRUST_DEV",
        "#define MC_OTA_TRUST_DEV 1 // release builds (a tag) say 0: only the release key",
        "#endif",
        "",
        "namespace mc::ota::keys {",
        "",
        "struct Key {",
        "  const char* name;",
        "  uint8_t point[65]; // uncompressed P-256",
        "};",
        "",
        "static const Key TRUSTED[] = {",
    ]
    for name, pem in zip(names, pems):
        pt = public_point(pem.read_text())
        rows = [", ".join(f"0x{b:02x}" for b in pt[i:i + 13]) for i in range(0, 65, 13)]
        body = ",\n     ".join(rows)
        entry = f'    {{"{name}",\n     {{{body}}}}},'
        if name == "dev":
            lines += ["#if MC_OTA_TRUST_DEV", entry, "#endif"]
        else:
            lines.append(entry)
    lines += [
        "    {nullptr, {}},",
        "};",
        "",
        "} // namespace mc::ota::keys",
        "",
    ]
    return "\n".join(lines)


def keys_ts(keys_dir: Path = KEYS) -> str:
    """web/flasher/src/keys.ts: the same keys, for the flasher to check a release before sending it."""
    lines = [
        "// The keys a firmware may be signed by (docs/releases.md, \"Signing\"). Written by",
        "// tools/release/release.py keys-header from tools/release/keys/*.pub.pem; never edit by hand.",
        "",
        "/** Each key's uncompressed P-256 point, in hex. */",
        "export const KEYS: Record<string, string> = {",
    ]
    for p in sorted(keys_dir.glob("*.pub.pem")):
        lines.append(f"  {p.name[: -len('.pub.pem')]}: '{public_point(p.read_text()).hex()}',")
    lines += ["};", ""]
    return "\n".join(lines)


def _der_signature_to_raw(der: bytes) -> bytes:
    """An ECDSA signature's DER (SEQUENCE of r, s) as r || s, 32 bytes each."""
    if len(der) < 8 or der[0] != 0x30 or der[2] != 0x02:
        raise ReleaseError("signature: not DER")
    i, out = 2, b""
    for _ in range(2):
        if der[i] != 0x02:
            raise ReleaseError("signature: not DER")
        n = der[i + 1]
        v = der[i + 2:i + 2 + n].lstrip(b"\0")
        if len(v) > 32:
            raise ReleaseError("signature: not P-256")
        out += v.rjust(32, b"\0")
        i += 2 + n
    return out


def sign(app: Path, key: Path) -> bytes:
    """r || s of ECDSA P-256 over the app's SHA-256, by openssl; checked against the key's public half."""
    with tempfile.TemporaryDirectory() as tmp:
        der, pub = Path(tmp) / "sig.der", Path(tmp) / "pub.pem"
        subprocess.run(["openssl", "dgst", "-sha256", "-sign", str(key), "-out", str(der), str(app)], check=True)
        subprocess.run(["openssl", "ec", "-in", str(key), "-pubout", "-out", str(pub)], check=True,
                       capture_output=True)
        subprocess.run(["openssl", "dgst", "-sha256", "-verify", str(pub), "-signature", str(der), str(app)],
                       check=True, capture_output=True)
        return _der_signature_to_raw(der.read_bytes())


def key_name(key: Path, keys_dir: Path = KEYS) -> str:
    """Which trusted key a private key is, by its public point."""
    pub = subprocess.run(["openssl", "ec", "-in", str(key), "-pubout"], check=True, capture_output=True,
                         text=True).stdout
    pt = public_point(pub)
    for p in keys_dir.glob("*.pub.pem"):
        if public_point(p.read_text()) == pt:
            return p.name[: -len(".pub.pem")]
    raise ReleaseError("signing key: its public half is not in tools/release/keys/")


def image_tag(app: bytes) -> str | None:
    """The device id MC_OTA_UPDATES() tags a firmware with ("MCIMG1:<id>"), if one is there."""
    m = re.search(rb"MCIMG1:([a-z0-9_]{1,24})\0", app)
    return m.group(1).decode() if m else None


# ---------------------------------------------------------------- images


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def parse_partitions(data: bytes) -> list[dict]:
    """The entries of a partition table binary (esp_partition_info_t, 32 bytes each)."""
    out = []
    for i in range(0, len(data) - 31, 32):
        e = data[i:i + 32]
        magic = struct.unpack_from("<H", e)[0]
        if magic == 0x50AA:
            t, st, off, size = struct.unpack_from("<BBII", e, 2)
            label = e[12:28].split(b"\0", 1)[0].decode("ascii", "replace")
            out.append({"type": t, "subtype": st, "offset": off, "size": size, "label": label})
        elif magic in (0xEBEB, 0xFFFF):
            break
        else:
            raise ReleaseError(f"partition table: bad entry at {i}")
    if not out:
        raise ReleaseError("partition table: empty")
    return out


def image_header(data: bytes, what: str) -> dict:
    """An ESP image's header: its chip and flash size, checked for its magic."""
    if len(data) < 24 or data[0] != 0xE9:
        raise ReleaseError(f"{what}: not an ESP image")
    chip = struct.unpack_from("<H", data, 12)[0]
    return {"chip_id": chip, "flash_size": FLASH_SIZES.get(data[3] >> 4, "?")}


def app_description(data: bytes) -> dict:
    """esp_app_desc_t, right after the image header and the first segment's header."""
    if len(data) < 256 or struct.unpack_from("<I", data, 32)[0] != 0xABCD5432:
        raise ReleaseError("app: no app description")

    def s(off: int, n: int) -> str:
        return data[off:off + n].split(b"\0", 1)[0].decode("ascii", "replace")

    return {"project": s(80, 32), "idf": s(144, 32), "built": f"{s(128, 16)} {s(112, 16)}"}


def collect(target: dict, version: str, build_dir: Path, boot_app0: Path, out_dir: Path,
            manifest_hash: str | None = None, manifest_text: str | None = None,
            key: Path | None = None, require_tag: bool = True) -> dict:
    """A build's images checked against its target and each other, copied to out_dir/<device>/<board>/."""
    names = {"bootloader": "bootloader.bin", "partitions": "partitions.bin", "app": "firmware.bin"}
    raw = {role: (build_dir / n).read_bytes() for role, n in names.items()}
    raw["otadata"] = boot_app0.read_bytes()

    chip = target["chip"]
    boot, app = image_header(raw["bootloader"], "bootloader"), image_header(raw["app"], "app")
    for what, h in (("bootloader", boot), ("app", app)):
        if h["chip_id"] != CHIP_ID[chip]:
            raise ReleaseError(f"{what}: built for chip id {h['chip_id']}, target is {chip}")

    tag = image_tag(raw["app"])
    if require_tag and tag != target["device"]:
        raise ReleaseError(f"app: tagged {tag!r}, target is {target['device']} (MC_OTA_UPDATES)")

    table = parse_partitions(raw["partitions"])
    slots = [p for p in table if p["type"] == 0]
    ota = [p for p in slots if 0x10 <= p["subtype"] <= 0x1F]
    otadata = next((p for p in table if p["type"] == 1 and p["subtype"] == 0), None)
    if len(ota) < 2 or otadata is None:
        raise ReleaseError("partition table: an update needs two OTA slots and otadata")
    first = min(ota, key=lambda p: p["offset"])
    smallest = min(p["size"] for p in ota)
    if len(raw["app"]) > smallest:
        raise ReleaseError(f"app is {len(raw['app'])} bytes, its smallest slot {smallest}")

    offsets = {"bootloader": BOOTLOADER_OFFSET[chip], "partitions": PARTITIONS_OFFSET,
               "otadata": otadata["offset"], "app": first["offset"]}
    rel = Path(target["device"]) / target["board"]
    dest = out_dir / rel
    dest.mkdir(parents=True, exist_ok=True)
    files = []
    for role in ("bootloader", "partitions", "otadata", "app"):
        name = f"{role}.bin"
        (dest / name).write_bytes(raw[role])
        files.append({
            "role": role, "path": f"{rel.as_posix()}/{name}",
            "asset": f"{target['device']}-{target['board']}-{name}",
            "offset": offsets[role], "size": len(raw[role]), "sha256": sha256(raw[role]),
        })

    if key is not None:
        app_file = next(f for f in files if f["role"] == "app")
        app_file["signature"] = {"key": key_name(key), "ecdsa_p256": sign(dest / "app.bin", key).hex()}

    entry = {
        "device": target["device"], "name": target["name"], "model": target["model"],
        "board": target["board"], "chip": chip, "env": target["env"], "flash_size": boot["flash_size"],
        "app": {**app_description(raw["app"]), "slot_size": smallest,
                "headroom": smallest - len(raw["app"])},
        "partitions": [{k: p[k] for k in ("label", "type", "subtype", "offset", "size")} for p in table],
        "files": files,
    }
    if manifest_text is not None:
        mbytes = manifest_text.encode()
        (dest / "manifest.json").write_bytes(mbytes)
        entry["manifest"] = {
            "hash": manifest_hash, "path": f"{rel.as_posix()}/manifest.json",
            "asset": f"{target['device']}-{target['board']}-manifest.json",
            "size": len(mbytes), "sha256": sha256(mbytes),
        }
    entry["version"] = version
    (dest / "target.json").write_text(json.dumps(entry, indent=2) + "\n")
    return entry


# ---------------------------------------------------------------- a release


def assemble(version: str, channel: str, commit: str, date: str, targets_dir: Path, out_dir: Path,
             notes: str | None = None, family: str = "microcell") -> dict:
    """Every collected target into release.json, and each file flat under out_dir as its asset name."""
    entries = []
    for tj in sorted(targets_dir.rglob("target.json")):
        e = json.loads(tj.read_text())
        if e.pop("version") != version:
            raise ReleaseError(f"{tj}: built as another version")
        entries.append((tj.parent, e))
    if not entries:
        raise ReleaseError("no targets collected")
    out_dir.mkdir(parents=True, exist_ok=True)
    for folder, e in entries:
        for f in e["files"] + ([e["manifest"]] if "manifest" in e else []):
            data = (folder / Path(f["path"]).name).read_bytes()
            if sha256(data) != f["sha256"]:
                raise ReleaseError(f"{f['path']}: changed since it was collected")
            (out_dir / f["asset"]).write_bytes(data)
    release = {
        "schema": SCHEMA, "family": family, "version": version, "channel": channel,
        "commit": commit, "date": date,
        "targets": sorted((e for _, e in entries), key=lambda e: (e["device"], e["board"])),
    }
    if notes:
        release["notes"] = notes
    (out_dir / "release.json").write_text(json.dumps(release, indent=2) + "\n")
    return release


def place(assets: Path, dest: Path) -> dict:
    """A release's flat assets laid out by their paths under dest, each checked against release.json."""
    release = json.loads((assets / "release.json").read_text())
    if release.get("schema") != SCHEMA:
        raise ReleaseError(f"{assets}: schema {release.get('schema')}, this tool reads {SCHEMA}")
    dest.mkdir(parents=True, exist_ok=True)
    for t in release["targets"]:
        for f in t["files"] + ([t["manifest"]] if "manifest" in t else []):
            data = (assets / f["asset"]).read_bytes()
            if sha256(data) != f["sha256"]:
                raise ReleaseError(f"{f['asset']}: its hash is not release.json's")
            p = dest / f["path"]
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(data)
    shutil.copyfile(assets / "release.json", dest / "release.json")
    return release


def _numeric(version: str) -> tuple:
    core = version.split("-", 1)[0].split("+", 1)[0]
    try:
        return tuple(int(x) for x in core.split("."))
    except ValueError:
        return ()


def site(releases: list[Path], next_release: Path | None, out: Path, family: str = "microcell") -> dict:
    """firmware/ for Pages: v<version>/ per release, next/, and index.json naming them, newest first."""
    root = out / "firmware"
    listed = []
    for assets in releases:
        r = place(assets, root / f"v{json.loads((assets / 'release.json').read_text())['version']}")
        listed.append(r)
    listed.sort(key=lambda r: _numeric(r["version"]), reverse=True)
    index = {
        "schema": SCHEMA, "family": family,
        "latest": listed[0]["version"] if listed else None,
        "releases": [{"version": r["version"], "date": r["date"], "commit": r["commit"],
                      "path": f"v{r['version']}/release.json",
                      "targets": [f"{t['device']}/{t['board']}" for t in r["targets"]]} for r in listed],
    }
    if next_release is not None:
        r = place(next_release, root / "next")
        index["next"] = {"version": r["version"], "date": r["date"], "commit": r["commit"],
                         "path": "next/release.json"}
    (root / "index.json").write_text(json.dumps(index, indent=2) + "\n")
    (out / ".nojekyll").write_text("")
    return index


# ---------------------------------------------------------------- the command line


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("matrix")
    f = sub.add_parser("flags")
    f.add_argument("device")
    f.add_argument("env")
    m = sub.add_parser("manifest")
    m.add_argument("--target", required=True)
    m.add_argument("--version", required=True)
    m.add_argument("--json", action="store_true", help="print the manifest itself, not its hash")
    c = sub.add_parser("collect")
    c.add_argument("--target", required=True)
    c.add_argument("--version", required=True)
    c.add_argument("--build-dir", type=Path, required=True)
    c.add_argument("--boot-app0", type=Path, required=True)
    c.add_argument("--out", type=Path, required=True)
    c.add_argument("--no-manifest", action="store_true")
    c.add_argument("--key", type=Path, help="the private key to sign the app with")
    a = sub.add_parser("assemble")
    a.add_argument("--version", required=True)
    a.add_argument("--channel", choices=("release", "next", "pr"), required=True)
    a.add_argument("--commit", required=True)
    a.add_argument("--date", required=True)
    a.add_argument("--targets-dir", type=Path, required=True)
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--notes")
    k = sub.add_parser("keys-header")
    k.add_argument("--check", action="store_true", help="fail where ota/keys.h is not what the keys say")
    s = sub.add_parser("site")
    s.add_argument("--release", type=Path, action="append", default=[])
    s.add_argument("--next", type=Path)
    s.add_argument("--out", type=Path, required=True)
    args = ap.parse_args(argv)

    try:
        if args.cmd == "matrix":
            data = load_targets()
            print(json.dumps({"include": [
                {"device": t["device"], "env": t["env"], "board": t["board"]} for t in data["targets"]]}))
        elif args.cmd == "flags":
            print(" ".join(defines(args.device, args.env)))
        elif args.cmd == "manifest":
            h, text = manifest(find_target(args.target), args.version)
            print(text if args.json else h)
        elif args.cmd == "collect":
            t = find_target(args.target)
            # a device without a controls table (fifth's hardware test) carries no manifest
            h, text = (None, None) if args.no_manifest or "controls" not in t else manifest(t, args.version)
            e = collect(t, args.version, args.build_dir, args.boot_app0, args.out, h, text, args.key)
            print(f"{t['device']}/{t['board']}: app {e['files'][-1]['size']} bytes, "
                  f"{e['app']['headroom']} to spare; manifest {h}")
        elif args.cmd == "assemble":
            r = assemble(args.version, args.channel, args.commit, args.date, args.targets_dir, args.out,
                         args.notes, load_targets()["family"])
            print(f"{r['version']}: {len(r['targets'])} targets")
        elif args.cmd == "keys-header":
            for path, text in ((KEYS_HEADER, keys_header()), (KEYS_TS, keys_ts())):
                if args.check:
                    if not path.exists() or path.read_text() != text:
                        raise ReleaseError(f"{path.relative_to(ROOT)} is not what tools/release/keys/ says: run keys-header")
                else:
                    path.write_text(text)
                print(path.relative_to(ROOT))
        elif args.cmd == "site":
            i = site(args.release, args.next, args.out, load_targets()["family"])
            print(f"latest {i['latest']}, {len(i['releases'])} releases" + (", next" if "next" in i else ""))
    except ReleaseError as e:
        print(f"release: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
