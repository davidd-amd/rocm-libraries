# Larger gfx950 K0 tiles through the shared MFMA builder

**Bottom line.** The builder now emits 128×64, 64×128 and 128×128 tiles, plus direct-LDS experiments at 256×128 and 256×256. On the aligned 256×256×224 input, the 128×128 direct-LDS tile used 27% fewer wave instructions than 64×64 at PGR1. The largest tile cut the number of workgroups to one for that input. On a narrow edge case, it performed more matrix instructions on partial tiles. Measure both aligned and edge cases on hardware.

| PGR1, LLVM O2, LTO off | Workgroup threads | Workgroups, aligned | Wave instructions, aligned | LDS | Scratch per lane |
|---|---:|---:|---:|---:|---:|
| 64×64 direct LDS | 256 | 16 | 112,960 | 16 KiB | 0 B |
| 128×128 direct LDS | 512 | 4 | 83,008 | 32 KiB | 0 B |
| 256×128 direct LDS | 512 | 2 | 70,688 | 56 KiB | 0 B |
| 256×256 direct LDS | 1,024 | 1 | 70,016 | 64 KiB | 56 B |

All four profiles issue 1,792 matrix instructions on the aligned fixture. On the 64×129×224 N-edge fixture, they issue 336, 896, 1,792 and 1,792 respectively. Compiler resource metadata shows 132 bytes of scratch per lane for 256×256 at PGR2, while PGR0 uses no scratch. These are emulator counters and linked code-object resource records. MI355X timings for these shapes are pending.

The application supplies a macro tile, workgroup size and per-wave fragment grid. The existing builders assign those fragments to waves, copy A and B to LDS, run MFMA, and store the results. The host benchmark uses each image's geometry to calculate its workgroup grid and still passes the existing 176-byte argument packet. The 256-wide profiles require compact direct LDS.

## Verification

- Generated and assembled 236 code objects using ROCm 7.2.4 LLVM 22 across O1/O2, device LTO on/off and all three prefetch depths. Seventy-two earlier gfx950 profiles match their previous assembly, object and linked code object bytes.
- All 136 new images passed raw rocJitsu CPU GEMM and padding checks, including fragmented edges and pointer arrays. Static wait checks reported zero hazards. The focused CTest checks passed with LTO on and off.
- The HIP benchmark passed all nine direct LDS images in the gfx950 model for five workloads, including a K tail, an N edge and beta-active output. This also exercised real HIP packet construction for the 1,024-thread image.

[Direct-LDS mode counts](direct-lds-counts.tsv) · [Padded-LDS mode counts](padded-lds-counts.tsv)

## Hardware comparison

Use a manifest with the same toolchain flags. The benchmark checks CPU GEMM and hipBLASLt output before taking samples. Include an aligned workload and the edge workloads, and record LDS and scratch resources along with elapsed time. [Full benchmark commands](../../README.md)

```sh
python3 -B bench/gfx90a.py build --target gfx950 --staging wide --include-multifragment \
  --include-large-tiles --include-256-tiles --lds-b-read transpose --lds-copy direct128 \
  --prefetch 0 --prefetch 1 --prefetch 2 --output "$run_dir/gfx950-large-tiles"
```
