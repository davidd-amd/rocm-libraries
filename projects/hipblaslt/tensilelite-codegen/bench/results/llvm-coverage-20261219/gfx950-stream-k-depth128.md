# gfx950 Stream-K with DepthU128

The standalone LLVM generator can run the pinned HSS Origami writer's two- and three-way partial schedules with 13,188 bytes of LDS and zero scratch. It keeps the writer's 128-element scheduling blocks and stages the data in 32-element blocks through one LDS bank. The original uses 54,784 bytes of LDS and zero scratch. Both forms pass exact CPU replay. With compact LDS enabled, both use 12,292 bytes and retain zero scratch. The experiment leaves physical GPU correctness, forward progress and timing to device validation.

## Request and reuse

Select `k0-160x32-sk5-split2-depth128` or `k0-160x32-sk5-split3-depth128`. Each request uses gfx950, a 160×32 tile, 256 threads, 16×16×32 FP16 MFMA, FP32 accumulators and output, and PrefetchGlobalRead 2. The generation request carries logical `depth_u = 128` and `lds_staging = {32, 1}`. Queue dispatch still validates and apportions `ceil(K / 128)` scheduling blocks. The same reduction builder processes the assigned range in units of 32, clamping the final range to the true K. Both requests reuse the existing FP32 workspace, arrival counters and epilogue. Three partials combine in part order, including when the last arrival owns part 0 or 1.

The scope is an explicit standalone request. The catalog intake still rejects Stream-K and alternate packets. The pinned source is `gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml`, row 162 at ROCm Libraries `507324fffa540b53e9e2d4da45ddce57742c5417`. The YAML SHA-256 is `63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d`. The original assembly hash is `3563d52a78f592e2c82480ab889e6219a471439e0a487c2c429bac461011dfd3`. The linked image hash is `9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae`.

## Evidence

| Proof | Result |
|---|---|
| CPU numerical replay | Both LTO builds and the writer matched 159,087 D cells and 413,831 valid FP32 workspace values across 11 positive workloads. Checked padding, bounds and restored counters. |
| Scheduling and tails | Two parts accept K=129, 159, 161, 257 and 385. Three parts accept K=257, 320, 383, 385, 513 and 896. The cases cross the 32-element staging boundary and exercise unequal work, batched M/N edges and 9- and 11-workgroup queues. |
| Ordered accumulation | FP16 cancellation fixtures distinguish the original ordered FP32 sum from combining partials in a different order. Nonzero beta is checked with the sum so duplicate application changes D. |
| Active epilogue | Both part counts replayed scale, bias and ReLU, the same epilogue with alpha zero and null A/B, and a ReLU-disabled control against the native writer and both LLVM builds. Each workload covered 22,470 D values and 538 padded positions. |
| Rejected LLVM packets | Both part counts kept D, workspace and counters intact for the wrong count of work items, physical-stage count in the launch packet, uncovered queue, missing workspace and mixed tiles. K=128 has too few logical blocks for two parts. K=129 has too few for three. |
| Queue routing | Instrumented CPU replay confirmed each item and termination stayed in its expected XCD queue. Each tile received one arrival per part. All 33 fixture runs recorded zero routed scratch bytes. |
| Launch ABI | 41 argument names, offsets, sizes and encodings match the writer's 216-byte version-3 packet. Startup matches on wave64, workgroup IDs, 13 user SGPRs and 11 preloaded dwords. The writer reports 216 bytes in metadata and zero in the descriptor's argument-size dword. LLVM records 216 in both. |
| Per-build assembly | The same request reproduces its complete assembly and relocatable object. Each image assembles and links, contains five 16×16×32 MFMA operations and advertises 13,188 bytes of LDS and zero scratch. |
| Existing assembly | Compared with the `2dd69024d71` build, all 45 old requests checked with LTO off and all 42 checked with LTO on were byte-identical. Coverage includes all nine existing Stream-K profiles plus ordinary K0, grouped K1, the 16×16 control, BF16, FP8, alternate tiles and multiple targets. |

| Linked image | LTO off SHA-256 | LTO on SHA-256 |
|---|---|---|
| Two parts | `f330e12bc26fdd02076e63741d8f59004900c8b5093c0438b80c8c140edf91fa` | `748b607e5fc8900b32063dbf937e2896c5a961b42abdca3f7f92981863a5d396` |
| Three parts | `d92f384967fb623d7337fb46437d6e643751e2aa6937687a0aeec1cba07c97c8` | `5660812f1adcc12d86feae3a10f7c124abcb25dbb4c84f4be301ec7165fe3c26` |

The generator uses next-free VGPR 256 for both part counts and LTO modes. The writer uses 204. Direct 128-element staging consumed 118,276 bytes of LDS with two banks in the scratch experiment and 52,740 with one bank. Those candidates also spilled. The 32-element staging choice addresses both resource issues. A hardware run is required to measure occupancy and kernel throughput.

## Reproduce the standalone checks

Build the LLVM generator with the LDS pilot and run these CTests in the LTO off and on build directories. Set the gfx950 rocJitsu runner, simulator configuration and ROCm LLD CMake options to enable the linked replay test.

```sh
ctest --test-dir build-off -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' --output-on-failure
ctest --test-dir build-on -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' --output-on-failure

build-off/generator-llvm-ordinary --emit-config k0-160x32-sk5-split3-depth128 \
    --target gfx950 --output split3.s
```
