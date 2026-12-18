# gfx950 K0 changes the LDS bank layout of B

**Bottom line.** Exchanging B column groups in LDS reduced the model's bank-conflict cycles without increasing LDS storage. For 128×128 direct LDS, the best tested permutation reduced conflict cycles by 80% and increased total wave instructions by 2.8%. The two effects need a hardware comparison.

| Aligned 256×256×224, PGR1 | Row shift | Bank-conflict cycles, control → candidate | Wave instructions, control → candidate |
|---|---:|---:|---:|
| 64×64 direct | 2 | 14,336 → 7,168 | 112,960 → 114,688 |
| 128×128 direct | 0 | 26,880 → 5,376 | 83,008 → 85,344 |
| 256×128 direct | 0 | 14,336 → 3,584 | 70,688 → 71,872 |
| 256×256 direct | 0 | 14,336 → 3,584 | 70,016 → 71,136 |
| 64×64 register staging, padded B, transpose | 1 | 3,584 → 0 | 142,208 → 142,784 |

The address calculation XORs the column-group number with bits from the K row. Each group remains eight FP16 elements wide, so the 16-byte copy stays aligned. A direct global-to-LDS copy writes consecutive lane offsets. In that path, the builder permutes B's source address before the copy and uses the same permutation when reading LDS. The default keeps the original LDS layout.

The register-staging matrix ran 144 rocJitsu dispatches over 72 linked images. The direct matrix ran 24 profile dispatches and replayed 11 correctness cases per image. The direct wait checks reported zero diagnostics. CPU assembly tests check that three valid permutations keep the launch ABI and LDS allocation, and an out-of-range shift fails before the generator writes assembly.

[Register-staging counts](register-staging.tsv) · [Direct-staging counts](direct-staging.tsv)

Add `--lds-b-xor-shift 0 --lds-b-xor-shift 1 --lds-b-xor-shift 2` to the
[larger tile build](../gfx950-k0-large-tiles-20261217/README.md) to include the
unpermuted control and those three alternatives. Select exact profile names
from the manifest when running the correctness and timing comparisons.
