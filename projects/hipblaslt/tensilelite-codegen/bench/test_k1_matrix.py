# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import importlib.util
from collections import Counter
from itertools import pairwise
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("gfx90a_k1", Path(__file__).with_name("gfx90a-k1.py"))
k1 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(k1)


class MatrixReceiptTest(unittest.TestCase):
    profiles = ("stock", "candidate", "baseline-repeat")
    device = "device\tmock\tgfx90a\t104\t70204\t70204"
    problems = ["\t".join(("problem", str(index), *("1",) * 14)) for index in range(3)]

    def rows(self, profiles=None):
        profiles = profiles or self.profiles
        samples = [f"sample\t{round_index}\t{position}\t{profiles[(round_index + position) % len(profiles)]}\t1.0"
                   for round_index in range(3) for position in range(len(profiles))]
        return [self.device, *self.problems, "\t".join(("verified", *profiles)), *samples, "postverified"]

    def parse(self, rows):
        return k1.read_receipt("\n".join(rows), 3, 5, cpu_only=True,
                               image_profiles=self.profiles, baseline="stock")

    def test_paired_samples(self):
        timings = self.parse(self.rows())["timings"]
        self.assertEqual(timings["samples_us"]["stock"], [1.0] * 3)
        self.assertEqual(timings["paired_change_percent_vs_baseline"]["baseline-repeat"]["median"], 0)

    def test_position_matching_and_batch_size(self):
        samples = []
        for round_index in range(4):
            for position, cost in enumerate((10, 20, 40)):
                profile = self.profiles[(round_index + position) % len(self.profiles)]
                time = cost * (0.8 if profile == "candidate" else 1.0)
                samples.append(["sample", str(round_index), str(position), profile, str(time)])
        marker = ["launches_per_sample", "32"]
        timings = k1.read_samples([marker, *samples], 4, 5, self.profiles, baseline="stock", launches=32)
        matched = timings["position_matched_change_percent_vs_baseline"]
        self.assertAlmostEqual(matched["candidate"]["median"], -20.0)
        self.assertEqual(matched["baseline-repeat"]["median"], 0)
        self.assertEqual(timings["launches_per_sample"], 32)
        for bad in (samples, [["launches_per_sample", "16"], *samples], [marker, marker, *samples]):
            with self.assertRaisesRegex(ValueError, "launches per sample"):
                k1.read_samples(bad, 4, 5, self.profiles, launches=32)

    def test_balanced_order(self):
        for count in (4, 5, 6):
            profiles = tuple(map(str, range(count)))
            period = count if count % 2 == 0 else 2 * count
            schedule = [
                [profiles[k1.sample_index(round_index, position, count, True)] for position in range(count)]
                for round_index in range(period)
            ]
            self.assertTrue(all(len(set(row)) == count for row in schedule))
            for column in zip(*schedule, strict=True):
                self.assertEqual(Counter(column), dict.fromkeys(profiles, period // count))
            pairs = Counter(pair for row in schedule for pair in pairwise(row))
            self.assertEqual(pairs, {(a, b): period // count for a in profiles for b in profiles if a != b})
            rows = [["sample_order", "balanced"]]
            for round_index, row in enumerate(schedule):
                for position, profile in enumerate(row):
                    rows.append(["sample", str(round_index), str(position), profile, str(position + 1)])
            report = k1.read_samples(rows, period, 0, profiles, baseline="0", balanced=True)
            self.assertEqual(report["sample_order"], "balanced")
            self.assertTrue(all(result["median"] == 0
                                for result in report["position_matched_change_percent_vs_baseline"].values()))
            with self.assertRaisesRegex(ValueError, "timing order"):
                k1.read_samples(rows, period, 0, profiles)

    def test_same_image_module_count(self):
        marker = "module_loading\tshared\t2"
        rows = [marker, *self.rows()]
        report = k1.read_receipt("\n".join(rows), 3, 5, cpu_only=True,
                                 image_profiles=self.profiles, module_count=2, share_module=True)
        self.assertEqual(report["module_loading"], {"mode": "shared", "loaded_modules": 2})
        for bad in (self.rows(), ["module_loading\tshared\t3", *self.rows()]):
            with self.assertRaisesRegex(ValueError, "loaded module count"):
                k1.read_receipt("\n".join(bad), 3, 5, cpu_only=True, image_profiles=self.profiles,
                                 module_count=2, share_module=True)

    def test_failed_gate_cannot_produce_timings(self):
        good = self.rows()
        for bad in ([*good[:4], *good[5:]], good[:-1], [*good[:-2], good[-1], good[-2]],
                    [*good[:5], good[6], good[5], *good[6:]],
                    [*good[:5], *good[6:]],
                    ["device\tmock\tgfx950\t104\t70204\t70204", *good[1:]]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.parse(bad)

    def test_skewed_group_order(self):
        records = ["\t".join(("problem", name, *("1",) * 14)) for name in k1.SKEWED_RECORDS]
        def read(selected):
            return k1.read_receipt("\n".join([self.device, *selected, *self.rows()[4:]]),
                                   3, 5, cpu_only=True, image_profiles=self.profiles, baseline="stock",
                                   skewed_records=True)
        self.assertEqual(read(records)["fixture"], "skewed-nine-records")
        with self.assertRaises(ValueError):
            read(list(reversed(records)))
        with self.assertRaises(ValueError):
            read(records[:-1])

    def test_reordered_skewed_receipt_requires_stable_order(self):
        ordered = list(zip(k1.SKEWED_RECORDS, (1, 25, 4, 4, 60, 1, 6, 3, 12), strict=True))
        sorted_records = sorted(ordered, key=lambda record: record[1], reverse=True)

        def read(selected):
            records = ["\t".join(("problem", name, *("1",) * 13, str(groups)))
                       for name, groups in selected]
            return k1.read_receipt("\n".join([self.device, *records, *self.rows()[4:]]),
                                   3, 5, cpu_only=True, image_profiles=self.profiles, baseline="stock",
                                   skewed_records=True, skewed_order="largest-first")

        self.assertEqual(read(sorted_records)["fixture"], "skewed-nine-records-largest-first")
        with self.assertRaisesRegex(ValueError, "dispatch order"):
            read(ordered)

    def test_aligned_group_order(self):
        records = ["\t".join(("problem", name, *("1",) * 14)) for name in k1.ALIGNED_RECORDS]

        def read(selected):
            return k1.read_receipt("\n".join([self.device, *selected, *self.rows()[4:]]),
                                   3, 5, cpu_only=True, image_profiles=self.profiles, baseline="stock",
                                   aligned_records=True)
        self.assertEqual(read(records)["fixture"], "aligned-three-records")
        with self.assertRaises(ValueError):
            read(list(reversed(records)))

    def test_late_group_order_and_counts(self):
        groups = {5: "1", 64: "2", 128: "2"}
        records = ["\t".join(("problem", name, *("1",) * 13, groups.get(index, "0")))
                   for index, name in enumerate(k1.LATE_RECORDS)]
        def read(selected):
            return k1.read_receipt("\n".join([self.device, *selected, *self.rows()[4:]]),
                                   3, 5, cpu_only=True, image_profiles=self.profiles, baseline="stock",
                                   late_records=True)
        self.assertEqual(read(records)["fixture"], "late-129-records")
        with self.assertRaises(ValueError):
            read(list(reversed(records)))
        records[126] = records[126][:-1] + "1"
        with self.assertRaises(ValueError):
            read(records)

    def test_profile_selection_requires_the_control(self):
        profiles = {"a": 1, "b": 2, "c": 3}
        self.assertEqual(list(k1.select_profiles(profiles, ["c", "b", "c"], "b")), ["c", "b"])
        with self.assertRaisesRegex(ValueError, "Baseline"):
            k1.select_profiles(profiles, ["c"], "b")
        with self.assertRaisesRegex(ValueError, "Unknown profiles"):
            k1.select_profiles(profiles, ["c", "unknown"], "c")

    def test_larger_tiles_report_the_actual_grid(self):
        profiles = ("stock", "wide", "baseline-repeat")
        problems = ["\t".join(("problem", str(i), "33", "17", "32", "2", *("1",) * 10)) for i in range(3)]
        grid = ["launch-grid\tstock\t16\t16\t36", "launch-grid\twide\t32\t32\t12",
                "launch-grid\tbaseline-repeat\t16\t16\t36"]
        threads = ("launch-threads\tstock\t64", "launch-threads\twide\t256",
                   "launch-threads\tbaseline-repeat\t64")
        def read(grids, dispatch=threads):
            return k1.read_receipt("\n".join([self.device, *problems, *grids, *dispatch, *self.rows(profiles)[4:]]),
                                   3, 5, cpu_only=True, image_profiles=profiles, baseline="stock",
                                   tiles={"wide": (32, 32)})
        receipt = read(grid)
        self.assertEqual(receipt["launch_grids"]["wide"], {"macro_tile": [32, 32], "workgroups": 12})
        self.assertEqual(receipt["workgroup_threads"], {"stock": 64, "wide": 256, "baseline-repeat": 64})
        with self.assertRaisesRegex(ValueError, "tile geometry"):
            read([])
        with self.assertRaisesRegex(ValueError, "tile geometry"):
            read([grid[0], "launch-grid\twide\t32\t16\t24", grid[2]])
        with self.assertRaisesRegex(ValueError, "wrong number of threads"):
            read(grid, [threads[0], "launch-threads\twide\t64", threads[2]])

    def test_single_image_receipt(self):
        rows = self.rows(("packed", "external"))[:-1]
        result = k1.read_receipt("\n".join(rows), 3, 5, cpu_only=True)
        self.assertEqual(result["verified_routes"], ["packed", "external"])


if __name__ == "__main__":
    unittest.main()
