# gfx90a K0 compiler matrix

All 270 new O1 or device-LTO-on profiles assembled for gfx90a, linked, and preserved K0's launch ABI. Of those, 247 passed the schedule checks and are eligible for GPU verification. The 23 exclusions still passed the ABI audit. Their early or alternating publication schedules lost the intended partial waits.

| AMDGPU backend | Device LTO | Built and ABI checked | Admitted | Schedule exclusions |
| --- | --- | ---: | ---: | ---: |
| O1 | Off | 90 | 83 | 7 |
| O1 | On | 90 | 83 | 7 |
| O2 | Off, prior batch | 90 | 81 | 9 |
| O2 | On | 90 | 81 | 9 |
| Total | | 360 | 328 | 32 |

Each setting covers four global staging modes, prefetch depths 0–2, three schedulers, padded and compact LDS, and the eligible early, alternating, and wide-tail variants. Each of the 328 admitted code objects has a different SHA-256. Changing device LTO leaves schedule admission unchanged within each backend level. O1 admits two extra padded max-ILP profiles at prefetch 2, one early and one alternating. Both preserve the required partial waits at O1.

For every image, the audit reassembled the source and relinked the object independently, reproducing both files byte for byte. It checked the linked gfx90a target, exported kernel and descriptor, all 33 reference argument records, 176-byte argument segment, 8-byte alignment, KernArgsVersion 3, wave64, maximum workgroup size 256, and hardware dispatch flags including 10 preloaded words from offset 0. LDS allocation was 12,672 bytes padded and 8,192 bytes compact. A negative control with the workgroup Y enable bit cleared assembled and linked, then failed the ABI audit.

GPU correctness against installed hipBLASLt and GPU runtime are pending. Keep schedule exclusions out of the timing manifest.

[Per-profile SHA-256 and schedule diagnostics](profiles.tsv)

## Provenance

The three new settings used clean commit `0f99d99496e74f163b966270afb26a97bcfe564e`. The O2/LTO-off row replays the earlier source archive at `ace72a0df298c3ce3f291c24df9c6f7aace8788d`. Both used host Clang 20.1.2, ROCm 7.2.4 and AMD LLVM 22.0.0git from `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

## Reproduce

Run from `projects/hipblaslt/tensilelite-codegen` with the pinned ROCm 7.2.4 SDK, including development LLVM libraries, and host Clang 20.1.2. Set `ROCM_PATH` and `CXX` to those tools. Use separate result directories for the four compiler settings.

```bash
set -euo pipefail
export ROCM_PATH="${ROCM_PATH:-/opt/rocm-7.2.4}"
export CXX="${CXX:-/usr/bin/clang++-20}"
export LD_LIBRARY_PATH="$ROCM_PATH/lib:$ROCM_PATH/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
llvm="$ROCM_PATH/lib/llvm/bin"
out=$(mktemp -d)
for opt in 1 2; do
  for lto in off on; do
    python3 -B bench/gfx90a.py build \
      --target gfx90a --rocm "$ROCM_PATH" --llvm-bin "$llvm" \
      --staging scalar --staging wide --staging wide-a --staging wide-b \
      --prefetch 0 --prefetch 1 --prefetch 2 --lto "$lto" --backend-opt "$opt" \
      --scheduler default --scheduler max-ilp --scheduler iterative-minreg \
      --compare-early-publish --compare-alternating --compare-wide-k-tail \
      --compare-compact-lds --build-dir "$out/build" --output "$out/o$opt-lto-$lto"
  done
done
python3 -B bench/audit-gfx90a-k0.py --llvm-bin "$llvm" --output "$out/profiles.tsv" \
  "$out/o1-lto-off" "$out/o1-lto-on" "$out/o2-lto-off" "$out/o2-lto-on"
printf 'Offline results: %s\n' "$out"
```

To qualify the admitted variants on the gfx90a machine before collecting timings, run `gfx90a.py verify` on each new manifest with the matching `--rocm`, `--device` and a fresh `--output`. The default reference is installed hipBLASLt plus CPU GEMM. Preserve the control and same-image repeat in each later timing batch.
