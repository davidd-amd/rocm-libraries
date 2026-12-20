# Tensor DMA for grouped gfx1250 kernels with FP16 output

The single-bank A+B loop serves the exact K/N and K/K HHS rows with
`TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA=ON`. Both use the same
staging and WMMA builders as the FP32 C/D paths, with host alpha,
optional scale and the existing FP16 output conversion. The pinned
row UIDs are `0uU7R8qEiOva` and `0uU7R9Ct4IdU`. Both LTO
builds match all 29 launch fields in the 144-byte packet.

The exact shared benchmark fixture checks 3,846 FP16 output cells
byte for byte, 950 padding slots and the argument and allocation
guards on both routes. It exercises beta, bias, activation, scaling
and null operands. The larger 192-workgroup fixture matches 196,608
output cells and checks 768 transfer footprints per operand. Removing
the producer wait or publication barrier separately causes a race.

The single-bank candidate issues about 1.05 million wave instructions
in the CPU model. The scalar LLVM images issue 9.17–10.29 million,
and the pinned writers issue 0.83–0.95 million on the same two
layouts. The generated images use 32 KiB of LDS. Physical GPU time
remains pending.

The HIP runner accepts `--hhs` and `--kk --hhs` and verifies the
pinned image and exact FP16 bytes on both launch routes. Its timing
gate also checks the mixed-epilogue fixture before and after the
large run. [Pinned device images and commands](gfx1250-gridbased-grouped-device.md)
