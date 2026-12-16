"""Tests of the release tool: python3 -m unittest discover tools/release (no PlatformIO needed)."""
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release as R  # noqa: E402

# Arduino's default.csv: nvs, otadata, app0, app1, spiffs, coredump.
DEFAULT_CSV = [
    (1, 0x02, 0x9000, 0x5000, "nvs"),
    (1, 0x00, 0xE000, 0x2000, "otadata"),
    (0, 0x10, 0x10000, 0x140000, "app0"),
    (0, 0x11, 0x150000, 0x140000, "app1"),
    (1, 0x82, 0x290000, 0x160000, "spiffs"),
    (1, 0x03, 0x3F0000, 0x10000, "coredump"),
]


def table(rows=DEFAULT_CSV) -> bytes:
    out = b""
    for t, st, off, size, label in rows:
        out += struct.pack("<HBBII16sI", 0x50AA, t, st, off, size, label.encode(), 0)
    out += b"\xEB\xEB" + b"\xFF" * 14 + b"\0" * 16
    return out + b"\xFF" * (0xC00 - len(out))


def image(chip_id: int, flash_nibble: int = 2, app: bool = False, size: int = 4096, tag: bytes = b"chipcell") -> bytes:
    b = bytearray(size)
    b[0], b[1], b[3] = 0xE9, 3, flash_nibble << 4
    struct.pack_into("<H", b, 12, chip_id)
    if app:
        struct.pack_into("<I", b, 32, 0xABCD5432)
        b[80:88] = b"arduino\0"
        b[144:150] = b"v5.5.1"
        if tag:
            t = b"MCIMG1:" + tag + b"\0"
            b[1024:1024 + len(t)] = t
    return bytes(b)


TARGET = {"device": "chipcell", "name": "ChipCell", "model": 2, "env": "s3-supermini", "board": "s3-supermini",
          "chip": "esp32s3", "controls": "src/controls.h", "decl": "chipcell::CHIPCELL",
          "version_macro": "CHIPCELL_VERSION"}


class Build:
    def __init__(self, tmp: Path, app_size=4096, chip_id=9, parts=None, tag=b"chipcell"):
        self.dir = tmp / "build"
        self.dir.mkdir(parents=True)
        (self.dir / "bootloader.bin").write_bytes(image(chip_id))
        (self.dir / "partitions.bin").write_bytes(parts if parts is not None else table())
        (self.dir / "firmware.bin").write_bytes(image(chip_id, app=True, size=app_size, tag=tag))
        self.boot_app0 = tmp / "boot_app0.bin"
        self.boot_app0.write_bytes(b"\xFF" * 0x2000)


class TestIni(unittest.TestCase):
    def test_flags_follow_extends_and_env_references(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            (root / "devices/x").mkdir(parents=True)
            (root / "devices/x/platformio.ini").write_text(
                "[env]\nbuild_flags =\n    -O2\n    -DCORE=1\n"
                "[env:a]\nbuild_unflags = -DDROP=1\nbuild_flags =\n    ${env.build_flags}\n    -DPIN=4 ; inline\n    -DDROP=1\n"
                "[env:b]\nextends = env:a\nboard_upload.flash_size = 4MB\n")
            self.assertEqual(R.defines("x", "b", root), ["-DCORE=1", "-DPIN=4"])
            self.assertEqual(R.defines("x", "a", root), ["-DCORE=1", "-DPIN=4"])

    def test_the_repositorys_envs_resolve(self):
        for t in R.load_targets()["targets"]:
            flags = R.defines(t["device"], t["env"])
            # every env sets the USB mode it runs (CDC on boot, or the device's own USB); a classic
            # ESP32 has no USB of its own (a serial bridge chip), so nothing to set
            if t["chip"] == "esp32":
                continue
            self.assertTrue(any(f.startswith("-DARDUINO_USB_MODE=") for f in flags), (t["device"], t["env"]))


class TestImages(unittest.TestCase):
    def test_partitions_parse_to_the_md5_entry(self):
        p = R.parse_partitions(table())
        self.assertEqual([e["label"] for e in p], [r[4] for r in DEFAULT_CSV])
        self.assertEqual(p[2]["offset"], 0x10000)

    def test_collect_describes_and_copies(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            b = Build(tmp)
            e = R.collect(TARGET, "0.1.0", b.dir, b.boot_app0, tmp / "out", "a41b57c8", '{"device":"chipcell"}')
            offsets = {f["role"]: f["offset"] for f in e["files"]}
            self.assertEqual(offsets, {"bootloader": 0, "partitions": 0x8000, "otadata": 0xE000, "app": 0x10000})
            self.assertEqual(e["flash_size"], "4MB")
            self.assertEqual(e["app"]["slot_size"], 0x140000)
            self.assertEqual(e["app"]["idf"], "v5.5.1")
            self.assertEqual(e["manifest"]["hash"], "a41b57c8")
            self.assertTrue((tmp / "out/chipcell/s3-supermini/app.bin").exists())

    def test_an_app_too_big_for_its_slot_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            b = Build(tmp, app_size=0x140001)
            with self.assertRaisesRegex(R.ReleaseError, "smallest slot"):
                R.collect(TARGET, "0.1.0", b.dir, b.boot_app0, tmp / "out")

    def test_an_image_for_another_chip_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            b = Build(tmp, chip_id=5)
            with self.assertRaisesRegex(R.ReleaseError, "chip id 5"):
                R.collect(TARGET, "0.1.0", b.dir, b.boot_app0, tmp / "out")

    def test_a_table_without_two_slots_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            rows = [(1, 0x02, 0x9000, 0x5000, "nvs"), (0, 0x00, 0x10000, 0x300000, "factory")]
            b = Build(tmp, parts=table(rows))
            with self.assertRaisesRegex(R.ReleaseError, "two OTA slots"):
                R.collect(TARGET, "0.1.0", b.dir, b.boot_app0, tmp / "out")


    def test_another_devices_or_an_untagged_app_is_refused(self):
        for tag in (b"chromafield", None):
            with tempfile.TemporaryDirectory() as d:
                tmp = Path(d)
                b = Build(tmp, tag=tag)
                with self.assertRaisesRegex(R.ReleaseError, "tagged"):
                    R.collect(TARGET, "0.1.0", b.dir, b.boot_app0, tmp / "out")


DEV_KEY = R.KEYS / "dev-signing-key.pem"


@unittest.skipUnless(shutil.which("openssl"), "openssl")
class TestSigning(unittest.TestCase):
    def test_the_dev_key_signs_and_is_named(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            b = Build(tmp)
            e = R.collect(TARGET, "0.1.0", b.dir, b.boot_app0, tmp / "out", key=DEV_KEY)
            sig = next(f for f in e["files"] if f["role"] == "app")["signature"]
            self.assertEqual(sig["key"], "dev")
            self.assertEqual(len(bytes.fromhex(sig["ecdsa_p256"])), 64)

    def test_a_key_not_in_the_keys_folder_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            key = Path(d) / "other.pem"
            subprocess.run(["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(key)],
                           check=True)
            with self.assertRaisesRegex(R.ReleaseError, "not in tools/release/keys"):
                R.key_name(key)

    def test_der_signatures_with_short_and_padded_numbers(self):
        r, s = b"\x00" + b"\x80" + b"\x01" * 31, b"\x05" * 31
        der = bytes([0x30, 4 + len(r) + len(s), 0x02, len(r)]) + r + bytes([0x02, len(s)]) + s
        raw = R._der_signature_to_raw(der)
        self.assertEqual(raw[:32], b"\x80" + b"\x01" * 31)
        self.assertEqual(raw[32:], b"\x00" + b"\x05" * 31)


class TestKeys(unittest.TestCase):
    def test_keys_header_is_what_the_keys_say(self):
        self.assertEqual(R.KEYS_HEADER.read_text(), R.keys_header())
        self.assertEqual(R.KEYS_TS.read_text(), R.keys_ts())

    def test_the_dev_key_is_trusted_only_where_dev_builds_say(self):
        text = R.keys_header()
        self.assertIn("#if MC_OTA_TRUST_DEV\n    {\"dev\"", text)

    def test_a_public_key_must_be_p256(self):
        with self.assertRaises(R.ReleaseError):
            R.public_point("-----BEGIN PUBLIC KEY-----\nAAAA\n-----END PUBLIC KEY-----")


class TestRelease(unittest.TestCase):
    def _release(self, tmp: Path, version: str, sub: str) -> Path:
        b = Build(tmp / sub)
        R.collect(TARGET, version, b.dir, b.boot_app0, tmp / sub / "targets", "a41b57c8", "{}")
        out = tmp / sub / "assets"
        R.assemble(version, "release", "abc", "2026-12-13T00:00:00Z", tmp / sub / "targets", out)
        return out

    def test_assemble_then_site(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            a, b = self._release(tmp, "0.1.0", "a"), self._release(tmp, "0.10.0", "b")
            n = self._release(tmp, "0.10.1-next.7", "n")
            assets = sorted(p.name for p in a.iterdir())
            self.assertIn("chipcell-s3-supermini-app.bin", assets)
            self.assertIn("chipcell-s3-supermini-manifest.json", assets)
            idx = R.site([a, b], n, tmp / "site")
            self.assertEqual(idx["latest"], "0.10.0")
            self.assertEqual([r["version"] for r in idx["releases"]], ["0.10.0", "0.1.0"])
            fw = tmp / "site/firmware"
            self.assertTrue((fw / "v0.1.0/chipcell/s3-supermini/app.bin").exists())
            self.assertTrue((fw / "next/release.json").exists())
            self.assertEqual(json.loads((fw / "index.json").read_text())["next"]["version"], "0.10.1-next.7")

    def test_a_changed_asset_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            a = self._release(tmp, "0.1.0", "a")
            (a / "chipcell-s3-supermini-app.bin").write_bytes(b"\xE9tampered")
            with self.assertRaisesRegex(R.ReleaseError, "hash"):
                R.site([a], None, tmp / "site")

    def test_a_target_of_another_version_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            tmp = Path(d)
            b = Build(tmp)
            R.collect(TARGET, "0.1.0", b.dir, b.boot_app0, tmp / "targets")
            with self.assertRaisesRegex(R.ReleaseError, "another version"):
                R.assemble("0.2.0", "release", "abc", "now", tmp / "targets", tmp / "assets")


class TestManifest(unittest.TestCase):
    """The manifests the firmware carries, from the controls as the envs build them; the hashes cell-universe pins."""

    def test_chipcell_and_chromafield_s3(self):
        h, text = R.manifest(R.find_target("chipcell/s3-devkitc"), "0.1.0")
        self.assertEqual(h, "a41b57c8")
        self.assertIn('"device":"chipcell"', text)
        h, _ = R.manifest(R.find_target("chromafield/s3-devkitc"), "0.2.0")
        self.assertEqual(h, "0ed2b3bf")

    def test_every_target_dumps(self):
        for t in R.load_targets()["targets"]:
            if "controls" not in t:  # fifth's hardware test declares no controls
                continue
            h, text = R.manifest(t, "9.9.9")
            self.assertRegex(h, r"^[0-9a-f]{8}$")
            self.assertIn('"version":"9.9.9"', text)

    def test_the_command_prints_the_manifest_with_json(self):
        import contextlib, io, json
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(R.main(["manifest", "--target", "chipcell/s3-devkitc", "--version", "0.1.0", "--json"]), 0)
        self.assertEqual(json.loads(out.getvalue())["device"], "chipcell")


if __name__ == "__main__":
    unittest.main()
