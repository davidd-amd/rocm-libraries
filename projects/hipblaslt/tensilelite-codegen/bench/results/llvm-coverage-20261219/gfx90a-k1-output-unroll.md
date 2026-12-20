# MI210 grouped GEMM with a four-element output loop

LLVM's full unroll reduced aligned K256 wave instruction issues by **11–16% versus offset32** in CPU replay. The linked text grew by 256–320 bytes. Both builds use the same number of scalar and vector registers and the same LDS and scratch allocations as offset32. MI210 timing is pending.

## How LLVM removes dynamic accumulator extraction

Each wave owns two MFMA16 accumulator fragments. `emit_launch_output` already emits one C++ call to the shared output builder for each fragment. Inside each generated fragment the counted loop gives LLVM a runtime index into four FP32 accumulator values. The original loop ends when either the index reaches four or the next column reaches N.

Adding `llvm.loop.unroll.full` to that original backedge produced the same assembly for all four shape/LTO combinations. LLVM reported that it could not perform the requested transformation. The opt-in uses a latch that trips exactly four times. It checks the column before each C or D access. Row bounds, the beta check and the shared FP16 arithmetic still come from `emit_output`.

```llvm
; Counted fragment
%value = extractelement <4 x float> %fragment, i32 %output.element

; Representative optimized extraction after moving the bounds exit
%1752 = extractelement <8 x float> %staging.paired.accumulator, i64 0
%1768 = extractelement <8 x float> %staging.paired.accumulator, i64 1
```

LLVM emits eight guarded FP16 store sites for the two fragments, up from two looped sites. CPU replay shows 36,864–40,960 fewer carry-producing vector instructions and 32,768–34,816 fewer `s_cselect_b64` executions per K256 launch. The global memory, LDS, and MFMA issue counts agree between both arms. Output still issues C loads when beta is active and D stores for in-range elements.

## CPU replay and code resources

Each timed-workload replay uses eight K256 records, 256 workgroups, alpha 0.25 and beta 0.5. Each route checks 524,288 output cells. The [instruction table](gfx90a-k1-output-unroll-wave-issues.tsv) includes the pinned source writer for comparison. These are simulated wave instruction counts.

| Tile | Device LTO | Offset32 packed / external | Unrolled packed / external | Issue reduction | Additional text |
| --- | --- | ---: | ---: | ---: | ---: |
| 128×16 | Off | 1,596,928 / 1,603,072 | 1,410,560 / 1,416,704 | 11.7% / 11.6% | 320 B |
| 128×16 | On | 1,712,640 / 1,716,736 | 1,445,376 / 1,449,472 | 15.6% / 15.6% | 256 B |
| 16×128 | Off | 1,582,592 / 1,588,736 | 1,401,344 / 1,407,488 | 11.5% / 11.4% | 256 B |
| 16×128 | On | 1,692,160 / 1,696,256 | 1,431,040 / 1,435,136 | 15.4% / 15.4% | 320 B |

All 132 image/fixture checks compared both packed and external launches with the pinned native kernels. They include row and column edges, odd strides, active beta, partial reductions in the final K panel and a prefix launch that must leave its unlaunched record unchanged. An edge-column fixture with beta zero passes a null C pointer and checks each native, offset32 and unrolled image on both packet routes. The separate address-form replay covered 60 image/fixture/route combinations. Both LTO builds preserved the 64-bit operand fallback and passed four barrier-deletion faults per image.

The typed names end in `-paired-read128-offset32-unroll` for the two compact HHS kernels. The named offset32 and all earlier manifests pin their existing bytes. [Run the four-arm MI210 comparison](gfx90a-k1-single-bank-lds-device.md#compare-a-four-element-output-loop) to measure whether the lower instruction count improves device time.
