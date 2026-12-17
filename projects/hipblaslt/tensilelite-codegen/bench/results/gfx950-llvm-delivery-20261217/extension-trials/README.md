# Extension trials on the whole-function LLVM generator

Each trial changes one existing production file. The patches are independent experiments based on `9a7fed282c3286296a08ebd6b53804b6fdb33de2`. The shipped generator uses the original settings and policies.

| Trial | Changed source | Verification |
| --- | --- | --- |
| [S1 · DReLU](S1.patch) | One shared output builder, 9 added lines | K0 and grouped K1 match the scalar DReLU oracle. ReLU still passes. Both complete requests assemble. |
| [S2 · BF16 bias](S2.patch) | One shared output builder, 3 modified and 9 added lines | K0 and grouped K1 apply BF16 bias correctly, preserve the existing FP16 test results and assemble. The trial covers bias conversion. |
| [S3 · Geometry](S3.patch) | One app configuration, 1 modified line | The 16×16 result equals the LLVM control in assembly and object after normalizing the symbol and two comment padding fields. K1 and the named control keep their existing bytes. The earlier mixed generator also passed exact parity with the independently saved original 16×16 file. |
| [S4 · Grouped record](S4.patch) | One app record declaration, 2 modified and 1 added line | Grouped K1 reads alpha at byte 84 of a 208-byte external record, passes the packed and external numerical cases, and assembles. K0 preserves every byte. |
| [S5 · LDS capacity](S5.patch) | One LLVM ABI adapter, 18 added lines | Compile-time checks distinguish gfx1100 and gfx942 capacity for an example allocation. gfx950 K0 and K1 pass replay and keep their bytes. Device-LTO-off K0 also keeps its bytes and assembles on gfx1100 and gfx942. |

The approved DReLU cap is two existing production files for the full generator, while the partial cap remains one. The initial full trial used two sources. This rerun passes both thresholds by using one source. Each changed test observes at most three directly imported project modules. The separate geometry, record and combined K1 measurements describe different changes. The historical production median is context for those trials.

## Replay

From a scratch checkout of the baseline, apply one patch at the repository root with `git apply --directory=projects/hipblaslt/tensilelite-codegen <trial>.patch`. Build the standalone profile in the [delivery report](../README.md). Use the existing CTest K0 and K1 linked replays, and assemble the generated requests with the pinned ROCm `llvm-mc`.

For S3 use `TL_ENABLE_LLVM_K0_WIDE_STAGING=OFF` on both sides. Emit the three requests before and after the app edit. The two unchanged requests compare byte for byte. Compare the edited K0 against the named 16×16 control under the same symbol after normalizing the padding before the comments on the global declaration and entry label. Then assemble the two versions under the same name and compare the objects. For the two additional S5 architectures also set `TL_ENABLE_LLVM_LTO=OFF`.

[Geometry replay](S3-current-replay.txt) · [Original geometry reference](S3-original-reference-replay.json) · [Cross-target S5 replay](S5-architecture.log)
