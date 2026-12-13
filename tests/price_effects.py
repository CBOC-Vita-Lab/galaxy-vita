#!/usr/bin/env python3
import os
import sys
import tempfile
import unittest
from dataclasses import replace

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import price_effects as price


def row(seq, x, scene="water", kind="ocean", size="960x544", draws=10, idx=1000,
        hit=1, refused=0, pixel=100, ta=50, msaa=2, stage="4aa29ec8", cls="ocean"):
    return price.Row(seq * 0.1, seq, stage, cls, x, scene, kind, size, msaa, draws, idx,
                     hit, 100, (x - 1) * hit, refused, ta, pixel, 500)


def pattern(xs, costs):
    return [row(i, xs[i], pixel=costs[i], ta=costs[i] // 2) for i in range(4)]


def shader_rows():
    rows = []
    for seq in range(60):
        arm = (seq // 4) % 5
        key = price.R13_KEYS[arm]
        extra = int((seq % 4 in (1, 2)) != (seq // 20 == 1))
        rows.append(price.parse_row(
            f"12:40:01.999 gpu-price: seq={seq} stage=4aa29ec8 class={key} x={1 + extra} scene=0 kind=0 "
            f"size=960x544 msaa=2 draws=120 idx=100000 hit=1 hitidx={price.R13_INDICES[key]} extra={extra} "
            f"refused=0 ta={4200 + extra * (5 - arm)} pixel={6310 + extra * (arm + 1)} feed=3200 sweep=5"))
    return rows


class PriceEffectsTest(unittest.TestCase):
    def test_sibling_keys_stay_in_the_same_mesh_slots(self):
        keys = [f"{i:016x}" for i in range(1,6)]
        rows = [replace(r, cls=keys[(r.seq//4)%5]) for r in shader_rows()]
        result = price.analyze(rows, shader_keys=keys)
        self.assertEqual({r["class"]: r["n"] for r in result["results"]}, dict.fromkeys(keys,6))
        for invalid in (keys[:-1], keys[::-1], keys[:4] + [keys[0]], keys[:4] + ["0"*16], keys[:4] + ["junk"]):
            with self.assertRaises(ValueError):
                price.analyze(rows,shader_keys=invalid)
        with self.assertRaises(ValueError):
            price.analyze([row(0,1)], shader_keys=keys)
        with self.assertRaises(ValueError):
            price.analyze(rows)
        rows[0] = replace(rows[0],hitidx=1785)
        self.assertGreater(price.analyze(rows,shader_keys=keys)["exclusions"]["shader_workload_pairs"],0)

    def test_shader_sweep_ranks_single_draw_signed_deltas(self):
        self.assertEqual(sum(price.R13_INDICES.values()), 9177)
        report = price.analyze(shader_rows())
        by_key = {r["class"]: r for r in report["results"]}
        self.assertEqual(len(by_key), 5)
        for arm, key in enumerate(price.R13_KEYS):
            r = by_key[key]
            self.assertEqual(r["n"], 6)
            self.assertEqual(r["control_parity"], {"even": 3, "odd": 3})
            self.assertEqual(r["pixel_us"]["median"], arm + 1)
            self.assertEqual(r["pixel_us"]["rank"], 5 - arm)
            self.assertEqual(r["ta_us"]["rank"], arm + 1)
            for sample in r["samples"]:
                self.assertEqual(sample["control_seq"] % 2, sample["extra_seq"] % 2)
                self.assertEqual(abs(sample["control_seq"] - sample["extra_seq"]), 2)

    def test_shader_sweep_rejects_mixed_or_unmatched_draws(self):
        rows = shader_rows()
        with self.assertRaises(ValueError):
            price.analyze(rows + [row(60, 1)])
        with self.assertRaises(ValueError):
            price.analyze([replace(rows[0], cls=price.R13_KEYS[4])] + rows[1:])
        rows[0] = replace(rows[0], hit=2, hitidx=3648)
        rows[3] = replace(rows[3], kind="1")
        rows[4] = replace(rows[4], hitidx=1824)
        rows[8] = replace(rows[8], extra=1)
        rows[12] = replace(rows[12], refused=1)
        rows[20:24] = [replace(r, x=3-r.x, extra=1-r.extra) for r in rows[20:24]]
        rejected = price.analyze(rows)["exclusions"]
        self.assertEqual(rejected["shader_workload_pairs"], 3)
        self.assertEqual(rejected["submission_pairs"], 1)
        self.assertEqual(rejected["refused_pairs"], 1)
        self.assertEqual(rejected["wrong_patterns"], 1)

    def test_focused_sweep(self):
        rows = [replace(row(i + offset, x, pixel=x * 100), sweep=4)
                for offset in (0, 16, 48) for i, x in enumerate([1, 2, 2, 1])]
        self.assertEqual(price.analyze(rows)["exclusions"]["missing_group_gaps"], 1)
        with self.assertRaises(ValueError):
            price.analyze(rows + [row(88, 1)])

    def test_abba_sums_scenes_and_signed_quantiles(self):
        rows = []
        xs = [1, 2, 2, 1]
        p = [100, 130, 115, 100]
        for i in range(4):
            rows += [row(i, xs[i], scene="water", pixel=p[i], ta=p[i] // 2),
                     row(i, xs[i], scene="spray", pixel=20, ta=10)]
        out = price.analyze(rows)["results"][0]
        self.assertEqual(out["n"], 2)
        self.assertEqual(out["pixel_us"]["median"], 22.5)
        self.assertEqual(out["pixel_us"]["p25"], 18.75)
        self.assertEqual(out["pixel_us"]["p75"], 26.25)
        self.assertEqual(out["ta_us"]["median"], 11)
        self.assertIsNone(out["pixel_us"]["rank"])
        self.assertTrue(out["thin"])

    def test_baab_and_negative_median_is_not_ranked(self):
        rows = pattern([2, 1, 1, 2], [90, 100, 100, 90])
        out = price.analyze(rows)["results"][0]
        self.assertEqual(out["pixel_us"]["median"], -10)
        self.assertIsNone(out["pixel_us"]["rank"])

    def test_skips_bad_pattern_refusal_gaps_and_workload(self):
        report = price.analyze(pattern([1, 1, 2, 2], [1, 2, 3, 4]))
        self.assertEqual(report["exclusions"]["wrong_patterns"], 1)
        rows = pattern([1, 2, 2, 1], [1, 2, 3, 4])
        report = price.analyze([r for r in rows if r.seq != 3])
        self.assertEqual(report["exclusions"]["incomplete_groups"], 1)
        rows[2] = row(2, 2, refused=1)
        report = price.analyze(rows)
        self.assertEqual(report["exclusions"]["refused_pairs"], 1)
        rows = pattern([1, 2, 2, 1], [1, 2, 3, 4])
        rows[2] = row(2, 2, draws=20)
        report = price.analyze(rows)
        self.assertEqual(report["exclusions"]["workload_pairs"], 1)
        gap_rows = rows[:4] + [row(i + 88, [1, 2, 2, 1][i]) for i in range(4)]
        report = price.analyze(gap_rows)
        self.assertEqual(report["exclusions"]["missing_group_gaps"], 1)
        no_hit = pattern([1, 2, 2, 1], [1, 2, 3, 4])
        no_hit[0] = row(0, 1, hit=0)
        report = price.analyze(no_hit)
        self.assertEqual(report["exclusions"]["untagged_pairs"], 1)

    def test_duplicate_scene_is_ambiguous(self):
        rows = pattern([1, 2, 2, 1], [1, 2, 3, 4])
        report = price.analyze(rows + [rows[0]])
        self.assertEqual(report["exclusions"]["ambiguous_groups"], 1)

    def test_requires_actual_treatment_and_skips_other_classes_between_sweeps(self):
        rows = [row(i + offset, x, pixel=x * 100) for offset in (0, 44, 88)
                for i, x in enumerate([1, 2, 2, 1])]
        report = price.analyze(rows)
        self.assertEqual(report["exclusions"]["missing_group_gaps"], 0)
        self.assertEqual(report["results"][0]["pixel_us"]["rank"], 1)
        rows[1] = replace(rows[1], extra=0)
        self.assertEqual(price.analyze(rows)["exclusions"]["submission_pairs"], 1)

    def test_parser_and_from_control_window(self):
        template = "12:40:01.999 gpu-price: seq={seq} stage=s class=ocean x={x} scene=0 kind=0 size=960x544 msaa=2 draws=120 idx=100000 hit=10 hitidx=1000 extra=10 refused=0 ta=4200 pixel=6310 feed=3200\n"
        with tempfile.NamedTemporaryFile("w", delete=False) as f:
            f.write(template.replace("12:40:01.999", "12:40:00.000").format(seq=88, x=1))
            f.write("12:40:01.990 xskip: control (first controllable turn) stage=HeavenlyBeachGalaxy scene-turn=785\n")
            f.write(template.format(seq=0, x=1))
            f.write(template.replace("12:40:01.999", "12:40:02.999").format(seq=1, x=2))
            path = f.name
        try:
            rows, meta = price.load_rows(path, from_control=True, duration=0.5)
            self.assertEqual(len(rows), 1)
            self.assertEqual(meta["time_filtered_rows"], 2)
            self.assertEqual(rows[0].time, price.parse_clock("12:40:01.999"))
        finally:
            os.unlink(path)


if __name__ == "__main__":
    unittest.main()
