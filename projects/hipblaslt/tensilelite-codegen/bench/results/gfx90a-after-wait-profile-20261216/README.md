# Where CPU time goes after the wait-planner changes

Samples in named wait-planner functions account for **0.27–0.46%**
of the full CPU profile. The largest remaining named groups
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

To capture the same format on an x86-64 host, set `generator` to a
`generator-bolt` executable emitted by the CMake target and choose
an available logical CPU in `cpu`. Run from this report directory.

```sh
cc -O2 -shared -fPIC sample-cpu.c -o sample-cpu.so -ldl
taskset -c "$cpu" env LD_PRELOAD="$PWD/sample-cpu.so" \
    TL_DAG_SAMPLE_PATH="$PWD/samples.bin" TL_K0_NATIVE_WAIT_PASS=1 \
    "$generator" --emit-config k1 --target gfx90a --output k1.s
llvm-nm -n -S -C --defined-only "$generator" > symbols.txt
```

`taskset` starts the generator with the sampling library preloaded.
The sampler appends instruction addresses relative to the executable
load address. Zero represents addresses outside the executable.

[Grouped sample counts](summary.tsv) · [Per-symbol counts](symbol-samples.tsv)
