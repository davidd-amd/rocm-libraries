# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the native K0 device build and the real host's split submissions."""

import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path


# Captured independently from the incumbent writer at e5f73a02845b4d3458fb4cf7c590de2e0357948c.
ASSEMBLY_SHA = "f0d63e7a6b907304faa84ecff085deaf67e92edc878c3925abd237865e3f294d"
PRIMARY_SHA = "565a264025bc663951f7a58a2a9030271c1188a78638e926f53e35b100544e8c"
HELPER_SHA = "71c573fa767d89c7c6003bc1daa47f272527dd4c0316292722867618b60d3982"
SHARD_SHA = "0c3f33a9b11f8235efe44113be3390afd21cf9ac397fece798d43b0c58cc2325"
STEM = "TensileLibrary_HH_SH_HA_Bias_SAV_Type_HS_HPA_Contraction_l_Alik_Bjlk_Cijk_Dijk_ID75a0_gfx950"


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def digest(path, expected):
    result = hashlib.sha256(path.read_bytes()).hexdigest()
    require(result == expected, f"{path.name} SHA-256: expected {expected}, got {result}")
    return result


def native_artifacts(build, log):
    cache = (build / "CMakeCache.txt").read_text()
    require(
        "TENSILELITE_ENABLE_NEW_CODEGEN:BOOL=ON" in cache.splitlines(),
        "the device build does not enable the native provider",
    )
    output = re.findall(r"^HIPBLASLT_TENSILE_LIBPATH:[^=]+=(.+)$", cache, re.MULTILINE)
    require(len(output) == 1, "expected one product device library output directory")
    target = Path(output[0])
    routes = re.findall(
        r"^\[codegen\] provider=(native|incumbent) name=([A-Za-z0-9_+=-]+)$",
        log.read_text(),
        re.MULTILINE,
    )
    providers = [name for mode, name in routes if mode == "native"]
    require(len(providers) == 1, "expected exactly one native K0 emission")
    name = providers[0]
    require(("incumbent", name) not in routes, "the incumbent writer also handled the native request")
    assemblies = list(target.glob(f"build_tmp/*/assembly/{name}.s"))
    require(len(assemblies) == 1, f"expected the emitted kernel assembly for {name}")

    library = target / "library" / "gfx950"
    shard = library / (STEM + ".dat")
    helper = library / "Kernels.so-000-gfx950.hsaco"
    hashes = {
        "assembly_sha256": digest(assemblies[0], ASSEMBLY_SHA),
        "primary_sha256": digest(library / (STEM + ".co"), PRIMARY_SHA),
        "helper_sha256": digest(helper, HELPER_SHA),
        "shard_sha256": digest(shard.with_suffix(".dat.zlib"), SHARD_SHA),
    }
    require(not shard.exists(), "an uncompressed shard would mask the verified compressed shard")
    return name, shard, helper, hashes


def read_capture(text):
    return [json.loads(line) for line in text.splitlines() if line]


def compare_invocations(expected, actual):
    require([r["split"] for r in actual] == [1, 2], "expected one run for each split")
    for got, want in zip(actual, expected, strict=True):
        split = got["split"]
        require(got["cpu_library_profile_queries"] == 0, f"split {split} queried a device profile")
        require(got["resolved_accumulation"] == 2, f"split {split} did not use MultipleBuffer")
        require(
            got["workspace_bytes"] == (0 if split == 1 else 32768),
            f"split {split} workspace size changed",
        )
        expected_sizes = [[172], [172, 128]][split - 1]
        sizes = [len(bytes.fromhex(inv["arguments_hex"])) for inv in got["invocations"]]
        require(sizes == expected_sizes, f"split {split} argument sizes: expected {expected_sizes}, got {sizes}")

        for position, (launch, wanted) in enumerate(
            zip(got["invocations"], want["invocations"], strict=True)
        ):
            for key, value in wanted.items():
                require(launch[key] == value, f"split {split} invocation {position + 1} changed {key}")
        require(got == want, f"split {split} metadata differs from the captured product invocation")


def helper_exports(readelf, helper, symbol):
    elf = subprocess.run(
        [readelf, "--file-header", "--dyn-syms", "--wide", helper],
        check=True,
        text=True,
        stdout=subprocess.PIPE,
    ).stdout
    require(re.search(r"^\s*Flags:.*\bgfx950\b", elf, re.MULTILINE), "helper is not gfx950")
    exports = {symbol: "FUNC", symbol + ".kd": "OBJECT"}
    for name, kind in exports.items():
        pattern = rf"^\s*\d+:\s+[a-f\d]+\s+\d+\s+{kind}\s+GLOBAL\s+PROTECTED\s+\d+\s+{re.escape(name)}$"
        require(re.search(pattern, elf, re.MULTILINE), f"helper lacks its protected {kind} export {name}")
    return exports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("fixture", "build", "log", "readelf", "expected", "report"):
        parser.add_argument(f"--{name}", required=True, type=Path)
    args = parser.parse_args()

    args.report.unlink(missing_ok=True)
    kernel_name, shard, helper, hashes = native_artifacts(args.build, args.log)
    expected = read_capture(args.expected.read_text())
    output = subprocess.run(
        [args.fixture, shard, "0"],
        check=True,
        text=True,
        stdout=subprocess.PIPE,
    ).stdout
    actual = read_capture(output)
    compare_invocations(expected, actual)
    conversion = actual[1]["invocations"][1]["symbol"]
    exports = helper_exports(args.readelf, helper, conversion)
    report = {
        "provider": "native",
        "staged_kernel_name": kernel_name,
        "device_build": str(args.build),
        "helper_exports": exports,
        "splits": actual,
        **hashes,
    }
    args.report.write_text(json.dumps(report, indent=2) + "\n")
    print("Split one: GEMM, 172 argument bytes, no workspace.")
    print("Split two: GEMM and conversion, 172 and 128 argument bytes, 32,768 workspace bytes.")
    print(f"The independent product records match. The original helper exports {conversion}.")


if __name__ == "__main__":
    main()
