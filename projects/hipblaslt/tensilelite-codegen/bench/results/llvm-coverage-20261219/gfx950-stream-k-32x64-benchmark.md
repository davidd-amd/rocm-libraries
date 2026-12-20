# Compare the named gfx950 32×64 Stream-K kernel

`k0-32x64-sk5-split4-depth128-hss-kn` generates one named FP16-input, FP32-output kernel with A contiguous in K and B contiguous in N. The comparison uses pinned Origami HSS solution 180 with the same 216-byte launch packet and four FP32 partial planes. Catalog selection stays at 15 accepted rows in the 1,656-row HSS/BSS sample.

| Code object | LDS | SGPRs | VGPRs | Scalar spills | Private bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original HSS row 180 | 26,624 B | 88 | 91 | 0 | 0 |
| LLVM, device LTO off | 6,788 B | 106 | 140 | 0 | 0 |
| LLVM, device LTO on | 6,788 B | 105 | 140 | 2 | 0 |

Both generated objects assemble for wave64 with 256 threads and match all 41 original kernel argument records. The register descriptors use 100 and 99 allocatable SGPRs respectively. Physical GPU timing remains unmeasured.

The shared benchmark and CPU replay check the four workspace planes, D, padding, and allocation and queue guards on the same workloads. The aligned 128×128×512 case checks 16,384 D values and 65,536 partials. The batched 65×67×513 case checks 8,710 D values and 34,840 partials. Both use active alpha, beta, FP32 bias, a scale vector, and ReLU.

Both device LTO modes match the pinned writer on these CPU replays. All 94 prior named assemblies and all 16 catalog inspection snapshots retain their exact bytes. Thirty explicit emission attempts for the held 32×64 and 96×32 rows fail before output. The HIP runner passes a strict host build, and a host mock verifies that faults on either side of timing suppress every sample.

## Prepare the pinned writer image

Use the existing gfx950 toolchain and benchmark build setup, with the SDK, component, output directory and generator builds from that setup. The tested host compiler is Clang 20.1.2 and AMD LLVM 22.0.0git from ROCm 7.2.4. [Toolchain and runner setup](gfx950-stream-k-device.md)

Set `repo` to the ROCm Libraries checkout, `sdk` to the pinned SDK, `component` to the tensilelite-codegen directory and `out` to an existing output directory. If you already have the writer image at `$out/original-180.hsaco`, start at its hash check below.

```bash
pin=507324fffa540b53e9e2d4da45ddce57742c5417
writer="$out/writer"
if [[ ! -d "$writer" ]]; then
  git -C "$repo" worktree add --detach "$writer" "$pin"
fi
test "$(git -C "$writer" rev-parse HEAD)" = "$pin"
package="$writer/projects/hipblaslt/tensilelite"
(cd "$package" && ROCM_PATH="$sdk" uv sync)
python3 -B "$component/bench/prepare-gfx950-stream-k-row162.py" --row 180 \
  --writer-root "$writer" --writer-python "$package/.venv/bin/python" \
  --rocm-root "$sdk" --output "$out/original-180.hsaco"
```

## Verify before timing

Run these commands on the gfx950 machine. Use the benchmark executable and HIP runtime library path from the runner setup.

```bash
set -euo pipefail
llvm="$sdk/lib/llvm/bin"
original="$out/original-180.hsaco"
printf '%s  %s\n' 9727b9ba73c119e87da7ac6c59af2926e407827230c4d25579564c96d5f1268b \
  "$original" | sha256sum --check
original_symbol=$("$llvm/llvm-readobj" --notes "$original" |
  awk '/^    \.name:/ && !n++ {print $2}')
candidate_symbol=tensilelite_stream_k5_split4_depth128_32x64

for lto in OFF ON; do
  mkdir -p "$out/$lto"
  base="$out/$lto/row180-named"
  "$out/build-$lto/generator-llvm-ordinary" \
    --emit-config k0-32x64-sk5-split4-depth128-hss-kn --target gfx950 --output "$base.s"
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
  "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  pair=("$original" "$original_symbol" "$base.hsaco" "$candidate_symbol")
  "$out/k0-bench" --stream-k-catalog verify 180-32x64-hss-kn "${pair[@]}"
  "$out/k0-bench" --stream-k-catalog time 180-32x64-hss-kn "${pair[@]}" 8 40 \
    | tee "$out/$lto/row180-timings.tsv"
done
```

Timing uses the aligned case and alternates which arm launches first. Warmups and timed rounds are even, with timed rounds greater than zero. The runner checks both profiles before timing, resets output, workspace and queue state before each launch, and rechecks correctness after timing. It releases the `stream_k_catalog_sample` rows only after the recheck passes.
