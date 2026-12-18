# gfx950 K0 LDS B padding

**Eight bytes of B padding per 256-byte LDS interval eliminated all
bank conflicts reported by rocJitsu on four workloads.** It reduced
the allocation from 14,976 to 14,592 bytes and kept the VGPR count
unchanged. On MI355X, eight-byte padding eliminated the measured bank conflicts
with scalar B reads and reduced GPU time on 4096³ by 13.97%.
The 32-byte setting remains the default.
[MI355X timings and counters](../gfx950-k0-lds-hardware-20261217/README.md)

## What changed

K0 holds each 32-element reduction block in LDS. With 32-wide MFMA,
each lane reads eight elements from B. The padding shifts successive
rows of B in LDS, which changes how the wave's reads map to the banks.
A's layout, the global loads' addresses, the tile geometry, and prefetch
are the same across the padding sweep.

The table shows dynamic counts from the functional emulator with
device LTO off. The LTO-on build gives the same MFMA, LDS and bank
counts for these two settings.

| CPU GEMM workload | Waves | MFMA instructions | LDS instructions | Modelled conflicts, 32 B → 8 B |
| --- | ---: | ---: | ---: | ---: |
| Aligned 64×128×224 | 16 | 224 | 2,352 | 100% fewer conflict cycles |
| K tail 64×128×225 | 16 | 256 | 3,712 | 100% fewer conflict cycles |
| Misaligned K tail 64×128×225 | 16 | 256 | 3,712 | 100% fewer conflict cycles |
| N edge 64×129×224 | 24 | 336 | 3,976 | 100% fewer conflict cycles |

The zero-, 32-, 64- and 96-byte settings had conflicts. The other
nine settings eliminated them. Eight bytes is the smallest setting
in that group. It uses 124 VGPRs per thread with LTO off and 120 with
LTO on, the same as the 32-byte control. The bank model sums the
extra cycles across wave instructions. Hardware timings determine
the effect on elapsed kernel time.

## What passed

- The 32 packaged profiles each match CPU GEMM and D padding for
  the four workloads, for 128 complete rocJitsu dispatches. The
  [raw summary](rocjitsu-profiles.tsv) includes the code-object hash
  and both instruction and bank counts.
- Each wider-MFMA image passes the nine-case GEMM replay, including
  pointer-array batches and an injected wrong-A-address check. The
  static wait checker reports no diagnostics.
- Both LTO builds preserve the 176-byte launch arguments and
  reproduce assembly, object and linked-image bytes across three
  attempts. All eight earlier profiles reproduce byte for byte.
- The CPU integration check rejects invalid padding and confirms
  that explicitly selecting 32 bytes gives the default assembly. Both 99-test
  CTest suites passed.

The generation tools were host Clang 20.1.2 and the ROCm 7.2.4 AMD
LLVM 22.0.0git SDK. The emulator and both plugins came from rocJitsu
`e87e18890e8f55caf444e6d7051c2a9e33c67b49`.

[Build, verify and profile these images](../../README.md#compare-gfx950-k0-lds-b-padding)
