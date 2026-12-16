# Live-range search alternatives

The experiment compared the SDK search with conditional-update binary
search, unrolling for up to four segments, and a power-of-two search.
It also tested both binary searches with the small-range cases. All six
modes ran in the same host executable for each device LTO setting.

All 48 gfx90a cases matched stock assembly, ELF and linked code
objects, including repeat generation. The audit also compared each
candidate iterator directly with the SDK result. The matrix covers K0
prefetch 0, 1 and 2 and K1 with LTO on and off.

The BOLT timing deltas changed sign across requests and settings for
every candidate. The clearest single case saved 1.99 ms for K1 with
LTO off. That mode added 0.19 ms for K1 with LTO on. Whole-generation
figures use 32 paired rounds per request, with separate pass timings
over 20 rounds. The probe patch and receipts capture the experiment.

[CPU timings](range-search-time.tsv) · [Lookup counts](range-search-counts.tsv) ·
[Parity matrix](range-search-verify.tsv) · [Probe patch](live-range-search-probes.patch)
