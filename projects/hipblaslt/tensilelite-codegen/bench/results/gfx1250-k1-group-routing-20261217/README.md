# gfx1250 K1 grouped workgroup lookup

**Bottom line.** Rounding matrix extents in 64-bit arithmetic reduced the number of wave instructions by 15% when K1 had to scan past many empty records. Both the packed and external launch routes matched CPU GEMM. This is an opt-in build and the numbers come from rocJitsu instruction counts. Physical GPU timing is pending.

| Fixture, PGR1 | Route | Existing instructions | Wider rounding | Change |
|---|---|---:|---:|---:|
| Three aligned problems | Packed | 5,800 | 5,728 | −1.2% |
| Nine skewed problems | Packed | 277,129 | 273,332 | −1.4% |
| 129 records, three nonempty | Packed | 18,177 | 15,424 | −15.1% |
| 129 records, three nonempty | External | 18,212 | 15,459 | −15.1% |

The builder zero-extends an unsigned extent to 64 bits, adds the tile size minus one, divides by the tile size, and narrows the resulting tile count. This gives LLVM a simpler calculation and keeps the addition valid for every 32-bit extent. The same builder serves both routes. The number of scalar loads and WMMA instructions stayed the same for each input.

An alternative 16-byte load of each packed header saved five scalar loads in the 129-record fixture but added 379 wave instructions in the PGR2 build. Stock LLVM already merged the three header fields into a single 12-byte load. The wider-load alternative is left out of the generator. The packed launch table can contain zeros for empty records, so its entries cannot directly drive a binary search. [Host table construction](https://github.com/davidd-amd/rocm-libraries/blob/31e09cc4f64/projects/hipblaslt/tensilelite/src/ContractionSolution.cpp#L3655-L3695)

## Verification

- CTest checks both arithmetic paths on the CPU. A two-record external launch with `M = UINT32_MAX` tests the last workgroup of the large record and the first workgroup of the next record.
- rocJitsu executes the linked gfx1250 code objects for PGR0, PGR1 and PGR2. The aligned, skewed and 129-record fixtures compare every output and padding slot to the CPU expectation for both launch routes.
- The linked kernel retains its 144-byte launch ABI. The product build reproduced the profiled assembly, object and linked code object byte for byte with ROCm 7.2.4 LLVM 22, backend O2 and device LTO disabled. The seven focused CTests passed with device LTO both enabled and disabled.

[Tile rounding counts](tile-rounding.tsv) · [16-byte header load counts](header-load.tsv)

To compare on a gfx1250 GPU, build the same generator twice with `TL_LLVM_GFX1250_K1_STAGING=wide-transpose` and set `TL_LLVM_K1_64BIT_TILE_ROUNDING` to `OFF` and `ON`. Run the [K1 correctness and timing commands](../../README.md) with the same prefetch setting, toolchain and fixture for both images. Use `--late-records` for the 129-record case. The runner verifies both grouped routes before recording any timings and rejects a receipt with a missing record or incorrect workgroup count.
