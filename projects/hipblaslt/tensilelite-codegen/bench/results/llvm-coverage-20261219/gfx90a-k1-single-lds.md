# A single LDS bank for two MI210 grouped kernels

The existing LLVM reduction loop can reuse one shared-memory bank for the DepthU64 128×16 and 16×128 grouped configurations. The change removes 32,768 bytes of LDS per workgroup while preserving DepthU64, global prefetch 2, both grouped launch routes and the existing default assembly. It is an opt-in for GPU comparison.

| Macro tile | Original writer LDS | Current LLVM LDS | LLVM one-bank LDS | Reduction vs current |
| --- | ---: | ---: | ---: | ---: |
| 128×16 | 23,040 B | 52,736 B | 19,968 B | 62.1% |
| 16×128 | 23,040 B | 55,424 B | 22,656 B | 59.1% |

## Why the current allocations are larger

For K1 each operand panel has `DepthU × tile extent × 2` raw bytes. The shared layout adds 8 bytes per 128 bytes of A and 32 bytes per 128 bytes of B. The padded A/B panels total 19,968 bytes for 128×16 and 22,656 for 16×128. The two-bank policy aligns the bank stride to a power of two, adding 32,768 bytes to either allocation. The pinned writer rows use one full DepthU64 bank with symmetric 16-half padding, so both orientations use 11,520 half elements or 23,040 bytes.

The application exposes this choice through named configurations. The existing `kernel::lds_staging_geometry{64, 1}` selects one physical panel without changing the number or mapping of MFMA16 steps in the logical block. Borrowing a DepthU32 physical panel would require changing the ordinary grouped split plan, which expects its depth to match the staging depth. The Stream-K path already translates its own begin/end block counters for a different physical depth.

## Waits and assembly

The ordinary PGR2 loop fetches younger operand blocks into registers. It finishes LDS reads from the current panel, waits and rendezvouses all waves before overwriting that panel, then waits for publication and rendezvouses before the next block reads. A control-flow check of all 16 assemblies proves these LDS ordering conditions on every reachable branch, including drain and partial-MFMA paths. The 16×128 HHS compact LTO-on specimen shows the last MFMA operand wait and release near lines 2934–2947, `vmcnt(0)` before refill stores near line 2954 and the next header's `lgkmcnt(0)` and `s_barrier` at lines 2226–2227.

The original row-170 assembly labels its single-bank handoff `1 LDS buffer: read-sync-write` and interleaves `vmcnt(8)`, 64-bit LDS stores and future global reads. The LLVM single-bank candidate uses `vmcnt(0)` before its scalar LDS publication. The LDS adjustment leaves that throughput question open. The original's distinct instruction widths and partial waits are candidates for later measured experiments.

The wait checker also detects two deliberate mutations. Removing the publication wait leaves an LDS write outstanding at the barrier. Removing the release barrier permits a write after a previous read without a workgroup rendezvous.

The one-bank kernels allocate zero private scratch bytes. The AMDGPU metadata reports 220–224 VGPRs for 128×16 instead of 232. It reports 216–228 for 16×128 instead of 240–264. The pinned writer reports 49 on both shapes. That resource difference, scheduling and runtime remain GPU measurement questions.

## Scope and proof

Eight exact pinned rows cover 128×16 row 123 and 16×128 row 170, each in HHS and HSS and in compact and full catalogs. All 16 AMDGPU images (LTO off/on) assembled and linked for gfx90a and regenerated identical bytes. Each matches every original argument record, code object v3 launch header, 64-lane wave and workgroup limit. Both the 104-byte compact and 144-byte full kernels produced the same normal-allocation CPU output, padding, prefix dispatch and fault logs as their pinned original under both packed and external grouped routes. [Pinned images and replay hashes](gfx90a-k1-single-lds-proof.tsv) · [Instruction mix](gfx90a-k1-single-lds-instructions.tsv)

The composed generator reproduced 1,016 frozen catalog assembly hashes (80 gfx90a and 428 gfx942 rows in both LTO modes), 36 other named assembly hashes and the linked ABI of every 128×32 alias in both modes. Its public CLI reproduced all 16 one-bank assemblies used for CPU replay. It rejected off-target requests. The compact configurations rejected prefetch 0 and 1. A separate compile probe of a 32-deep physical panel with a DepthU64 launch failed at the split-depth check for both shapes and both LTO modes.

The application appends `-lds1` to the corresponding qualified DepthU64 name. No native catalog selection maps to a one-bank profile.

```bash
generator-llvm-ordinary --emit-config k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1 \
  --target gfx90a --output k1-one-lds.s
```
