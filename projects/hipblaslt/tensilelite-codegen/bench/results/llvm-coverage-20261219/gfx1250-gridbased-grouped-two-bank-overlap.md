# Opt-in gfx1250 two-bank Tensor DMA

`TL_LLVM_GFX1250_K1_TENSOR_DMA=ab-depth-overlap` adds the verified two-bank schedule for the same grouped K/N HSS row as `ab-depth-loop`. It uses the same reduction, A/B readers, WMMA updates, fallback and output. Wave 0 issues the next pair into the other bank, all waves consume eight WMMA slices of the current bank, then a wave-uniform branch makes wave 0 wait before the workgroup publishes the new bank.

On the 192-workgroup CPU replay, the two-bank arm halves barrier signals and uses the same copies and producer waits. Its extra CPU-simulated instructions and LDS allocation are the tradeoff to measure on a device.

| Metric | Single bank | Two banks |
| --- | ---: | ---: |
| LDS allocation | 32 KiB | 64 KiB |
| Workgroup barrier signals | 6,144 | 3,072 |
| Tensor copies / waits | 1,536 / 768 | 1,536 / 768 |
| Packed wave instructions, LTO off | 1,027,200 | 1,078,464 |
| Packed wave instructions, LTO on | 1,036,032 | 1,100,352 |
| External wave instructions, LTO off | 1,027,200 | 1,078,464 |
| External wave instructions, LTO on | 1,040,640 | 1,104,960 |

The two-bank image uses 110/109 VGPRs with LTO off/on, 9/16 SGPR spills, zero private scratch and zero executed lane spills on this fixture. CPU replay issued 5.0–6.2% more wave instructions in this schedule. Device latency, throughput and occupancy remain open.

The registered CTests check the complete 29-field launch ABI, repeatable assembly and linked code objects, and packed/external numerical and range checks. On the full fixture, each build validates 196,608 FP32 results, 4,528 padding slots, 768 A and 768 B descriptor footprints and 576 overlapped pairs. Each pair spans eight producer WMMAs with exact alternating 32-KiB bank ranges, per-wave publication and producer-only waits. Both LTO modes check both routes for mixed and high addresses and fallback K tails. Mutating the deferred wait, barrier and bank reuse causes an LDS race, and the shifted source causes a non-race numerical or bounds failure. The typed binaries reproduce the independently verified finish-only code objects.

The existing device runner accepts `tensor-ab-depth-overlap` as a separate matrix label. Both 18-arm mock campaigns passed verification and published their timing receipts. A missing LTO mate, a mislabeled single-bank build and a wrong LTO build were rejected. The older `off`, `b-step`, `b-depth`, `ab-depth` and `ab-depth-loop` outputs matched byte for byte for both LTO modes. ·

[Correctness and timing commands](gfx1250-gridbased-grouped-device.md#compare-one-and-two-tensor-dma-banks)
