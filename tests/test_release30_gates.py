"""tools/release30_gates.py tree / info / vpk follow the release version of the tree's cboc-release.json (3.0, 3.1, ...) instead of hardcoding one;
the service-visible app version stays 3.0.0 on purpose (COMPAT_APP_VERSION) and tools/release30.sh / make_public_snapshot.sh take their values from `info`."""
from pathlib import Path
import io
import re
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
GATES = ROOT / "tools/release30_gates.py"
FILES = ("platform/src/mp/mp_service.cpp", "net/src/online/np_app_version.h", "vita/vgx-game/CMakeLists.txt", "cboc-release.json", "docs/RELEASE.json",
         "server/wrangler.smg.toml")


def gates(*args):
    r = subprocess.run([sys.executable, "-I", str(GATES), *args], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


class Release30GatesTests(unittest.TestCase):
    def fixture(self, directory):
        for f in FILES:
            (Path(directory) / f).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / f, Path(directory) / f)
        return Path(directory)

    def test_this_tree_is_consistent(self):
        rc, out = gates("tree", "--root", str(ROOT))
        self.assertEqual(rc, 0, out)
        self.assertIn("SMG_APP_VERSION / np_app_version / service allow-lists 3.0.0", out)

    def test_values_follow_cboc_release_json(self):
        rc, out = gates("info", "--root", str(ROOT), "--field", "version")
        version = out.strip()
        self.assertEqual(rc, 0)
        parts = version.split(".")
        patch = int(parts[2]) if len(parts) > 2 else 0
        self.assertEqual(gates("info", "--root", str(ROOT), "--field", "vpk")[1].strip(), f"{int(parts[0]):02d}.{int(parts[1]) * 10 + patch:02d}")
        self.assertEqual(gates("info", "--root", str(ROOT), "--field", "tag")[1].strip(), f"v{version}" if patch or len(parts) > 2 else f"v{version}.0")
        self.assertEqual(gates("info", "--root", str(ROOT), "--field", "message")[1].strip(), f"Galaxy Vita {version}")
        # the multiplayer build id stays 3.0.0 whatever the release version is: 3.1 plays with 3.0 - 3.0.4 consoles
        self.assertEqual(gates("info", "--root", str(ROOT), "--field", "id")[1].strip(), "3.0.0")

    def test_tree_is_version_agnostic_and_catches_a_mixed_tree(self):
        with tempfile.TemporaryDirectory() as d:
            root = self.fixture(d)
            self.assertEqual(gates("tree", "--root", str(root))[0], 0)
            # a consistent 3.0 tree passes too (from whatever release this tree is)
            v = json.loads((root / "cboc-release.json").read_text())["version"]
            vpk = gates("info", "--root", str(root), "--field", "vpk")[1].strip()
            for f, pairs in {"cboc-release.json": [(f'"galaxy-v{v}"', '"galaxy-v3.0"'), (f'"version": "{v}"', '"version": "3.0"')],
                             "docs/RELEASE.json": [(f'"galaxy-v{v}"', '"galaxy-v3.0"'), (f'"version": "{v}"', '"version": "3.0"')],
                             "vita/vgx-game/CMakeLists.txt": [(f"VERSION {vpk}", "VERSION 03.00")]}.items():
                text = (root / f).read_text()
                for old, new in pairs:
                    self.assertIn(old, text, f"{f}: {old}")
                    text = text.replace(old, new, 1)
                (root / f).write_text(text)
            self.assertEqual(gates("tree", "--root", str(root))[0], 0, gates("tree", "--root", str(root))[1])
            self.assertEqual(gates("info", "--root", str(root), "--field", "vpk")[1].strip(), "03.00")
            # a VPK version that disagrees with cboc-release.json fails
            text = (root / "vita/vgx-game/CMakeLists.txt").read_text().replace("VERSION 03.00", "VERSION 03.10", 1)
            (root / "vita/vgx-game/CMakeLists.txt").write_text(text)
            rc, out = gates("tree", "--root", str(root))
            self.assertEqual(rc, 1)
            self.assertIn("VERSION 03.00", out)

    def test_app_version_must_stay_compatible(self):
        with tempfile.TemporaryDirectory() as d:
            root = self.fixture(d)
            p = root / "platform/src/mp/mp_service.cpp"
            p.write_text(p.read_text().replace('#define SMG_APP_VERSION "3.0.0"', '#define SMG_APP_VERSION "3.1.0"', 1))
            rc, out = gates("tree", "--root", str(root))
            self.assertEqual(rc, 1)
            self.assertIn("SMG_APP_VERSION", out)

    def test_vpk_gate_reads_the_tree_version(self):
        with tempfile.TemporaryDirectory() as d:
            root = self.fixture(d)
            eboot = Path(d) / "eboot.bin"
            eboot.write_bytes(b"eboot")
            want = gates("info", "--root", str(root), "--field", "vpk")[1].strip()
            names = ["eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png", "sce_sys/pic0.png", "sce_sys/livearea/contents/template.xml",
                     "shadercache/vgx_stagewarm.bin", "shadercache/0123abcd/v3/seed.c182"]
            for version, expect in ((want, 0), ("03.00", 1)):
                vpk = Path(d) / f"{version}.vpk"
                with zipfile.ZipFile(vpk, "w") as z:
                    for n in names:
                        z.writestr(n, b"eboot" if n == "eboot.bin" else (b"SMGV00001\0" + version.encode() + b"\0" if n.endswith("param.sfo") else b"x"))
                rc, out = gates("vpk", "--vpk", str(vpk), "--eboot", str(eboot), "--root", str(root))
                self.assertEqual(rc, expect, out)

    def test_scripts_take_the_release_from_the_gates(self):
        text = (ROOT / "tools/release30.sh").read_text()
        self.assertNotRegex(text, r"RELEASE_LABEL=3\.0|VPK_VERSION=03\.00|RELEASE_ID=3\.0\.0;")
        for field in ("label", "id", "vpk"):
            self.assertIn(f"info --root \"$PRE\" --field {field}", text)
        snap = (ROOT / "tools/make_public_snapshot.sh").read_text()
        self.assertNotRegex(snap, r"TAG=\$\{TAG:-v3\.0\.0\}|printf 'Galaxy Vita 3\.0")
        self.assertIn("--field tag", snap)


if __name__ == "__main__":
    unittest.main()
