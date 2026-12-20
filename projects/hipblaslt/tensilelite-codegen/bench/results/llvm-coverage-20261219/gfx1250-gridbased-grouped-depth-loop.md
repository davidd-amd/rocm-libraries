# Consume one DepthU panel with eight WMMA steps

The gfx1250 K/N HSS DepthU-loop option issued about 65% fewer wave instructions than paired A+B on the same 192-workgroup CPU replay. Both used the same 32-KiB LDS bank and the same Tensor DMA and WMMA operations. The pinned writer remains the device reference. GPU time is still open.

The paired A+B implementation loops over physical K32 steps. It checks eligibility per step and carries both operand fragments through the loop. The experimental loop operates on DepthU256. It reuses `emit_full_reduction_k_tile` for stagger order, the same Tensor publisher and wait, the existing A/B readers and the same WMMA accumulator update. Only the accumulator crosses the hot loop backedge. LLVM schedules the eight slices and generates its own LDS waits.

The selection proves all panels fit the full-tile, pitch, alignment and address limits before entering the DepthU loop. The existing paired path handles cases outside that condition, including its scalar fallbacks. The experiment adds a 91-line opt-in branch to the shared WMMA reduction and a focused replay probe. The option selects this loop only for the pinned grouped K/N HSS request.

| Packed replay arm | Wave instructions | `v_mov_b64` | LDS | VGPRs | SGPR spills |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pinned writer | 947,328 | 3,072 | 64 KiB | 141 | 0 |
| Paired A+B, LTO off | 2,904,960 | 380,928 | 32 KiB | 107 | 0 |
| DepthU loop, LTO off | 1,027,200 | 0 | 32 KiB | 110 | 12 |
| Paired A+B, LTO on | 2,946,048 | 380,928 | 32 KiB | 106 | 0 |
| DepthU loop, LTO on | 1,036,032 | 0 | 32 KiB | 109 | 26 |

External before/after counts are 2,904,960→1,027,200 off and 2,950,656→1,040,640 on. Each LLVM schedule issues 1,536 tensor transfers, 768 tensor waits, 6,144 wave barrier signals, 98,304 LDS reads and 24,576 WMMAs. LDS waits fall from 26,880 to 24,576. The new `.text` is 13,952 bytes versus 12,800 and 12,672 bytes. The linked code uses scalar-register spills into VGPR lanes on other paths. No spill instructions execute on the throughput fixture. Scratch bytes and VGPR spills stay at zero.

The packed mixed fixture reduces total wave instructions from 239,568 to 210,744 with LTO off and from 241,766 to 212,632 with LTO on. It executes the new lane spills, with 432 writes and 360 reads off and 792 writes and 576 reads on. The two fixtures distinguish the observed spill costs of the complete-panel route and the mixed route.

Both routes and both LTO modes match 196,608 exact CPU outputs, 4,528 padding slots and guarded allocation and argument records. Each run independently verifies 768 A footprints, 768 B footprints and the bounds and lane coordinates of all LDS reads. The mixed fixture tests scalar fallbacks and both routes with addresses above 4 GiB. All 29 native launch fields match and repeated assembly, object and HSACO bytes are identical.

Removing either the tensor wait or the publication barrier independently triggered LDS races in both LTO modes on the full throughput fixture. Removing publication also changed D. The typed option passed eight focused CTests across the existing and new modes and both LTO settings. Each mode reproduced its independent linked image, the YAML and named requests emitted the same assembly, and nine unrelated gfx1250 assemblies remained byte-identical in each build. [Product verification](/tmp/tl-gfx1250-depth-product.rtWts9/verify-product.log)

Use `TL_LLVM_GFX1250_K1_TENSOR_DMA=ab-depth-loop` at configure time. Add `tensor-ab-depth-loop` to the device matrix in both LTO modes to compare it with `tensor-ab-depth`. The same correctness checks run before packed and external timing. [Run the comparison](gfx1250-gridbased-grouped-device.md)
