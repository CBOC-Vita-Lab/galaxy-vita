#!/usr/bin/env python3
"""Offline tests for tools/rank_blend_ledger.py."""

import unittest
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import rank_blend_ledger as ranker


def header(time, duration="5.0", signatures=1, dropped=0, unbounded=0):
    return (f"{time} blend-ledger: {duration} s EFB blended color signatures={signatures} dropped={dropped} "
            f"unbounded={unbounded} (estimated projected screens per window)")


def row(time, *, stage="4aa29ec8", phase=2, width=960, height=544, samples=1, fs_id=33, key="0123456789abcdef",
        draws=2, coverage="1.06", src=4, dst=5, texid=91, texsize="256x256"):
    return (f"{time} blend-ledger top 1: stage {stage} phase {phase} EFB {width}x{height} samples {samples} fs {fs_id} key {key} "
            f"draws {draws} coverage {coverage} screens; blend 1 src {src} dst {dst} eq 0 color-mask f alpha-mask 0 "
            f"dst-alpha-zero 0; texture known:{texid} {texsize}")


def log(*windows):
    lines = ["21:00:00.000 load-split: scene build of HeavenlyBeachGalaxy (key 4aa29ec8): wall 2.0 s on the loading thread",
             "21:00:05.000 xskip: control (first controllable turn) stage=HeavenlyBeachGalaxy scene-turn=1"]
    lines.extend(windows)
    return lines


class RankBlendLedgerTest(unittest.TestCase):
    def test_two_ids_of_one_material_are_one_window(self):
        result = ranker.rank(log(header("21:00:11.000", signatures=2), row("21:00:11.001"),
                                 row("21:00:11.012", texid=43).replace("top 1:", "top 2:")))
        self.assertEqual(len(result["ranked"]), 1)
        self.assertEqual(result["ranked"][0][1]["windows"], 1)
        self.assertEqual(result["ranked"][0][1]["draws"], 4)

    def test_excludes_window_straddling_first_controllable_turn(self):
        lines = log(header("21:00:08.000"), row("21:00:08.000"),
                    header("21:00:14.000"), row("21:00:14.000"))
        result = ranker.rank(lines)
        self.assertEqual(result["straddled"], 1)
        self.assertEqual(result["accepted"], 1)

    def test_does_not_combine_ephemeral_ids_and_separates_phases_and_modes(self):
        lines = log(
            header("21:00:11.000", signatures=2),
            row("21:00:11.000", fs_id=33, texid=91, coverage="1.0"),
            row("21:00:11.000", phase=3, fs_id=47, texid=110, coverage="0.3"),
            header("21:00:17.000", signatures=2),
            row("21:00:17.000", fs_id=81, texid=502, coverage="0.5"),
            row("21:00:17.000", phase=2, width=720, height=404, samples=2, fs_id=90, texid=600, coverage="0.9"),
        )
        result = ranker.rank(lines)
        self.assertEqual(result["accepted"], 2)
        groups = result["ranked"]
        same_stable = [value for key, value in groups if key[1] == "0123456789abcdef" and key[2] == 2 and key[3] == 960]
        self.assertEqual(len(same_stable), 1)
        self.assertEqual(same_stable[0]["coverage"], 1.5)
        self.assertEqual(same_stable[0]["draws"], 4)
        self.assertEqual(len(groups), 3)

    def test_excludes_windows_overlapping_a_stage_load(self):
        lines = log("21:00:12.000 load-split: scene build of SomeOtherGalaxy (key aabbccdd): wall 3.0 s on the loading thread",
                    header("21:00:13.000"), row("21:00:13.000"),
                    "21:00:14.000 xskip: control (first controllable turn) stage=HeavenlyBeachGalaxy scene-turn=2",
                    header("21:00:19.200"), row("21:00:19.200"))
        result = ranker.rank(lines)
        self.assertEqual(result["straddled"], 1)
        self.assertEqual(result["accepted"], 1)

    def test_malformed_top_row_fails_closed(self):
        with self.assertRaisesRegex(ValueError, "malformed blend-ledger top row"):
            ranker.rank(log(header("21:00:11.000"), "21:00:11.000 blend-ledger top 1: fs 33"))

    def test_mixed_stage_rows_reject_entire_window(self):
        result = ranker.rank(log(header("21:00:11.000", signatures=2), row("21:00:11.000"),
                                 row("21:00:11.000", stage="deadbeef")))
        self.assertEqual(result["wrong_stage"], 1)
        self.assertEqual(result["accepted"], 0)


if __name__ == "__main__":
    unittest.main()
