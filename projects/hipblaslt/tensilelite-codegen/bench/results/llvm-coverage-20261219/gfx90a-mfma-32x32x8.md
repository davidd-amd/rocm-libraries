# gfx90a MFMA 32×32×8

Four named configurations share the gfx90a MFMA 32×32×8 builders. They cover 10 catalog rows across 64×128/DepthU64 and 128×128/DepthU32. Both LTO builds match each original's 26 launch-argument fields and the CPU GEMM results. The initial 256×128 trial fits in LDS and exposed missing scratch setup in the CPU replay fixture. GPU duration remains unmeasured.

## Catalog opportunity

The pinned gfx90a HSS, HHS and BBS audit includes 1,413 rows. MFMA 32×32×8 accounts for 500 and MFMA 16×16×16 accounts for 901. The other 12 rows use two other MFMA forms.

| Form | Explicitly grouped | Ordinary strided GSU 1 with no bias, activation, gradient or E |
| --- | ---: | ---: |
| 32×32×8 | 350 | 40 |
| 16×16×16 | 748 | 29 |

Those columns are eligibility counts. They include several tile shapes and grouped launch records. The new proof covers row 16 from each 110CU Equality HSS and HHS `Ailk_Bljk` catalog. Both are 64×128, DepthU 64, 256 threads, wave group `[2,2]`, wave tile `[1,2]`, prefetch 2 and GSU 1. The simpler 32×16, DepthU 64 MFMA16 row 23 has the same 136-byte packet and is a separate configuration candidate. The 350 grouped rows need their catalog launch record handled before they can dispatch through this generator.

## Verified shapes

| Tile | DepthU | Matrix fragments per wave | Catalog rows | CPU output cells per replay | LDS bytes | Scratch bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64×128 | 64 | 1×2 | 4 | 27,056 | 59,904 | 0 |
| 128×128 | 32 | 2×2 | 6 | 52,016 | 50,688 | 0 |

Each shape has an HSS and HHS request and keeps the [2,2] wave group. The app derives fragments per wave by dividing each tile dimension by 64. The packet builder selects the corresponding C/D pointer type. A catalog row enters this table when its writer HSACO and the typed LLVM request pass identical inputs and padding checks and have matching launch metadata. The catalog selector requires `--launch-abi standalone-v3-136` and selects the same named configurations.

Of the 40 plain ordinary rows, 22 use [2,2] wave groups. Eight 256×128/DepthU32 originals pass the CPU replay. LLVM's trial for that shape reaches 512 allocated vector registers with nonzero scratch and fails in the LTO-off bounds check on a two-byte load at address 32,768. A replay with the private scratch segment provisioned passes the same binaries. The shape remains gated until that setup is part of the standard replay fixture. Two 128×192/DepthU64 rows would need at least 81,920 bytes for two scalar LDS banks. The remaining two [2,2] rows use DepthU16 and a different A layout. The test rejects unverified named 256×128 and 128×192 requests.

## Select a pinned solution

Both original 110CU Equality catalogs for `Ailk_Bljk` admit indices 16
and 29 for 64×128 and 1, 2 and 18 for 128×128. The reader checks the
136-byte alpha/beta packet and the five verified source profiles. All
eight 256×128 HSS/HHS rows are rejected before emission.

In each device LTO mode, all ten YAML selections emit the same assembly,
object and linked HSACO bytes as the named requests. All 26 linked launch
fields match each pinned original writer. On a four-workgroup K=257
CPU replay, the original and both LTO builds agree with the scalar
reference using each row's actual WorkGroupMapping and StaggerU packet
fields. The replay covers 1,572,864 output cells across 30 launches and
checks D padding and memory bounds.

## Reuse

The app selects a square 32×32 MFMA fragment and supplies the same typed 136-byte alpha/beta layout used by the unscaled FP8 packet builder, with FP16 A/B and the corresponding C/D type. The existing route validates an ordinary strided launch. The same operand address, tail, LDS load and store, split planning and epilogue builders generate the kernel body.

The gfx90a native intrinsic consumes four FP16 K values per lane. Lane `lane % 32` identifies the row, and `(lane / 32) * 4` selects the first K value. The two sources keep the original writer's swapped order. Each lane holds 16 FP32 outputs per fragment. For output register index `i`, its column relative to the lane's first column is `i + (i & ~3)`. The shared epilogue uses that mapping for bounds, loads and stores, and LLVM selects the matrix instruction and assigns the registers.

## Proof

| Check | Result |
| --- | --- |
| Launch packet | v3, 136 bytes, 8-byte alignment, all 26 metadata rows match each writer output exactly. |
| Dispatch | Both outputs launch with wave64 and 256 threads per workgroup. The original descriptor preloads 11 dwords into its 13 user SGPRs. The LLVM entry uses its existing 10 dwords and 16 user SGPRs. rocJitsu dispatched the same packet through each code object's descriptor. |
| Arithmetic | Each variant matches 8,192 aligned output cells and 18,864 cells in a two-batch edge, K-tail and beta-active case. All 2,802 padding slots remain unchanged, with buffer bounds checking enabled. |
| Repeatability | Within each build, fresh generation produces identical assembly, objects and linked HSACOs. The two builds may emit different assembly. |
| Compatibility checks | Wrong target, C/D type and operand orientation are rejected before output. The focused CTest script checks the new opcode and ABI. All 102 existing configuration/build checks preserve the assembly bytes from commit `72309459b0c`, including both whole-tile Stream-K modes, the two-workgroup tree pair, both deeper gfx942 tiles and the wider FP8 variants. |
| Existing replay | Both LTO modes still pass the gfx950 static, persistent and tree-pair Stream-K replays and the gfx942 64×64 DepthU128 replay with buffer checks. |
| Resources | The LLVM 64×128 and 128×128 variants use 59,904 and 50,688 bytes of LDS, respectively, with zero scratch bytes. |

From a build with the pinned ROCm 7.2.4 LLVM 22 tools, emit `k0-TILE-mfma-32x32x8` for HSS or append `-hhs` for HHS. Use `TILE=64x128` or `TILE=128x128` with `generator-llvm-ordinary --emit-config CONFIG --target gfx90a --output kernel.s`. Assemble with `llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj kernel.s -o kernel.o` and link with `ld.lld -shared kernel.o -o kernel.hsaco`. Use `llvm-readobj --notes` to get each executable's symbol. With `TL_ROCJITSU_CHECK_BUFFERS=1`, invoke the raw runner using `PROFILE kernel.hsaco SYMBOL --gfx90a-mfma-32x32x8` for HSS or append `-hhs` to the replay mode. Pass the tile dimensions after the mode, for example `128 128`. Run with device LTO off and on. The original writer was pinned at `72b46468583fbf282b8b207e756133547aefc3ad`. The ROCm Libraries catalog snapshot was `e5f73a02845b4d3458fb4cf7c590de2e0357948c`.

[Initial verification records](gfx90a-mfma-32x32x8-verification.tsv) · [Family verification](gfx90a-mfma-32x32x8-family.tsv) · [Original catalog rows](gfx90a-mfma-32x32x8-catalog.tsv)

[YAML selection receipts](gfx90a-mfma32-yaml-selection.tsv) · [Mapping and stagger CPU replays](gfx90a-mfma32-yaml-replay.tsv)
