#!/usr/bin/env python3
"""Every sound Tico.cpp names on its default path is in the sound table (AudSoundId.hpp); the only other name is the
one kept for GXV_FIX_TICOSOUND=0."""
import os, re, unittest

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

class TicoSoundName(unittest.TestCase):
    def test_names_are_in_the_table(self):
        ids = set(re.findall(r"\b(SE_[A-Z0-9_]+)\s*=", open(os.path.join(root, "decomp/include/Game/AudioLib/AudSoundId.hpp")).read()))
        src = open(os.path.join(root, "decomp/src/Game/NPC/Tico.cpp")).read()
        old = 'fix ? "SE_SM_BUTLER_ABSORB" : "SE_BM_BUTLER_ABSORB"'
        missing = sorted(n for n in set(re.findall(r'"(SE_[A-Z0-9_]+)"', src.replace(old, '"SE_SM_BUTLER_ABSORB"'))) if n not in ids)
        self.assertEqual(missing, [])


if __name__ == "__main__":
    unittest.main()
