# CPU timing and SMT sibling activity

The same K0 executable used **31 ms more CPU time** by median when
another process kept the pinned CPU’s SMT sibling busy. After the load
stopped, generation returned to the earlier median. The output assembly
matched stock LLVM in all 1,728 invocations.

| Work on sibling CPU 11 | Median K0 CPU time on CPU 3 | Middle half | Sibling busy |
| --- | ---: | ---: | ---: |
| Before the added load | 123.32 ms | 114.17–133.21 ms | 14.89% |
| Continuous SHA-256 loop | 154.28 ms | 150.45–159.79 ms | 100.00% |
| After the added load | 123.62 ms | 116.28–132.08 ms | 16.69% |

This was gfx90a K0 prefetch 0 with device LTO on, using the
BOLT-optimized host executable with the final wait adapter and the
four register patches. The Ryzen AI 7 PRO 350 reports logical CPUs 3
and 11 as members of the same physical core. Each row covers 576 fresh
processes with the same binary and input. The test sampled aggregate CPU
activity for the sibling from Linux `/proc/stat` while the processes
ran. The two lower-activity phases include ordinary host activity.

The CMake benchmarks now write `timing-context.tsv` alongside the
timing samples. For each case it records the pinned CPU, each SMT
sibling, and the number of busy and total ticks observed on that
sibling. The observation window includes warmup. Blank fields indicate
that the host did not supply the corresponding reading.

[Raw measurements](samples.tsv) · [Summary](summary.tsv) ·
[Existing register benchmark](../../README.md#both-register-analysis-patches-in-one-bolt-build)
