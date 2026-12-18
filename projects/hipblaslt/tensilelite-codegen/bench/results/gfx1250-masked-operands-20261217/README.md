# gfx1250 LLVM masked operand loads

LLVM masked loads for A are an opt-in candidate. In rocJitsu the K0
64×64 image ran 5% fewer wave instructions on the M-edge fixture. The
aligned case and the incomplete K-block case ran slightly more. The
masked B gather increased register use and instructions in the tested
cases, so B keeps the existing staging code.

| PGR1 candidate | Fixture | Control wave instructions | Masked A | Change |
| --- | --- | ---: | ---: | ---: |
| K0 64×64 | 256×256×224 aligned | 152,064 | 152,128 | +0.04% |
| K0 64×64 | 128×64×225 K tail | 45,584 | 45,840 | +0.56% |
| K0 64×64 | 129×64×224 M edge | 33,842 | 32,130 | −5.1% |
| K1 32×16 packed | Three aligned records | 8,652 | 8,169 | −5.6% |
| K1 32×16 packed | Nine skewed records | 231,806 | 227,146 | −2.0% |

These are model instruction counts with device LTO off, AMDGPU O2,
transposing LDS reads for K0 B and direct transposing global reads for
K1 B. The tools were AMD LLVM 22.0.0git (ROCm 7.2.4), host Clang
20.1.2 and rocJitsu e87e18890e8f. The [K0 package receipts](k0-packaged-profiles.tsv) cover all four
shapes and both prefetch distances. The [initial trials](rocjitsu-trials.tsv)
also cover masked B and both operands.

## What LLVM handles

The shared loader describes each eight-element A fragment as one
masked load. The mask requires a valid row and a K index below the
reduction length. Disabled elements produce zero. LLVM lowers the
intrinsic for gfx1250, including selecting memory operations and
inserting waits. The full-size aligned path continues to use the
existing aligned vector loads.

```cpp
auto* valid = ir.CreateAnd(splat(valid_row), ir.CreateICmpULT(indices, splat(limit_k)));
auto* address = ir.CreateGEP(half, base, ir.CreateAdd(row_offset, k));
return ir.CreateMaskedLoad(type, address, llvm::Align(2), valid,
                           llvm::Constant::getNullValue(type));
```

The K0 package assembled and reproduced all 16 images. Sixty-four
rocJitsu dispatches checked CPU GEMM, output padding and that routed
matrix accesses fit the uploaded allocations. The grouped variants
exercise the same A loader through packed and external arguments.

A follow-up combined masked A with transposing LDS B reads, PGR2,
AMDGPU O1 and device LTO on. The K0 comparison reproduced eight
images and passed 32 CPU model dispatches. All four K1 tile shapes
passed 24 dispatches across packed and external arguments. The
replays also checked uploaded buffer bounds.

## Independent A half-fragment loads

A second trial widened each eight-element half when that half was
aligned and within the K extent. All six images passed CPU GEMM.
The 64×64 K0 PGR1 K-tail fixture ran 48,192 wave instructions,
up from 45,584. The 32×16 packed K1 holdout ran 240,594,
up from 231,806, and occupied 89 VGPRs instead of 92.
The [trial results](independent-a-half-trials.tsv) record the
instruction and register trade-off for future device comparisons.

## Replay the two experimental patches

Use a separate worktree at commit `82b15c289be` to replay the exact
source used for these trials. Use `git apply --unidiff-zero` with
[masked-b-gather.patch](trials/masked-b-gather.patch) and add
`-DTL_EXPERIMENT_WMMA_MASKED_B` to the host C++ flags. Add
`-DTL_EXPERIMENT_WMMA_MASKED_A` to reproduce the run with both masked
operands. In a second worktree at the same commit, apply
[independent-a-halves.patch](trials/independent-a-halves.patch) and add
`-DTL_EXPERIMENT_GFX1250_A_HALVES` to the host C++ flags. Build both
generators with the same staging and device optimizer settings as
the control.

## Build a paired comparison

Use the [pinned tools](../../README.md) from the standalone generator
directory. This builds a normal and masked-A profile for each tile
and prefetch setting in the manifest.

```bash
python3 -B bench/gfx90a.py build --target gfx1250 \
  --llvm-bin "$llvm_bin" --llvm-config "$llvm_config" --compiler "$host_cxx" \
  --staging wide-lds-transpose --prefetch 1 --prefetch 2 --lto off \
  --include-gfx1250-wave-fragments --compare-masked-a --output "$run_dir/k0-masked-a"
```

For K1, build the stock generator and a second generator with
`-DTL_LLVM_GFX1250_MASKED_A=ON`, using the same staging and compiler options.
Build images with `bench/gfx90a-k1.py` and combine their receipts using
`bench/gfx1250-k1-profile.py` as shown in the
[grouped tile comparison](../gfx1250-k1-wmma-tiles-20261217/README.md).
