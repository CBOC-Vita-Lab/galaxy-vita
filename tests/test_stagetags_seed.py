"""Host tests for tools/seedrun/stagetags.py shader seed integrity and closure gate (issue #44)."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zipfile
from zlib import crc32

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/seedrun"))
import stagetags  # noqa: E402


def make_pack(abi, entries):
    """Build a minimal valid VGXRAM01 stages.pack."""
    n = len(entries)
    body = bytearray()
    table = bytearray()
    body_start = 40 + 24 * n
    for stage, h, payload in sorted(entries):
        off = body_start + len(body)
        table.extend(struct.pack("<IIQQ", stage, len(payload), h, off))
        body.extend(payload)
        while len(body) % 4:
            body.append(0)
    total = body_start + len(body)
    hdr = struct.pack("<8sIIQQ", b"VGXRAM01", 1, n, total, abi) + b"\x00" * 8
    return bytes(hdr + table + body)


def make_seed(abi, entries):
    """Build a minimal valid SMGSEED1 v3/seed.c182."""
    table = bytearray()
    body = bytearray()
    for kind, h, payload in sorted(entries):
        table.extend(struct.pack("<IIQII", kind, len(payload), h, len(body), crc32(payload) & 0xFFFFFFFF))
        body.extend(payload)
    hdr = struct.pack("<8sIIQII", b"SMGSEED1", 1, len(entries), abi, len(body), crc32(table) & 0xFFFFFFFF)
    return bytes(hdr + table + body)


def make_shaderlist(gen):
    return struct.pack("<8sIIII", b"VGXSHL01", 100, 412, gen, 0)


class StageTagsSeedTests(unittest.TestCase):
    def test_builtin_selftest(self):
        stagetags.selftest()

    def test_compact_vpk_integrity_checks(self):
        gen = stagetags._parse_shadergen_version(ROOT)
        self.assertIsNotNone(gen)
        recs, _ = stagetags.legacy(stagetags.synth())
        stagewarm = stagetags.encode(recs)
        entries = [(1, 0xAB00000000000001, b"GXP\x00\x01\x02\x03\x04"), (2, 0xCD00000000000002, b"GXP\x00\x05\x06\x07\x08")]
        abi = 0x0123456789ABCDEF

        def write_vpk(path, members):
            with zipfile.ZipFile(path, "w") as z:
                for name, data in members.items():
                    z.writestr(name, data)

        with tempfile.TemporaryDirectory(prefix="stagetags-seed-") as td:
            td_p = Path(td)
            base_members = {
                "eboot.bin": b"SCE",
                "sce_sys/param.sfo": b"SFO",
                "shadercache/vgx_stagewarm.bin": stagewarm,
                "shadercache/vgx_shaderlist.bin": make_shaderlist(gen),
                "shadercache/b4d4c2a9/stages.pack": make_pack(abi, entries),
                "shadercache/b4d4c2a9/v3/seed.c182": make_seed(abi, entries),
            }

            good = td_p / "good.vpk"
            write_vpk(good, base_members)
            self.assertEqual(stagetags.checkvpk(good, compact=True, tree=ROOT), [])

            # Mismatched ABI between stages.pack and seed.c182 is caught.
            bad_abi = td_p / "bad_abi.vpk"
            m = dict(base_members)
            m["shadercache/b4d4c2a9/v3/seed.c182"] = make_seed(abi ^ 1, entries)
            write_vpk(bad_abi, m)
            probs = stagetags.checkvpk(bad_abi, compact=True, tree=ROOT)
            self.assertTrue(any("ABI mismatch" in p for p in probs), probs)

            # Missing vgx_shaderlist.bin is caught.
            no_sl = td_p / "no_sl.vpk"
            m = dict(base_members)
            del m["shadercache/vgx_shaderlist.bin"]
            write_vpk(no_sl, m)
            probs = stagetags.checkvpk(no_sl, compact=True, tree=ROOT)
            self.assertTrue(any("vgx_shaderlist.bin" in p for p in probs), probs)

            # Wrong generator version in vgx_shaderlist.bin is caught.
            bad_gen = td_p / "bad_gen.vpk"
            m = dict(base_members)
            m["shadercache/vgx_shaderlist.bin"] = make_shaderlist(gen + 1)
            write_vpk(bad_gen, m)
            probs = stagetags.checkvpk(bad_gen, compact=True, tree=ROOT)
            self.assertTrue(any("generator version" in p for p in probs), probs)

            # Corrupted seed.c182 table CRC is caught.
            bad_crc = td_p / "bad_crc.vpk"
            m = dict(base_members)
            corrupt = bytearray(m["shadercache/b4d4c2a9/v3/seed.c182"])
            corrupt[28] ^= 0xFF
            m["shadercache/b4d4c2a9/v3/seed.c182"] = bytes(corrupt)
            write_vpk(bad_crc, m)
            probs = stagetags.checkvpk(bad_crc, compact=True, tree=ROOT)
            self.assertTrue(any("CRC32" in p for p in probs), probs)

            # Corrupted seed.c182 per-entry payload byte is caught (not just header table CRC).
            bad_payload = td_p / "bad_payload.vpk"
            m = dict(base_members)
            corrupt_p = bytearray(m["shadercache/b4d4c2a9/v3/seed.c182"])
            corrupt_p[-1] ^= 0x55
            m["shadercache/b4d4c2a9/v3/seed.c182"] = bytes(corrupt_p)
            write_vpk(bad_payload, m)
            probs = stagetags.checkvpk(bad_payload, compact=True, tree=ROOT)
            self.assertTrue(any("payload CRC32" in p for p in probs), probs)

            # --loose cannot be combined with --closure.
            probs = stagetags.checkvpk(good, compact=False, tree=ROOT, closure=True)
            self.assertTrue(any("cannot be combined with --loose" in p for p in probs), probs)

            # Bad CLI flag or missing --tree argument exits cleanly without IndexError.
            with self.assertRaises(SystemExit):
                stagetags._parse_vpk_flags(["--tree"], "checkvpk")
            with self.assertRaises(SystemExit):
                stagetags._parse_vpk_flags(["--unknown"], "checkvpk")

            # Closure check fails cleanly (no formatting crash) when stagewarm keys are missing from shaderlist.
            probs = stagetags.checkvpk(good, compact=True, tree=ROOT, closure=True)
            self.assertTrue(any("seed closure FAILED" in p for p in probs), probs)


if __name__ == "__main__":
    unittest.main()
