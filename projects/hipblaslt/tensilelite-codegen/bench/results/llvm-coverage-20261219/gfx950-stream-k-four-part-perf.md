# gfx950 Stream-K row 162 staging experiments

The four-part scalar LLVM baseline took about 5.6× the pinned writer's GPU time in the previous MI350X run. Both single-change experiments pass CPU correctness. The 128-bit staging path reduced issued VMEM reads by 81% on the aligned CPU replay. The scalar two-bank path reduced workgroup barriers by 33% while issuing slightly more instructions overall. Physical GPU timings for both experiments are pending. [MI350X baseline and GPU comparison commands](../k0-k1-gpu-shortlists-20261218/README.md#compare-four-part-128-bit-loads-and-two-bank-prefetch)

| Profile suffix | What changes | LDS bytes |
| --- | --- | ---: |
| No suffix | Scalar operand loads, one LDS bank, and a register queue two blocks ahead | 13,188 |
| `-wide128` | Loads eight FP16 elements at a time and publishes them to the same bank and layout. Full, aligned tiles use the wider path. K tails, output edges, and misalignment use scalar loads. | 13,188 |
| `-prefetch2` | Keeps scalar loads and the same lookahead distance. Issues the younger reads and publishes the next panel to the other bank before consuming the current panel. One LDS barrier synchronizes each continuing turn. | 29,572 |

All three configurations retain logical DepthU128 and stage 32 elements of K at a time. The unchanged four-part queue, ordered fold, and output epilogue use the same 216-byte launch packet. The original writer has its own larger staging panel and 128-bit loads. The wide experiment also changes the width of LDS writes when padding allows it, so the results measure operand staging as a whole.

## Matched instruction counts

An aligned 320×32×1280 workload launched eight 256-workitem groups. Each linked image passed workspace, D, guard, and queue checks with the same four-part packet and inputs. The counts are wave instruction issues in rocJitsu. Every image issued 1,600 MFMA instructions. [Full instruction counts and code object hashes](stream-k-four-part-perf.tsv)

| Image | Wave instructions, LTO off / on | VMEM reads | LDS issues | Barriers |
| --- | ---: | ---: | ---: | ---: |
| Pinned writer | 44,852 | 1,824 | 5,394 | 496 |
| Scalar LLVM baseline | 150,792 / 154,456 | 8,320 | 11,960 | 872 |
| 128-bit staging | 84,928 / 86,456 | 1,600 | 5,240 | 872 |
| Scalar two-bank prefetch | 157,168 / 158,608 | 8,320 | 11,960 | 584 |

The 128-bit variant increases VGPR metadata from 256 to 276 with LTO off and 272 with LTO on. The SGPR spill counts rise from 37 to 57 and from 38 to 55, respectively, with spills to VGPR lanes and zero scratch bytes. The scalar prefetch variant trades LDS capacity for fewer barriers. Measure both on hardware to quantify the effect of those resource changes.

## Correctness before timing

- In both LTO modes, each candidate matched the pinned writer and independent CPU reference for 300,708 valid FP32 workspace values and 75,177 D values across four cases. The active epilogue, null A/B and invalid-packet checks also passed.
- The wide-load trace executed vector loads on aligned interior tiles and scalar loads for K tails or misaligned A or B bases and strides. When interior and edge tiles shared a launch, only the interior tiles used wide loads.
- Both builds reproduced their own full assembly, relocatable object and linked image byte for byte. All 12 pre-existing Stream-K profiles retained their exact assembly bytes in both LTO modes.
- The four-arm HIP runner verifies edge and dense fixtures for all four images before timing. It rotates order with a four-round balance and checks the dense fixture again after timing.

Use `--gfx950-stream-k-split4-depth128-profile` with the CPU runner and the `instruction-mix` and `lds-banks` rocJitsu plugins to repeat the single aligned trace. Use `--gfx950-stream-k-split4-depth128` for the complete four-case workspace and final D replay. [Original writer and CPU replay setup](gfx950-stream-k-four-parts.md)
