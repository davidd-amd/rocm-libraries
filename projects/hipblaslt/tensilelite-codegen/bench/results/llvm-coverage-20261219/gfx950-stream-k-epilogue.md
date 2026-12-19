# gfx950 Stream-K epilogue replay

The original TensileLite writer and both LLVM builds produced bit-exact FP32 results for every output in 27 checked launches. Each launch had 22,470 logical D cells and 538 D padding slots. The fixture checks global buffer bounds, every queue and arrival flag, and the workspace tail guard.

| Schedule | Whole tiles | Split tiles | Queue items | Workgroups |
| --- | ---: | ---: | ---: | ---: |
| Dynamic whole | 12 | 0 | 12 | 9 |
| Split2 | 0 | 12 | 24 | 9 |
| Mixed split2 | 9 | 3 | 15 | 9 |

Inputs are M=321, N=35, K=65 and two strided batches. The active launch uses alpha=0.5, beta=-0.5, a row-dependent FP32 scale, a batch- and row-dependent FP32 bias, and ReLU. A second launch sets alpha=0 and both A/B pointers to null and uploads neither A nor B, preserving C, scale, bias and ReLU. A third launch disables ReLU and checks the exact unclamped values. It detects 11,577 negative results in each schedule, all of which ReLU should clamp to zero.

The reference is the gfx950 HSS Origami writer solution 31 from ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`. The linked reference SHA-256 is `09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d`. Both LLVM generators were built at `d044298236e` with device LTO off and on, then their three outputs were assembled and linked with the pinned ROCm 7.2.4 toolchain.

These runs use functional CPU emulation. The patch adds the same oracle to the existing optional Stream-K CTest, with no change to kernel lowering or the launch packet.

The complete seven-profile Stream-K test driver passed with both device LTO settings. An independent calculation found 10,270 outputs sensitive to removing the scale vector, 9,169 sensitive to removing bias, and 9,450 sensitive to dropping beta. Removal of ReLU was also tested by running the packet on all three executables.
