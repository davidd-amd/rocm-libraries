# Concurrent cold BOLT application

Applying one merged profile to both device-LTO builds took 44.4% less time in parallel than serially. Peak observed
combined BOLT memory rose from about **2.54 GiB to 5.07 GiB**.

The test reused the merged training profile from the verified
[gfx90a BOLT cache run](../gfx90a-bolt-cache-20261216/verification.tsv).
It assigned CPUs 0 and 4 to the two builds, swapped assignments in the
second trial, and timed just the two apply commands. Combined RSS was
sampled while the BOLT processes ran. [Memory and artifact checks](apply-timings.tsv)

All 48 comparisons passed stock LLVM assembly, ELF, linked HSACO, and
repeat-generation checks for gfx90a K0 prefetch 0, 1 and 2 and K1.
The existing verifier also checked launch ABI and machine waits. In the
host executables, the only ELF section whose contents differed across
schedules or trials was BOLT’s informational note.
[GPU artifact hashes](artifact-parity.tsv)
[Host ELF comparison](host-section-comparison.tsv)

To replay the parallel schedule, use the LTO-on and LTO-off adapter
executables and a verified merged profile from the same build. Choose
two logical CPUs on different physical cores. Start with fresh output
paths.

```sh
apply_bolt() {
  taskset -c "$1" "$bolt" "$2" "-data=$profile" \
    -reorder-blocks=ext-tsp -reorder-functions=hfsort -split-functions \
    -split-all-cold -split-eh -o "$3"
}

apply_bolt "$cpu_off" "$adapter_off" "$output_off" & off_pid=$!
apply_bolt "$cpu_on" "$adapter_on" "$output_on" & on_pid=$!
wait "$off_pid"
off_status=$?
wait "$on_pid"
on_status=$?
test "$off_status" -eq 0 && test "$on_status" -eq 0
```
