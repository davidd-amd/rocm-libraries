# Where CPU time goes after the wait-planner changes

The final wait planner accounts for **0.27–0.46%** of the CPU samples
assigned to its named functions. The largest remaining named groups
in this comparison involve known-bit analysis and register liveness.

| Named work | Share of CPU samples across four cases |
| --- | ---: |
| Known-bit routines | 3.95–4.70% |
| Live-range segment search | 1.73–2.35% |
| Live-variable block scan | 1.84–2.14% |
| Physical register alias lookup | 0.40–0.72% |
| AMDGPU opcode table lookup | 0.40–0.57% |
| Wait planner | 0.27–0.46% |

The profile captured 36,655 instruction-pointer samples from 400 fresh
BOLT-optimized host processes. It used 100 launches for each of gfx90a
K0 prefetch 2 and K1 with device LTO on and off. All 400 invocations
generated exactly the full assembly from stock LLVM.

The sampler records the current instruction every millisecond of
process CPU time. The table groups samples by the corresponding
executable symbols. These counts show where the sampled instructions
executed. Inlined code, calls into libraries and time spent in a
routine's callees can appear under other symbols.

To capture the same format on the x86-64 host, compile `sample-cpu.c`
as a shared library with `cc -O2 -shared -fPIC -ldl`, preload it into
the BOLT generator, and set `TL_DAG_SAMPLE_PATH` to a scratch file.
It appends instruction addresses relative to the executable load
address. Zero represents addresses outside the executable. Resolve
the addresses with `llvm-nm -n -S -C --defined-only`.

[Grouped sample counts](summary.tsv) · [Per-symbol counts](symbol-samples.tsv)
