# gfx950 Stream-K whole tiles

The standalone LLVM generator builds both whole-tile Stream-K=5 modes from the same traversal, staging, reduction, and output builders. Device LTO on and off each passed nine numerical cases and four rejected-packet cases in rocJitsu. Both modes preserve the original 216-byte argument packet. Catalog selection remains explicit through the named generator profiles.

## What the modes do

| Profile | Work assigned to each workgroup | Correctness cases per LTO setting |
| --- | --- | --- |
| `k0-160x32-sk5-static` | One complete output tile | Four launches and 25,793 output cells |
| `k0-160x32-sk5-persistent` | Complete tiles at indices `workgroup_id + i * grid_size` | Five launches and 68,358 output cells |

Both use solution 31's FP16 inputs, FP32 C/D and accumulation, 160×32 tile, DepthU 32, MFMA32, PrefetchGlobalRead 2, and 256 threads. The persistent entry checks that the grid is smaller than the tile count. It requires zero in the partial scheduling fields and bit 29 set for uniform summation order. A non-null flag address selects the tree route. The workgroup barrier at the end of each tile protects the LDS buffers before the next tile starts.

## Evidence

- `llvm-k0-gfx950-stream-k` checks all 41 linked writer argument records, the launch descriptor, byte-for-byte assembly and relocatable ELF repeatability, and one five-fragment MFMA32 tile body. It checks that the YAML reader rejects Stream-K=5 and that a named profile rejects BF16 input settings.
- `llvm-k0-gfx950-stream-k-rocjitsu` runs both linked code objects with the shared GEMM replay executable. The cases cover repeated tiles, grids that leave a remainder, batched strides, M/N/K tails, and beta-active K=0. Dynamic mode, nonzero partial fields, a clear uniform-order bit, and a null flag pointer each leave D untouched.
- A before-and-after check with matching wide-staging build flags preserved the assembly for nine existing profiles and both earlier Stream-K profiles in each LTO setting. The existing profiles include ordinary K0 and K1, the 16×16 control, the 160×32 ordinary tile, gfx942 preshuffled A, and all four scaled and unscaled FP8 profiles. The rebuilt shared runner also reproduced the gfx942 FP8 numerical checks and scale-order witnesses in both builds.
- The original reference came from the pinned gfx950 HSS Origami catalog at `507324fffa5`. Catalog SHA-256 `63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d`. Linked reference SHA-256 `09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d`.

The original writer passed all seven nonzero-K comparison launches across the two modes. Its K=0 replays attempted reads beyond the A data uploaded by the same runner. LLVM passed the K=0 cases against the scalar reference. The production host's K=0 selection and allocation contract remains open.

The work used Clang 20.1.2 and the ROCm 7.2.4 LLVM SDK and assembler. Physical GPU time and occupancy remain unmeasured. Partial reduction, dynamic work queues, and automatic Stream-K catalog selection require separate implementation and verification.
