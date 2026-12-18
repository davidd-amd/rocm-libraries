# K0 and K1 GPU campaign

Use this README to track the device runs and link completed results. The
[GPU runbook](../k0-k1-cpu-campaign-20261218/GPU.md) has the pinned build
commands, image checksums, correctness steps and timing commands.

| Device | Images | Status | Next device run |
| --- | ---: | --- | --- |
| MI210 · gfx90a | 20 K0 + 4 K1 | Correctness and timing complete for the original shortlist | Repeat K0 tail and grouped K1 skewed cases with the focused controls. [Follow-up commands](../gfx90a-k0-k1-gap-20261218/README.md#follow-up-device-timings) |
| MI350X · gfx950 | 10 K0 + 4 K1 | CPU-verified images ready. Device receipt pending. | Verify and time the shortlist, then run 4096³ against hipBLASLt algorithm `63943`. [Build and test commands](../k0-k1-cpu-campaign-20261218/GPU.md#gfx950-images) |
| MI355X · gfx950 | 10 K0 + 4 K1 | CPU-verified images ready. Device receipt pending. | Run the same comparison on this board and save its own timing samples. [Build and test commands](../k0-k1-cpu-campaign-20261218/GPU.md#gfx950-images) |
| gfx1250 | 11 K0 + 10 K1 | CPU-verified images ready. Device and compatible ROCm catalog needed. | Verify K0 and both K1 launch routes, then time the shortlist, including the aligned, skewed and 129-record K1 cases. [Build and test commands](../k0-k1-cpu-campaign-20261218/GPU.md#gfx1250-images) |

## MI210 results

All 24 gfx90a shortlist images passed device correctness on a local
AMD Instinct MI210. The 20 K0 images passed five prefetch fixtures
and the 15 GEMM workloads against CPU GEMM and the installed
hipBLASLt, including output padding. All four grouped K1 images
passed packed and external launch routes on both the standard
three-record fixture and the skewed nine-record fixture. All 17
correctness and timing stages completed.
[Stage results](gfx90a-stages.tsv) · [Image provenance](gfx90a-provenance.tsv)

The K0 and K1 screens used 31 rounds. The confirmation passes used
101 rounds and ran as separate benchmark processes in the same
container allocation on the same MI210. K0 confirmation timed all
15 workloads. Grouped K1 also checked the outputs after timing.
The duplicate image in each group gives a control for run variation.
The installed hipBLASLt version code was `100500`, revision `8faffed0f`.
[Paired timing data](gfx90a-comparison.tsv) · [Selected library kernels](gfx90a-library.tsv)

| MI210 comparison | Paired change | Middle half of paired change |
| --- | ---: | ---: |
| K0 4096³, alternating publish vs hipBLASLt `16093` | +4.32% | +4.16% to +4.55% |
| K0 4096³, prefetch-0 direct LDS vs same-width register copy | −10.61% | −10.83% to −10.38% |
| K0 K tail, wide full blocks plus scalar tail vs hipBLASLt `16093` | +45.74% | +43.76% to +46.85% |
| Grouped K1, standard packed O2/LTO off vs hipBLASLt `13430` | −0.10% | −3.42% to +5.79% |
| Grouped K1, skewed packed O2/LTO off vs hipBLASLt `13430` | +23.23% | +21.62% to +24.58% |

Alternating publish was the fastest shortlisted LLVM arm on the 4096³
K0 run. hipBLASLt's selected solution used a 32×32 tile. The
identical-image control for that group ranged from −0.31% to +0.37%.
Use the MI210 values for comparisons within this run. Clocks were
sampled after the campaign and may differ from clocks during timing.

### Grouped K1 at the same launch position

The six arms rotate one position per round. For each complete
six-round rotation, pair each arm with its reference at the same
launch position. This gives 96 pairs per comparison from the first
96 rounds. The table reports the median and middle half of
`100 × (candidate time / reference time − 1)`. Positive values
mean the candidate took longer.

| Fixture and route | O2/LTO off vs hipBLASLt `13430` | Identical-image repeat vs O2/LTO off |
| --- | ---: | ---: |
| Standard packed | +0.36% (−3.77% to +5.14%) | +6.23% (+1.10% to +11.18%) |
| Standard external | +0.87% (−3.01% to +3.95%) | +19.05% (+14.92% to +24.68%) |
| Skewed packed | +23.49% (+22.17% to +24.58%) | +5.32% (+4.62% to +6.30%) |
| Skewed external | +34.59% (+33.46% to +36.12%) | −0.36% (−0.82% to +0.27%) |

hipBLASLt retained its lead on both skewed routes. Both standard
comparisons with hipBLASLt span zero across the middle half of
the results. The persistent gap between identical images on
standard external shows that launch position alone cannot explain
the variation. The rotation also keeps the arms in the same cyclic
order, so the previous arm can still differ between matched samples.
These standard runs leave the effect of LLVM optimization level and
link-time optimization unresolved.
[Position-matched comparisons](k1-position-matched.tsv)

## MI210 follow-up ready to run

The [MI210 follow-up](../gfx90a-k0-k1-gap-20261218/README.md) gives the
exact commands to compare three K0 tail strategies and repeat the K1
timing with balanced launch order and shared HIP module handles. In
rocJitsu the separate K0 tail executed 7.2% fewer wave instructions
than the guarded tail on the aligned tail fixture. Device timing will
show whether that reduces the measured gap. K1's wide-B staging
experiment also reduced wave instructions, and its runtime effect
remains open. The follow-up includes 178,896 fractional CPU GEMM
comparisons across the 24 K0 and 16 K1 experimental images. These cover
shifted operands and both K1 launch routes.

## Image reproduction

All 59 images across gfx90a, gfx950 and gfx1250 reproduced the
published assembly, object and linked code-object hashes. The source
was `19bb571c39f62fe100eac5e97d99ffc2fac284fc`. The local image
used ROCm 10.2, the pinned AMD LLVM 22 backend
(`f58b06dce1f9c15707c5f808fd002e18c2accf7e`), and Ubuntu Clang
20.1.2 as the generator host compiler. An initial GCC 13 build
produced different hashes and did not enter the GPU campaign.
[Published shortlist proof](../k0-k1-cpu-campaign-20261218/GPU-VERIFICATION.tsv)

## gfx950 4096³ control

After preparing the gfx950 images with the runbook, repeat the 4096³
workload with the explicit 256×256 hipBLASLt solution. Use a fresh output
directory on each board. Algorithm selection depends on the installed
catalog, so keep its version and revision with the result.

```bash
target=gfx950
check_images &&
python3 -B bench/gfx90a.py run --batch-timing --time-hipblaslt \
  --device "$device" --manifest "$out/gfx950-k0/manifest.json" \
  --case large --hipblaslt-algorithm 63943 --warmups 10 --rounds 101 \
  --output "$out/gfx950-k0-large-63943"
```

## Share a completed run

Add each completed comparison to the run log. Publish the image hashes,
the correctness receipt and relative timing comparisons. Keep the raw
samples, timed receipts and manifests that contain timings in the
private run directory. Record the selected hipBLASLt algorithm and
revision, and whether correctness used CPU GEMM alone or also
hipBLASLt.

| Board and comparison | Generator commit | ROCm | Device checks | Timing evidence |
| --- | --- | --- | --- | --- |
| MI210 original shortlist | `19bb571c39f` | 10.2 | 24 images passed against CPU GEMM and hipBLASLt | [Paired timings](gfx90a-comparison.tsv) · [K1 position-matched timings](k1-position-matched.tsv) |

Save one receipt per board and comparison. When a run fails or the
installed library catalog has no solution for a fixture, record the
fixture, library version and error before retrying. Keep the manifest
and correctness receipt with any later timing results.

Check a standard shortlist receipt without starting a device run. Use
the board's own output directory and set `target` and `out` as in the
runbook.

```bash
(
  set -e
  for kernel in k0 k1; do
    for stage in screen confirm; do
      group="$target-$kernel"
      python3 -B bench/gpu-run.py "$kernel" "$stage" \
        --manifest "$out/$group/manifest.json" \
        --output "$out/$group-$stage" --check-only
    done
  done
)
```
