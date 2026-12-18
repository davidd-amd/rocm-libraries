# gfx950 K0 direct global-to-LDS transfer

**LLVM can stage both 16-byte operands directly into LDS for aligned
64×64 K0 tiles.** With prefetch 1 and transposing B reads, rocJitsu
counts 10% fewer wave instructions than the same-width register copy.
Both kernels match CPU GEMM and use the same number of VGPRs and LDS
bytes. Physical GPU timing is pending.

| 64×128×224 aligned, prefetch 1 | 16-byte register copy | 16-byte direct copy |
| --- | ---: | ---: |
| Wave instructions | 15,696 | 14,120 |
| MFMA instructions | 224 | 224 |
| LDS read and write instructions | 448 | 336 |
| VGPRs per thread | 120 | 120 |
| LDS per workgroup | 16,384 B | 16,384 B |

Both images use the same 64×64 MFMA32 tile, 256 work-items, compact
LDS, transposing B reads, LLVM O2 and device LTO off. The register
control emits a 16-byte global load into VGPRs and an LDS write.
The direct path uses the same address calculation and passes the
global source and the current wave's LDS destination to LLVM.

```cpp
ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_global_load_lds, {},
    {source, lds, ir.getInt32(elements_per_load * ordinary_element_bytes),
     ir.getInt32(0), ir.getInt32(0)});
```

LLVM emits `global_load_lds_dwordx4`. Each source lane supplies
16 bytes, so 64 consecutive lanes fill 1 KiB of LDS starting at
the wave's destination. Unaligned addresses and partial tiles
keep the bounds-checked operand loads. The direct option uses
one LDS bank at prefetch 0, two at prefetch 1 and three at
prefetch 2. The register control uses two banks. In the LLVM
output for prefetch 1 and 2, a full VMEM wait still appears
before the current bank's LDS reads. The profiles measure the
generated schedules with that wait.

| Direct copy with transposing B reads | Prefetch 0 | Prefetch 1 | Prefetch 2 |
| --- | ---: | ---: | ---: |
| Wave instructions | 14,616 | 14,120 | 14,616 |
| VGPRs per thread | 100 | 120 | 120 |
| LDS per workgroup | 8,192 B | 16,384 B | 24,576 B |

## Checks

- The [216 rocJitsu dispatches](rocjitsu-profiles.tsv) check CPU GEMM
  and output padding for 54 linked images. The matrix includes
  three prefetch depths, two LTO modes, register and direct copies,
  and both B read methods. Thirty earlier configuration outputs
  reproduce their assembly, object and code object byte for byte.
- The 24 compact transfer images pass ten extended cases each,
  including batched and pointer-array inputs, and the static wait
  checker reports zero diagnostics. A wrong second-batch address
  fails the CPU GEMM comparison for each image.
- The independent linked-IR test checks both split-K workspace
  schedules at prefetch 0 and 2. The aligned workgroup also proves
  that LLVM's direct copy operation executes for every K block.
  The assembled resources match the expected one-, two- and
  three-bank allocations and the original 176-byte launch layout.

[Build the transfer matrix](../../README.md#compare-gfx950-k0-direct-lds-copies) ·
[LLVM gfx950 direct LDS lowering](https://github.com/llvm/llvm-project/pull/116680)
