# 64-bit LDS stores for two MI210 grouped kernels

The LLVM write64 option issues 18,432 LDS writes per aligned launch, down from 73,728. The single-bank 128×16 and 16×128 HHS variants now match the native writer's LDS write count. Native and LLVM images pass the same output checks. GPU timing is pending.

| Tile | Device LTO | Simulated wave instructions, scalar → write64 | VGPR, scalar → write64 | SGPR, scalar → write64 | LDS bytes |
| --- | --- | ---: | ---: | ---: | ---: |
| 128×16 | Off | 2,631,168 → 2,155,008 | 224 → 128 | 100 → 83 | 19,968 |
| 128×16 | On | 2,840,064 → 2,204,160 | 220 → 124 | 100 → 83 | 19,968 |
| 16×128 | Off | 2,770,432 → 2,527,744 | 224 → 136 | 60 → 63 | 22,656 |
| 16×128 | On | 2,929,152 → 2,534,912 | 224 → 140 | 56 → 63 | 22,656 |

The instruction trace uses the external launch route with eight aligned K128 records and 256 workgroups. Global load, LDS read, MFMA and barrier wave counts match scalar LLVM for each shape. The native trace still issues fewer global loads and LDS reads and reports 49 VGPRs. All LLVM variants have zero private scratch bytes. The [wave counts](gfx90a-k1-write64-wave-issues.tsv) include all measured instruction categories.

## How the shared staging loop changes

Pinned native rows 123 and 170 use `ds_write_b64` after all waves release the single LDS bank, then use partial `vmcnt(8)` waits between the stores and younger global reads. The previous LLVM loop issues `ds_write_b16` for each half. Both LLVM candidates use the existing full-wait refill schedule, with five static `vmcnt(0)` sites and two workgroup barriers in each assembly.

The new mode groups four contiguous LDS values in each lane and passes them to the existing vector-capable `publish_lds`. A groups four K positions. B groups four LDS columns and reads them using the existing K-contiguous global strides. The halfword reads have individual bounds predicates, including for odd strides, M/N edges and K tails. The 128-byte padding intervals, 8/32-byte padding, aligned bank and aligned A/B boundary keep each 8-byte store inside a single padded group.

The C++ change reuses `load_operand`, `staging_first_elements`, `publish_lds`, the one-bank address helper, and the existing PGR2 loop and barriers. Two typed compact HHS requests use the shared implementation and preserve the one-bank launch ABI and LDS padding. The native rows still select the existing two-bank profiles.

## Verification and opt-in

Both device-LTO builds reproduced assembly, assembler object and linked image bytes. All four images preserve the original's 104-byte v3 kernarg, 22 argument records, wave width, workgroup limit and 88/196-byte packed/external strides. Bounds-checked CPU replay covered the same asymmetric edge, tail and batched inputs and 524,288 aligned outputs per route. The seven-workgroup prefix and shifted-A controls also matched the native replay.

The ISA control-flow check verified both barriers and the LDS read/write handoffs on all reachable paths. Removing the publication wait or the reader release barrier made the checker reject the mutated program. The change preserved 16 scalar single-bank assemblies, 16 two-bank assemblies and 36 earlier named controls across both modes.

```bash
generator-llvm-ordinary \
  --emit-config k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-write64 \
  --target gfx90a --output k1-write64.s
```

Use `16x128` in the option for row 170. Use `WRITE64=1` to compare the original kernel, two-bank LLVM, scalar single-bank LLVM and 64-bit-store single-bank LLVM. [Correctness and timing commands](gfx90a-k1-single-bank-lds-device.md)

## Code size

The generator patch adds 51 C++ lines and removes 11 across five files. Eleven added lines define and register the two typed app requests. The library adds 40 lines across configuration, admission and shared staging. The optional four-arm benchmark adds 13 C++ lines and reuses the existing four-arm schedule, grouped fixtures and verification engine unchanged.
