# gfx950 BBS 32×32 operand layouts

K/K, M/K and M/N use the existing four-part Stream-K queue, LDS staging,
FP32 workspace fold and BF16 epilogue. Each has a named all-split and
mixed request. The names are `k0-32x32-sk5-split4-depth128-bbs-{kk,mk,mn}`
and `k0-32x32-sk5-mixed-split4-depth128-bbs-{kk,mk,mn}`.

The references are from writer commit
`507324fffa540b53e9e2d4da45ddce57742c5417`, under
`projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx950/gfx950/Origami`.
The filename is `gfx950_Cijk_<operand suffix>_BBS_BH_BiasSB_HAS_SAV_UserArgs.yaml`.

| Layout | Operand suffix | SolutionIndex | SolutionUID | Writer PGR | Writer LDS |
|---|---|---:|---|---:|---:|
| K/K | `Alik_Bljk` | 193 | `0uR2gHs4Zn47` | 4 | 84,480 B |
| M/K | `Ailk_Bljk` | 181 | `0uR2gHlX9nAI` | 4 | 84,480 B |
| M/N | `Ailk_Bjlk` | 162 | `0uR2gHimNkIp` | 3 | 67,584 B |

All references use 41 argument records in a 216-byte launch packet and
support FP32 and BF16 bias selectors 0 and 7. The named LLVM outputs
reproduce the records and use PGR2. YAML selection continues to reject
these three source rows.

Every candidate assembled and linked twice with byte-identical artifacts
in each device LTO mode. Both modes matched the pinned writer in CPU
replay. For each layout, the four active-C all-split inputs checked
75,177 D values and 300,708 valid FP32 partials. The two active-C mixed
inputs checked 11,305 D values and 6,552 valid compact partials. The
replays also covered workspace markers, padding, allocation guards,
queue state, BF16/FP32 bias, both signed beta zeros and invalid packets.
All 98 earlier named assembly outputs stayed byte-identical.

| LLVM resources, same across all three layouts | All-split | Mixed |
|---|---:|---:|
| LDS | 4,484 B | 4,484 B |
| SGPRs | 106 | 106 |
| VGPRs, LTO off / on | 88 / 92 | 80 / 84 |
| Scalar spills, LTO off / on | 0 / 0 | 10 / 10 |
| Vector spills and private bytes | 0 | 0 |

The physical benchmark recipe covers K/N. These three additional
layouts have CPU correctness and compiler resource results.
[Mixed K/N GPU benchmark](gfx950-stream-k-bbs-mixed-benchmark.md)
