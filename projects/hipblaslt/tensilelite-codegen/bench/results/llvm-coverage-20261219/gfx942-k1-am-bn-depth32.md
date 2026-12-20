# gfx942 grouped K1 with A contiguous along M and B along N

Eight pinned rows now use two typed requests for the same shared scalar LDS, MFMA16, grouped launch and full-epilogue builders. Both device LTO builds preserve the native ABI and match packed and external CPU replay. The 58 other rows in the screened layout family await their own proof.

## Source rows and reuse

Rows 0–3 in both `aquavanjaram_Cijk_Ailk_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` catalogs under `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c` use the same 16×16 tile, 32-element reduction block, workgroup of 64 and PGR2. The source uses WGM1/XCC1, GSU1, scalar output stores and the full epilogue. FP16 A/B accumulate in FP32. HSS uses FP32 C/D, and HHS uses FP16 C/D.

| Row in each catalog | Native A read width | Native B read width | Original replay allocation |
| --- | ---: | ---: | --- |
| 0 | 8 | 8 | 32 bytes of A/B slack on each side |
| 1 | 1 | 8 | Ordinary |
| 2 | 8 | 1 | 32 bytes of A/B slack on each side |
| 3 | 1 | 1 | Ordinary |

The selector checks each row index, UID, precision, geometry, read widths and full source schedule. All four native width pairs select the same LLVM program per C/D format and LTO mode. The LLVM builders take the typed layout and stage both operands with scalar loads. The generator reuses the full v3 29-field, 144-byte packet, 124-byte packed records and 196-byte external records.

The earlier low-level `k1 --operand-layout a-free` call emits the exact HSS assembly bytes in both LTO builds. Its `--cd-format f16` form has the same instructions as the new HHS request. The new HHS request changes just the two C/D metadata value types to f16, matching the native packet.

## Proof

The writer source is `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Both LLVM builds use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Each YAML selection returns the same assembly, object and linked bytes as its named request and a repeat. Every launch metadata field matches the individual native image.

The shared CPU runner exercises K=0, α=0, edges, batches, K lengths 31/32/33 and 63/64/65, FP32 and FP16 bias, scaling and activation. It checks D bytes, padding and guard bytes, the unchanged argument records, a seven-workgroup prefix, a shifted A pointer and a missing bias. Each image passes both launch routes. All LLVM replays use ordinary allocation bounds. The four native A-width-8 images pass with the recorded allocation slack.

Across 16 LLVM row/LTO comparisons, the replay verifies 293,984 D values and 1,435,808 padding slots.

Both builds add exactly eight rows in the 16,659-row census, growing the accepted set from 103 to 111. All 206 earlier row/LTO assembly comparisons stay byte-identical. The gfx942 linked kernel and catalog checks pass in both builds. The new selectors reject the 104-byte compact packet before emission. The shared runner also reproduces the earlier BF16 native and GSU2 replay logs. Native images use 6,656 LDS bytes and report 44–50 VGPRs. LLVM uses 6,528 LDS bytes and reports 112 VGPRs with LTO off and 104 with LTO on. All images report zero fixed private bytes. Physical GPU correctness and performance remain open. [Native and LLVM artifact receipts](gfx942-k1-am-bn-depth32.tsv)

## Remaining source coverage

The same screened full-epilogue schedule, layout and argument fields occur in 66 distinct HSS/HHS source rows across DepthU32, 64 and 128. There are 22 rows per depth. The table counts rows across both C/D formats and all proven or screened read-width combinations.

| Macro tile | Screened rows | Newly admitted |
| --- | ---: | ---: |
| 16×16 | 24 | 8 |
| 32×16 | 12 | 0 |
| 64×16 | 12 | 0 |
| 16×64 | 12 | 0 |
| 32×32 | 6 | 0 |

Additional geometry and depth need native ABI and numerical replay. [Source rows and constraints](gfx942-k1-am-bn-scope.tsv)

## Reproduce HHS row 2

Set `GENERATOR` to either LTO build and `CATALOG` to the pinned HHS catalog.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output catalog.s \
  --launch-abi standalone-v3 --solution-index 2
"$GENERATOR" --emit-config k1-16x16-mfma16-hhs-a-m-b-n --target gfx942 --output named.s
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-am-bn f16
```
