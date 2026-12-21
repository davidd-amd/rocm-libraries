# Sixteen gfx942 M/N grouped rectangular source aliases

The 32×16 and 64×16 HHS/HSS rows at DepthU32 and DepthU64 select eight existing LLVM programs. The same typed M/N selector used for 16×16 checks each source UID, macro tile, precision, depth, input read widths, source swap, store policy and LDS buffering. No reduction or output builder changes are needed. The catalog sample increases from 543 to 559 admitted rows out of 25,741.

| Tile | DepthU32 source indices per precision | DepthU64 source indices per precision | LLVM LDS at DepthU32 / DepthU64 |
| --- | --- | --- | --- |
| 32×16 | 85, 86 | 263, 264 | 7,552 / 15,104 bytes |
| 64×16 | 87, 88 | 265, 266 | 13,824 / 27,648 bytes |

The native references use the existing 32-byte operand padding at each end. Both LLVM LTO variants pass with ordinary allocations. Each route matches 15,635 D and 43,861 padding cells at 32×16, or 27,779 D and 42,597 padding cells at 64×16. The original and LLVM images agree on the 144-byte v3 packet, all 29 fields, wave geometry and 11 preloaded words. Both launch routes retain the active epilogue and guard checks. [UIDs and replay receipts](gfx942-k1-am-bn-rectangular-native.tsv)

The admitted images have zero spills and zero private memory in both LTO builds. The eight nearby DepthU128 candidates remain outside this admission. Physical GPU timing is pending.
