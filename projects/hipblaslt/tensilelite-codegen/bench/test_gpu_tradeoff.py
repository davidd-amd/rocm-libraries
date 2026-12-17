# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("gpu_tradeoff", Path(__file__).with_name("gpu-tradeoff.py"))
report = importlib.util.module_from_spec(spec)
spec.loader.exec_module(report)


class TradeoffTest(unittest.TestCase):
    def test_different_generation_image_is_rejected(self):
        gpu = {"target": "gfx90a", "profiles": {"stock": {"sha256": "one"}}}
        cpu = {"target": "gfx90a", "profiles": {"stock": {"sha256": "two"}}}
        with self.assertRaisesRegex(ValueError, "image hashes differ"):
            report.attach_generation(gpu, cpu)

    def test_confirmed_and_unconfirmed_decisions(self):
        fast = {"baseline": [10.0] * 5, "repeat": [10.1] * 5, "variant": [9.0] * 5}
        slow = fast | {"variant": [10.2] * 5}
        inconclusive = fast | {"variant": [9.95, 10, 10, 10, 10]}
        def decide(confirm, cost=2, enough=True):
            return report.tradeoff(fast, confirm, "baseline", "repeat", "variant", 1, cost, enough)
        self.assertEqual(decide(fast)["first_strictly_faster_use_count"], 1001)
        self.assertEqual(decide(fast, 1)["decision"], "runtime-win-without-extra-generation-cost")
        self.assertEqual(decide(fast, 2, False)["decision"], "runtime-win-generation-cost-provisional")
        self.assertEqual(decide(slow)["decision"], "inconclusive-runtime-effect")
        self.assertEqual(report.tradeoff(slow, slow, "baseline", "repeat", "variant", 1, 2, True)["decision"],
                         "confirmed-runtime-loss")
        self.assertEqual(decide(inconclusive)["decision"], "inconclusive-runtime-effect")


if __name__ == "__main__":
    unittest.main()
