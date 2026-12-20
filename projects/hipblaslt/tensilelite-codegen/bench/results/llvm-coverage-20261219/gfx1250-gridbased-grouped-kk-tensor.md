# Opt-in gfx1250 K/K Tensor DMA

`TL_LLVM_GFX1250_K1_KK_TENSOR_DMA` selects `off`, `ab-depth-loop` or `ab-depth-overlap` for the exact 32×32, four-wave K/K HSS row with UID `0uU7R9DgDFAo`. The default stays scalar. The K/N option and code are independent. The K/K path shares the existing producer, banks, wait schedule, WMMA loop, grouped routing and output. It changes B's Tensor DMA coordinates and uses the aligned K-fragment reader for both operands.

The launcher accepts `--kk` with `--staging-matrix`. It packs B K-contiguously, verifies both packed and external argument routes and uses the pinned K/K writer. The small launch verifies a device alpha deliberately different from host alpha. The 192-workgroup comparison reuses the existing large fixture. The K/N and K/K generated symbols are identical, so the launcher checks the native digest and all six known K/K generated digests by mode and LTO. The opposite-layout image and label are rejected before any launch.

Strict pinned HIP compilation passed. Both six-arm mock campaigns completed. Swapped native and generated images, swapped labels, missing or wrong LTO, incorrect option, ignored device alpha and a late output failure were rejected. The late failure published no timing receipts. The original K/N launcher still passed.

All 12 focused CTests passed across scalar, one-bank and two-bank modes with LTO on and off. The typed builds preserve all six verified K/K code object hashes and each build holds nine unrelated assemblies byte-identical. The K/N profile assemblies retain their earlier bytes. On matched CPU replay the aligned K/K single-bank loop issues about 1.04 million wave instructions versus 9.16–9.19 million for scalar LLVM and 834–838 thousand for the pinned writer. The two-bank candidate uses 64 rather than 32 KiB of LDS. Device time remains open. ·

[Correctness and timing commands](gfx1250-gridbased-grouped-device.md)
