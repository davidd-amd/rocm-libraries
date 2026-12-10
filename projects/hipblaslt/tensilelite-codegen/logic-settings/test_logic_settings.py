# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

from dataclasses import replace
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

from logic_settings import (
    Capabilities,
    LogicData,
    Settings,
    ValidationError,
    launch_summary,
    read_logic,
    resolve_settings,
)

K0_CAPS = Capabilities("gfx950", (64,))
DEFAULTS = {"WorkGroup": (16, 16, 1), "WavefrontSize": -1, "GlobalSplitU": 1}


class LogicSettingsChecks(unittest.TestCase):
    def test_explicit_over_file_over_global(self):
        logic = LogicData(
            "gfx950",
            {"WorkGroup": (32, 8, 1)},
            {
                "WorkGroup": (8, 8, 1),
                "GlobalSplitU": 2,
            },
        )
        self.assertEqual(
            resolve_settings(logic, DEFAULTS, K0_CAPS), Settings((32, 8, 1), 64, 2)
        )
        self.assertEqual(logic.file_defaults["WorkGroup"], (8, 8, 1))
        self.assertEqual(DEFAULTS["WavefrontSize"], -1)

    def test_invalid_effective_field_does_not_fall_back(self):
        data = LogicData("gfx950", {}, {"GlobalSplitU": 2})
        for overrides, field in (
            ({"GlobalSplitU": True}, "GlobalSplitU"),
            ({"WavefrontSize": 32}, "WavefrontSize"),
            ({"WorkGroup": [5, 8, 1]}, "WorkGroup"),
        ):
            with self.subTest(field=field), self.assertRaisesRegex(
                ValidationError, field
            ):
                resolve_settings(replace(data, explicit=overrides), DEFAULTS, K0_CAPS)

    def test_pinned_k0_matches_product_loader_capture(self):
        oracle = json.loads(
            Path(__file__).with_name("k0-settings-oracle.json").read_text()
        )
        self.assertEqual(
            sha256(K0_PATH.read_bytes()).hexdigest(), oracle["source_sha256"]
        )
        with patch(
            "subprocess.Popen",
            side_effect=AssertionError("settings launched a process"),
        ):
            logic = read_logic(K0_PATH)
            self.assertEqual(logic.explicit["SolutionIndex"], oracle["solution_index"])
            self.assertEqual(logic.explicit["SolutionUID"], oracle["solution_uid"])
            resolved = resolve_settings(logic, oracle["global_defaults"], K0_CAPS)
            expected = oracle["resolved"]
            self.assertEqual(
                resolved,
                Settings(
                    tuple(expected["workgroup"]),
                    expected["wavefront_size"],
                    expected["global_split_u"],
                ),
            )
            self.assertEqual(
                launch_summary(resolved),
                {"threads": oracle["threads"], "waves": 4, "split": 1},
            )
        self.assertNotIn("tensilelite", sys.modules)
        self.assertNotIn("rocisa", sys.modules)


if __name__ == "__main__":
    K0_PATH = Path(sys.argv[1])
    unittest.main(argv=sys.argv[:1], verbosity=2)
