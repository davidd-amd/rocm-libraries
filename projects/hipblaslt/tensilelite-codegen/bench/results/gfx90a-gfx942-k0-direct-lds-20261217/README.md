# gfx90a and gfx942 reuse the LLVM direct LDS builder

**Bottom line.** Both targets can use the same A/B-to-LDS builder with a 4-byte transfer. The gfx90a and gfx942 backends select different instruction forms from the same LLVM intrinsic. On aligned 1024³ at PGR0, direct LDS copy removed 266,240 explicit LDS instructions from each modeled dispatch. With PGR2, it still removed those LDS instructions but increased total wave instructions. These are rocJitsu instruction counts. GPU timing is pending.

| Aligned 1024³, O2, LTO off | PGR | Through registers | Direct LDS | Change |
|---|---:|---:|---:|---:|
| gfx90a | 0 | 15,511,552 | 14,487,552 | −6.6% |
| gfx90a | 1 | 16,314,368 | 16,195,584 | −0.7% |
| gfx90a | 2 | 16,482,304 | 16,842,752 | +2.2% |
| gfx942 | 0 | 14,032,896 | 13,402,112 | −4.5% |
| gfx942 | 1 | 14,831,616 | 14,716,928 | −0.8% |
| gfx942 | 2 | 14,991,360 | 15,765,504 | +5.2% |

The columns count executed wave instructions. All rows use the same input, MFMA count and launch layout. The direct path allocates one 4 KiB LDS bank for the current tile and one more for each prefetched tile. The register path uses two banks. The existing scalar fallback handles short K tails, partial tiles and addresses that fail the 4-byte alignment check.

The CPU assembly checks generate each alternative twice, validate the linked layout and check that the direct opcode matches the target. The source uses the same LLVM `amdgcn.global.load.lds` intrinsic as gfx950. gfx90a emits `global_load_dword … lds`, while gfx942 emits `global_load_lds_dword`.

The matrix contains 36 linked images across both targets, both device LTO settings and all three prefetch depths. The linked images were loaded through HIP in rocJitsu and checked against the CPU output and D padding. The final generator reproduced all 24 optional images byte for byte.

[Profile counts](model-counts.tsv)

## Hardware comparison

Run the same manifest through CPU GEMM and hipBLASLt verification on the selected device before recording times. The build includes the existing wide-staging control and both 32-bit alternatives. [Correctness and timing commands](../../README.md)

```sh
python3 -B bench/gfx90a.py build --target gfx90a --staging wide --matrix \
  --lds-copy register32 --lds-copy direct32 --output "$run_dir/gfx90a-lds32"
```
