# Vector workspace accesses for gfx950 HHS row 165

The opt-in kernel emits 128-bit FP32 workspace loads and stores for
[HHS row 165](gfx950-stream-k-hhs-row165.md). It uses the existing packed
layout, launch packet, queue and ordered FP32 fold. CPU correctness passed.
GPU timing remains open. The wide accesses add lane exchanges and waits
that belong in the comparison.

Each four-value workspace slot belongs to four neighboring lanes. For a
store, the first lane gathers the other three values with
`llvm.amdgcn.ds.bpermute` and writes one vector. For a reload, only that
lane reads the vector. It then shares the components so each lane takes
its own FP32 value at the same position in the ordered fold. A simpler
vector load with a lane-dependent element extract lowered to scalar
`global_load_dword` in the pinned LLVM. The explicit lane exchange keeps
all four components live.

## Emitted instructions

Counts are static instructions in the full gfx950 assembly. Runtime
instruction counts and memory transactions depend on the active lanes.

| Instruction or resource | LTO off, scalar → vector | LTO on, scalar → vector |
| --- | ---: | ---: |
| 128-bit global loads | 0 → 64 | 0 → 64 |
| 128-bit global stores | 0 → 16 | 0 → 16 |
| 32-bit global loads | 72 → 8 | 72 → 8 |
| 32-bit global stores | 16 → 0 | 16 → 0 |
| `ds_bpermute_b32` | 0 → 304 | 0 → 304 |
| `s_waitcnt` | 37 → 217 | 38 → 219 |
| Workgroup barriers | 8 → 8 | 8 → 8 |
| VGPRs | 204 → 208 | 220 → 200 |

LLVM emits `global_store_dwordx4` before the existing release sequence
and the arrival atomic. It emits `global_load_dwordx4` after acquire,
followed by `s_waitcnt vmcnt(0)` before sharing the loaded components.
Both builds retain two cache writebacks, two invalidations and two
wrapping atomics. Both use 11,012 LDS bytes and zero scratch.

## Correctness

Each LTO image matches all 41 native fields in the 216-byte launch
packet and exactly repeats its assembly, object and linked bytes. Five
bounds-checked CPU cases match the pinned writer's 88,687 FP16 outputs
and 354,748 valid FP32 partials, with the queue flags and guards intact.
The tests cover rounded FP16 C/D, both bias types, nonzero beta and
scale, ReLU, zero alpha with null operands, and seven malformed packet
rejections. All four standard workloads also pass with the workspace
address at four bytes past a 16-byte boundary, preserving the existing
four-byte alignment contract. All 52 prior assembly comparisons match
byte for byte.

| Device LTO | Linked vector image SHA-256 |
| --- | --- |
| Off | `09e7ff29b6317366413289f0f13da9af83e76e3afc3d78594a016a440c7d0806` |
| On | `2055989b65e5cbe4af6440eeea793e8133d4ac14390679c3f5f9301d2cb358ae` |

```sh
"$build/generator-llvm-ordinary" --emit-config \
  k0-128x32-sk5-split4-depth128-hhs-workspace-vector \
  --target gfx950 --output "$out/row165-vector.s"
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
