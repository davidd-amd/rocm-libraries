# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("gpu_run", Path(__file__).with_name("gpu-run.py"))
gpu = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gpu)


class RunContractTest(unittest.TestCase):
    def test_k0_complete_screen_and_invalid_receipts(self):
        contract = gpu.read(gpu.CONTRACT)
        stage = contract["stages"]["screen"]
        screen = contract["k0"]["screen"]
        all_cases = screen + contract["k0"]["holdout"]
        device = dict(zip(("name", "target", "compute_units", "driver", "runtime"),
                          ("mock", "gfx90a", "104", "1", "1"), strict=True))
        images = ("stock", "candidate")
        arms = (*images, "baseline-repeat")
        rows = {case: {"device": device, "problem": dict(zip(
            ("name", "m", "n", "k", "batches", "stride_a", "stride_b", "beta",
             "a_base_offset_bytes", "b_base_offset_bytes", "workgroups"),
            (case, *("1",) * 10), strict=True))} for case in all_cases}
        proof = {"manifest_sha256": "pin", "failures": {}, "verified": rows}
        timings = {"manifest_sha256": "pin", "failures": {}, **stage,
                   "results": {case: rows[case] | {"timings": dict.fromkeys(arms)} for case in screen}}
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            def write(name, data):
                (out / name).write_text(json.dumps(data))
            write("verification.json", proof)
            write("results.json", timings)
            for case in screen:
                lines = ["\t".join(("device", *device.values())), "\t".join(("problem", *rows[case]["problem"].values())),
                         "verified\t3", "launches_per_sample\t16"]
                lines += [f"sample\t{index}\t{position}\t{arm}\t1\t2"
                          for index in range(stage["rounds"]) for position, arm in enumerate(arms)]
                (out / f"{case}.tsv").write_text("\n".join(lines))
            check = lambda: gpu.check_k0(out, "gfx90a", "pin", images, screen, all_cases, stage, False)
            check()
            for broken in (proof | {"manifest_sha256": "wrong"}, proof | {"verified": {}},
                           proof | {"verified": {**rows, screen[0]: rows[screen[0]] | {"device": device | {"target": "gfx950"}}}}):
                write("verification.json", broken)
                with self.assertRaises(ValueError):
                    check()
            write("verification.json", proof)
            raw = out / f"{screen[0]}.tsv"
            raw.write_text("\n".join(raw.read_text().splitlines()[:-1]))
            with self.assertRaises(ValueError):
                check()


if __name__ == "__main__":
    unittest.main()
