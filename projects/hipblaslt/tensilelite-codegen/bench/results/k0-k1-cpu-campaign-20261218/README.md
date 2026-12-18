# K0 and K1 CPU validation and GPU handoff

## Grouped K1 on gfx90a and gfx950

**First GPU comparison** · Time four compiler settings on each device using
the same grouped launch contract. All eight images have distinct code-object
hashes. Each passed both packed and external launches on four CPU-checked
fixtures in rocJitsu. The images are ready for device correctness checks.
[Image hashes and CPU check counts](k1-cdna-cpu.tsv)

| Fixture | Records | What it exercises |
| --- | ---: | --- |
| Default | 3 | Mixed dimensions, leading dimensions and beta |
| Aligned | 3 | Aligned operand addresses and an even reduction |
| Skewed | 9 | Uneven workgroup counts, edge tiles, batches and active beta |
| Late records | 129 | Work in records 5, 64 and 128 with inactive intervening records |

The checks used the real HIP 7.2.4 launch API under rocJitsu at
`e87e18890e8f55caf444e6d7051c2a9e33c67b49` with the MI210 and MI350X KMD
configurations. Each check compared D against CPU GEMM, including
padding. The build checked the 144-byte K1 launch contract and reproduced
assembly, object and linked bytes on each run. The source revision was
`97d5ae9811c593ddc53ffe2c5ce3647dd90f25e2`, with ROCm 7.2.4 LLVM 22 and host
Clang 20. These results are functional emulation. Use the device commands
below for comparison with installed hipBLASLt and GPU event timing.

### Compare with the public hipBLASLt catalog in emulation

ROCm 7.2.4 hipBLASLt 1.2.2, revision `dabb6df2b9`, matched CPU GEMM and
the LLVM K0 image for all four tested fixtures on MI210 and MI350X models.
These cover one tile, multiple tiles, pointer-array batches and active beta.

The same package selected grouped algorithm `104710` on gfx90a and
`478706` on gfx950. The benchmark now uses the package's device user
argument API to launch that reference. The previous host-argument
initialization returned `HIPBLAS_STATUS_INTERNAL_ERROR`. Both LLVM K1
routes and both O2 LTO settings matched the public grouped result on the
default and aligned fixtures on each target. The nine-record fixture
also matched on gfx90a. The public gfx950 catalog returned no grouped
solution for the nine-record fixture. An independent enumeration evaluated
13,654 candidates and found none supported within the 128 MiB workspace
budget. Its LLVM outputs passed the separate
CPU oracle with all four compiler settings. Use a device catalog that
supports this fixture for the installed comparison. The public 7.2.4
package has no gfx1250 device catalog.
[Reference results and algorithm indices](public-reference.tsv)

### Build and run on gfx90a or gfx950

Use a ROCm installation with the matching device runtime, hipBLASLt
development libraries and catalog. Point the LLVM variables at the pinned
ROCm 7.2.4 toolchain if the device uses a separate runtime installation.
[Toolchain check and pinned container](../../README.md#match-the-build-environment-on-gfx90a)

```bash
git clone --branch codex/tensilelite-llvm-codegen --single-branch \
  https://github.com/davidd-amd/rocm-libraries.git tensilelite-llvm
cd tensilelite-llvm/projects/hipblaslt/tensilelite-codegen

export ROCM_PATH=/opt/rocm-7.2.4
export CXX=/usr/bin/clang++-20
llvm_bin="$ROCM_PATH/lib/llvm/bin"
llvm_config="$llvm_bin/llvm-config"
"$llvm_config" --version
"$llvm_bin/llvm-mc" --version | head -n 1

# Set gfx950 on the MI350X or MI355X host.
target=gfx90a
device=${HIP_DEVICE:-0}
out=$(mktemp -d "/tmp/tensilelite-$target-k1.XXXXXX")
python3 -B bench/k1-build-matrix.py --target "$target" \
  --llvm-bin "$llvm_bin" --llvm-config "$llvm_config" --output "$out/images"
manifest="$out/images/manifest.json"

# Verify the installed hipBLASLt result and CPU GEMM before timing.
python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
  --manifest "$manifest" --rounds 0 --output "$out/verify-default"
python3 -B bench/gpu-run.py k1 screen --device "$device" \
  --manifest "$manifest" --output "$out/timing-default"
# The installed catalog must support the nine-record case.
python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
  --manifest "$manifest" --skewed-records --rounds 0 --output "$out/verify-skewed" &&
python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
  --manifest "$manifest" --skewed-records --warmups 10 --rounds 101 \
  --output "$out/timing-skewed"
```

Save each output's `verification.json` and the packed and external
TSVs. Each timing run checks its fixture again and includes a same-image
repeat to show measurement noise.

## K0 prefetch correctness fixtures

Before timing, `gfx90a.py verify --prefetch-fixtures` can exercise the
schedule with compact inputs. The seven full K blocks reach steady state
at both prefetch depths. Adding one K element exercises the drain and the
tail with aligned inputs. The two shifted cases change one operand at a
time. The odd-stride case also checks edge tiles, two batches, active beta
and untouched D padding.

On gfx950, all 96 ordinary K0 images passed 14 CPU-emulated launch checks
each. The 1,344 checks cover four operand-staging choices, prefetch 0–2,
padded and compact LDS, and O1/O2 with device LTO on and off. The launch
checks cover ordinary tiles, distinct pointer-array batches, split-K
workspace planes and the direct epilogue. The five prefetch checks exercise
the steady loop and fallback paths independently. All 96 images have distinct
code-object hashes and preserve the 176-byte launch contract.
[Images, register counts and check totals](k0-gfx950-core.tsv)

The five fixtures are separate from the 15 standard timing workloads. The
raw rocJitsu runner also accepts a gfx950 tail-grid geometry, for example
`--gfx950-tail-grid 256 64 64`. It uses that image's workgroup grid to
check every K from 0 through 257 at aligned, padded and shifted addresses
above 4 GiB. Both the existing 32×64 control and the 64×64 direct-to-LDS
image passed all 3,870 cases and preserved output padding.

## Keep actual schedules in the gfx90a comparison

Use `--keep-observed-schedules` with the early and alternating publication
build to keep the actual LLVM outputs in the manifest. In the O1, device
LTO-off comparison, both compact-LDS variants lost their requested partial
prologue wait. Their linked images still passed the five prefetch
fixtures, and all six images reproduced their assembly, object and HSACO
bytes across builds with and without the flag. The manifest identifies
which schedules matched the request and why the observed ones differed.

`select-gpu-profiles.py` copies the selected images into a directory with
its own manifest and checks every transferred hash. The command works with both K0 and K1 manifests.
