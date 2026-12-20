# gfx90a K1 A-wide comparison on MI210

The shared HIP runner is ready to check and time the pinned original, LLVM scalar and LLVM A-wide kernels on an MI210. CPU replay passes for all five images, including both device LTO builds, with 1,331,072 D values and 155,986 intact padding slots per image. Physical GPU correctness and timing are pending.

## Run on the device

Keep both scripts and `gfx90a-k1-register128.tsv` together. Run from the checked-out ROCm Libraries repository with the source change and runner patch applied. The scripts check the pinned catalog and HSACO hashes before launching anything. Use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

```bash
export ROCM_PATH=/opt/rocm
export LLVM_BIN="$ROCM_PATH/lib/llvm/bin"
export CXX=/usr/bin/clang++-20
export HIP_DEVICE=0
export GFX90A_ROW2_ORIGINAL=/path/to/pinned/original.hsaco
bash /path/to/gfx90a-k1-register128-mi210.sh
```

The script builds both device LTO modes and checks repeated assembly, object and code-object bytes. It runs both LTO verification commands first, then runs timing with six warmup rounds, eighteen sample rounds and twenty launches per sample. `VERIFY_ONLY=1` runs the same build and checks through GPU correctness. The runner records the actual device and compute-unit count, ROCm driver/runtime versions and the selected workgroup mapping word.

### Rebuild the pinned original

The row is HSS index 2 in `aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` at catalog revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The writer revision is `72b46468583fbf282b8b207e756133547aefc3ad` and the rocisa extension is `507324fffa540b53e9e2d4da45ddce57742c5417`. Use Python 3.12 with PyYAML and the source-built rocisa extension at its own pinned revision. The reconstruction retains the real row and defaults and clears only the selection tables.

```bash
export WRITER_TENSILELITE=/path/to/pinned-writer/projects/hipblaslt/tensilelite
export WRITER_PYTHON=/path/to/pinned-writer-environment/bin/python3.12
export PYTHONPATH="/path/to/pinned-rocisa-build:${PYTHONPATH:-}"
original_dir=$(mktemp -d /tmp/gfx90a-k1-row2-writer.XXXXXX)
bash /path/to/gfx90a-k1-register128-writer.sh "$original_dir"
export GFX90A_ROW2_ORIGINAL="$original_dir/original.hsaco"
bash /path/to/gfx90a-k1-register128-mi210.sh
```

The helper checks SHA-256 `72d43d1d59bf7071be9809b53fabc9247d6b594ea8e21b6dda68a2120af29366` for the resulting native code object. The main command can also call the writer helper directly if `GFX90A_ROW2_ORIGINAL` is unset and the writer environment is set.

## Matched arms and correctness

The source uses 32×32 MFMA16, 256 workitems, FP16 A/B, FP32 C/D and accumulation, prefetch 2 and DepthU32. Both inputs are K-contiguous. The original uses WGM8/XCC1. The full v3 launch ABI has 144 kernarg bytes, 124-byte packed records and 196-byte external records. The HIP runner derives the mapping word from the actual device. The CPU conformance replay uses 104 CUs and mapping word `0x1a010008`.

Each trial allocates one A/B/C/D set and one argument buffer per route. The original, scalar and wide arms use the same addresses, strides, records and data. A/B have 32 bytes of common boundary slack on each side. The runner checks output values, padding, D allocation guards and the record buffers. The nine directed cases cover aligned inputs, two batches, odd A and B strides, shifted A and B pointers, K33 and independent output edges. Two larger groups contain 80 records and 320 workgroups each. The aligned group uses 64×64×64. The fallback group alternates odd A stride, shifted A and K65. B remains scalar in the opt-in, so odd B appears in the directed checks while the timed fallback group stresses A or K.

For an already built image use the following CPU replay option with the same shared inputs:

```bash
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX90A_PROFILE" \
  "$IMAGE" "$SYMBOL" --gfx90a-k1-register128-cases
```

A timed run checks every case, both routes and all three arms before creating events or warming up. The runner rotates all six arm orders and runs the same verification again after timing. Only the two 80-record groups enter the timed interval. The retained gfx942 mode uses the same runner and reproduced its earlier CPU logs byte-for-byte.

## Record the results

Keep the full output directory printed by the script. It contains the checkout revision, host and toolchain records, code-object checksums and per-LTO correctness and timing TSVs. Each timing log must contain `verification_complete` and `postverification_complete`. Report each workload, route and LTO setting separately. Include per-arm median and interquartile range, plus the median of wide/scalar and wide/original ratios for samples from the same round. The sample unit is microseconds per kernel launch.

The [five-arm experiment](gfx90a-k1-five-device.md) adds B-only and A+B staging with the same MI210 script.
