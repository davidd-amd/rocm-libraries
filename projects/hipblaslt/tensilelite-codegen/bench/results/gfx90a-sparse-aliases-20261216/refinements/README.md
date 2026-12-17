# Sparse alias follow-up

The same-binary comparison found CPU generation savings in four of
16 cases. It confirmed a benefit in specific cases, while 12 timing
intervals included zero. Keep the sparse path opt-in and keep its
first-touch initialization and ordered append.

## Compare only the alias algorithms

One executable contains both the existing dense alias mask and the
sparse implementation. A mode selected at process startup switches
between them. Both modes therefore share a link and code layout.
For BOLT, one profile contains equal training runs for both modes.
The measurement interleaves 64 pairs on one CPU per batch.

| Host build | Cases with a positive timing interval | Median saving in those cases |
| --- | --- | ---: |
| BOLT off | LTO-on K0 prefetch 0, 1 and 2 | 0.68–1.14 ms |
| BOLT on | LTO-off K1 | 0.91 ms |

[Probe patch](refinement-final-probe.patch) ·
[Plain results](binary-plain-summary.tsv) · [BOLT results](binary-bolt-summary.tsv)

## Compare two changes to the sparse path

| Change | What it tested | Result |
| --- | --- | --- |
| Zero every word up front | Whether the first-touch branch cost more than initializing the full array | All 16 timing intervals included zero. |
| Pre-size the result and write through an iterator | Whether writing into existing entries cost less than ordered appends | BOLT and LTO-on K0 prefetch 0 saved 1.32 ms. The other 15 timing intervals included zero. |

The alternatives used 48 interleaved rounds without BOLT and 56 with BOLT.
All 80 checks across these follow-ups matched independent stock LLVM
assembly, assembled ELF, linked HSACO, and repeated assembly.

[Zeroing patch](refinement-eager.patch) · [Pre-sizing patch](refinement-sized.patch) ·
[Plain results](alternatives-plain-summary.tsv) · [BOLT results](alternatives-bolt-summary.tsv) ·
[Full parity](refinements-parity.tsv)
