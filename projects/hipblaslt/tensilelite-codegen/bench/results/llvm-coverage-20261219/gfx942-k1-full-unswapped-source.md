# Sixteen gfx942 full-packet grouped rows reuse existing LLVM programs

Sixteen exact FreeSize source rows now select 16 existing LLVM grouped GEMM programs per LTO build. The C++ YAML intake checks the original row UID, precision, tile, DepthU, A and B read widths, LDS buffering, activation and store policy, then passes the same typed request used by the previously verified row. This change adds no kernel builders or public configuration names.

| Precision and layout | DepthU 32 source indices | DepthU 64 source indices |
| --- | --- | --- |
| HHS K/N | 9, 13, 21 | |
| HSS K/N | 9, 13 | |
| HHS K/K | 5, 9, 12, 18, 24 | 38 |
| HSS K/K | 5, 9, 12, 24 | 38 |

The four pinned catalogs use FP16 A/B, FP32 accumulation and either FP16 C/D for HHS or FP32 C/D for HSS. In K/N, B is contiguous along N. In K/K, both operands are contiguous along K. The source rows use `SourceSwap=false`, `StoreVectorWidth=4` and `StoreRemapVectorWidth=4` for HHS or `2` for HSS. Those settings control how the original writer stages operands and stores its results. The selected LLVM program retains its established layout and epilogue. [Source UIDs, previous selections and linked image hashes](gfx942-k1-full-unswapped-source-native.tsv)

All 16 pinned original code objects and both LTO builds agree on the 29-field, 144-byte v3 launch ABI with 256 threads per workgroup. The same CPU fixture checks 124-byte packed and 196-byte external argument records, mixed epilogues, batched odd strides, K around panel boundaries, partial tiles, a seven-workgroup prefix, D padding and shifted-A and missing-bias faults in the second record. Each route and build reproduces the original's fixture log and independently compares 1,095,960 D values and 896,872 padding slots bit for bit against the CPU scalar calculation. Every original and generated case passes with ordinary allocation bounds. GPU timing remains pending.

The four catalogs are pinned at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The original writer at `72b46468583fbf282b8b207e756133547aefc3ad` used rocisa `507324fffa540b53e9e2d4da45ddce57742c5417` and ROCm 7.2.4.

For each native or generated image, use its exported kernel symbol and the shape, precision, layout and depth listed in the receipt. This example replays the 64×48 HHS K/N row with depth 32 on both packed and external arguments.

```sh
TL_ROCJITSU_CHECK_BUFFERS=1 "$replay_runner" "$gfx942_profile" "$image" "$symbol" \
    --gfx942-k1-fragmented 64x48 hhs kn 32
```

Both LTO selector runs compare all 25,741 rows in the 42-file pinned census. The 16 aliases raise the accepted total from 573 to 589 against `f8e1c52451e`. All 260 prior selections in the four affected files keep their exact assembly. The new aliases reproduce the held assembly and linked code-object hashes, and 224 controls per LTO reject incompatible packets and changed source settings. The focused CTest cases pass in both builds. The separate 42-row compact patch also stacks cleanly on this source, with an expected combined count of 631. [Selector, image and test receipts](gfx942-k1-full-unswapped-source-checks.json)
