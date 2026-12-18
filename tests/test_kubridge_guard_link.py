"""3.2.1 source check: every kubridge function the port or vitaGL calls is wrapped at link time by vita/vgx-game/kubridge_guard.cpp.

A kubridge import that the console's kubridge does not export (kuPowerGetSysClockFrequency, new in kubridge 0.3.1) stays unlinked, and a call
through it jumps to address 0 (3.2 start-up crash, issue #53). `if (fn)` cannot see that: a weak import always has a stub address. So the only
safe way to call a ku* function is through its __wrap_ guard. This test fails when a new ku* function appears in the sources (or in a vitaGL
patch) without a --wrap in vita/vgx-game/CMakeLists.txt and a __wrap_ definition in the guard.

    python3 -m unittest tests/test_kubridge_guard_link.py      (or: python3 tests/test_kubridge_guard_link.py)
"""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
GUARD = ROOT / "vita/vgx-game/kubridge_guard.cpp"
CMAKE = ROOT / "vita/vgx-game/CMakeLists.txt"
SCAN_DIRS = ["platform", "vita", "net", "decomp/src", "tools/vitagl"]
SCAN_EXT = {".cpp", ".h", ".hpp", ".c", ".patch", ".sh"}
KU = re.compile(r"\bku[A-Z][a-z]+[A-Z][A-Za-z0-9]*\b")   # kuKernelFlushCaches, kuPowerGetSysClockFrequency, ... (not "kuModern", a local variable)
NOT_FUNCTIONS = set()


def used_functions():
    found = {}
    for d in SCAN_DIRS:
        for p in (ROOT / d).rglob("*"):
            if p.suffix not in SCAN_EXT or not p.is_file() or p == GUARD:
                continue
            for name in KU.findall(p.read_text(errors="replace")):
                if name not in NOT_FUNCTIONS:
                    found.setdefault(name, set()).add(str(p.relative_to(ROOT)))
    return found


class KubridgeGuardLink(unittest.TestCase):
    def test_every_ku_function_is_wrapped(self):
        used = used_functions()
        self.assertTrue(used, "no ku* function found: the scan is broken")
        cmake = CMAKE.read_text()
        guard = GUARD.read_text()
        for name, files in sorted(used.items()):
            with self.subTest(function=name):
                self.assertIn(f'"-Wl,--wrap={name}"', cmake, f"{name} is used in {sorted(files)[:3]} but not wrapped in CMakeLists.txt")
                self.assertRegex(guard, rf"__wrap_{name}\s*\(", f"{name} has no __wrap_ definition in kubridge_guard.cpp")
                self.assertRegex(guard, rf"__real_{name}\s*\(", f"{name} is not reached through __real_ in kubridge_guard.cpp")

    def test_no_stray_wrap_without_use(self):
        cmake = CMAKE.read_text()
        used = used_functions()
        for name in re.findall(r'--wrap=(ku[A-Z]\w+)"', cmake):
            self.assertIn(name, used, f"{name} is wrapped but nothing calls it any more")

    def test_guard_is_in_the_link(self):
        self.assertIn("kubridge_guard.cpp", CMAKE.read_text())

    def test_all_three_probes_are_looked_at_by_the_decoder(self):
        guard = GUARD.read_text()
        for name in re.findall(r'--wrap=(ku[A-Z]\w+)"', CMAKE.read_text()):
            self.assertIn(f'"{name}"', guard, f"{name} is missing in the guard's kNames table")


if __name__ == "__main__":
    unittest.main()
