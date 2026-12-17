# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Emit the rocKE split-K candidate's LLVM IR for the K0 comparison."""

import argparse

from rocke.core.lower_llvm import lower_kernel_to_llvm
from rocke.instances.common.gemm_universal import (
    DataSpec,
    TileSpec,
    TraitSpec,
    UniversalGemmSpec,
    build_universal_gemm,
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=("gfx942", "gfx950"), default="gfx950")
    parser.add_argument("--tile", type=int, choices=(64, 128), default=64)
    args = parser.parse_args()
    target, tile = args.target, args.tile
    if tile == 128 and target != "gfx950":
        parser.error("--tile 128 requires gfx950")
    name = f"r1_{target}_split2"
    if tile == 128:
        name += "_t128"
    spec = UniversalGemmSpec(
        name=name,
        tile=TileSpec(
            tile_m=tile, tile_n=tile, tile_k=32, warp_m=2, warp_n=2, warp_k=1,
            warp_tile_m=16, warp_tile_n=16, warp_tile_k=16,
        ),
        trait=TraitSpec(
            pipeline="mem", epilogue="default", pad_m=True, pad_n=True, pad_k=True, split_k=2,
        ),
        data=DataSpec(dtype_a="fp16", dtype_b="fp16", dtype_c="fp16", dtype_acc="fp32", layout="RCR"),
        wave_size=64,
    )
    kernel = build_universal_gemm(spec, arch=target)
    print(lower_kernel_to_llvm(kernel, arch=target, llvm_flavor="llvm22"), end="")


if __name__ == "__main__":
    main()
