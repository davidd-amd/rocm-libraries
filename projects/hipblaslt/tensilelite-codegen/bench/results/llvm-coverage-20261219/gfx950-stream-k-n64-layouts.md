# Named gfx950 32×64 Stream-K layouts

Seven additional named LLVM requests generate the verified four-part DepthU128 HSS and BSS profiles. They choose input precision and the contiguous axis of each operand while sharing 32×64 tile geometry, K traversal, four FP32 workspace planes, the ordered fold and FP32 output.

| A contiguous axis | B contiguous axis | HSS row and UID | BSS row and UID |
| --- | --- | --- | --- |
| K | N | 180 · `0uR2gHqlaUIP` · existing control | 180 · `0uR2gHoun4Z3` |
| K | K | 194 · `0uR2gHvBSk5S` | 194 · `0uR2gHsI4Woz` |
| M | K | 180 · `0uR2gHnfJ0GR` | 180 · `0uR2gHlgsENA` |
| M | N | 163 · `0uR2gHkREFfz` | 163 · `0uR2gHivu6oZ` |

Both LTO modes retain all 41 records in the 216-byte argument packet and wave64 with 256 threads. Each image reproduces the earlier CPU-verified assembly and code object. Replays compare 75,177 D values per image with the pinned writer and check all four FP32 planes, markers, tails, active epilogues and malformed launches. [Image hashes and CPU evidence](gfx950-stream-k-n64-native.tsv)

The generated profiles use 6,788 bytes of LDS, 140 VGPRs and zero private memory. LTO off reports zero scalar spills and LTO on reports two. All 116 earlier named assemblies stay byte-identical. Nine four-part catalog selections reproduce the corresponding named image in both LTO modes. GPU timing is pending.

| Operand layout | HSS source index | BSS source index | HHS source index |
| --- | ---: | ---: | ---: |
| K/N | 180 | 180 | 179 |
| M/N | 163 | 163 | — |
| M/K | 180 | 180 | — |
| K/K | 194 | 194 | — |

The K/N HSS writer uses `VectorWidthB: 2` as a local layout and scheduling parameter. The LLVM request uses scalar staging and one FP32 value per workspace component. The selector validates the declared width for each exact source row. Separate CPU fixtures use B leading dimension 69 and, separately, a two-byte B base shift. Each matches the native writer for all 8,710 output cells and 34,840 partials across two batches, with even batch pitch and untouched B, D and workspace guards. The other 206 records in each catalog retain their selection results. The native descriptor size word is zero and LLVM uses 216. The 216-byte ELF metadata, 41 ordered argument fields and preload agree. [HSS receipt](gfx950-stream-k-hss180-yaml.tsv) · [HHS and BSS receipts](gfx950-stream-k-n64-kn-yaml.tsv)


The M/N HSS alignment proof keeps M-contiguous A and N-contiguous B. It uses an odd leading B pitch of 41 and, separately, a two-byte shift of an even-pitch B base. Both cases keep the 11-workgroup schedule, check 22,470 D values and 89,880 FP32 partials, and preserve all guards. The other 185 catalog entries retain their selection results. [M/N HSS receipt](gfx950-stream-k-hss-mn163-yaml.tsv)

The M/K HSS row 180 (UID `0uR2gHnfJ0GR`) uses K-contiguous B and selects the existing 32×64 four-part scalar-workspace request. The CPU fixtures use a B leading pitch of 521 or a two-byte base shift at pitch 520, with the same 18,256-element B batch pitch. Each fixture matched the pinned writer at 22,470 D values and 89,880 FP32 workspace values and kept all allocation and queue guards intact. Both LTOs add one result to the source catalog. The other 207 rows and nine neighboring catalog reports retain their selection results. All 41 ELF argument fields and preload match. The original descriptor records a raw kernarg-size word of zero and the selected LLVM image records 216. [M/K HSS receipt](gfx950-stream-k-hss-mk180-yaml.tsv)

BSS M/N row 163 (UID `0uR2gHivu6oZ`) and BSS M/K row 180 (UID `0uR2gHlgsENA`) use BF16 A/B and FP32 C/D. Each picks its existing 32×64 four-part kernel. The BSS tests reuse the HSS B layout cases, pitches 41/40 for M/N and 521/520 for M/K. Each launch matches the pinned writer at all 22,470 D values, 89,880 FP32 partials and every checked guard. Each source catalog gains exactly its one row. The other 392 entries, ten neighboring catalogs and eight prior named assemblies stay byte-identical under both LTO modes. [BSS M/N and M/K receipt](gfx950-stream-k-bss-mn163-mk180-yaml.tsv)

K/K row 194 has separate HSS and BSS UIDs, `0uR2gHvBSk5S` and `0uR2gHsI4Woz`. Both keep A and B contiguous in K and use the 216-byte launch packet. CPU replay keeps A pitch 520 and checks B pitch 521 and a two-byte B base shift with pitch 520. Both use B batch pitch 18,256. The original and both generated builds agree on every D value, workspace partial and checked guard. Each source catalog gains one row. The other 452 rows and ten neighboring catalogs are identical. [K/K HSS and BSS receipt](gfx950-stream-k-hss-bss-kk194-yaml.tsv)

```bash
out=$(mktemp -d)
"$GENERATOR" --emit-config k0-32x64-sk5-split4-depth128-bss-kn --target gfx950 --output "$out/kernel.s"
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$out/kernel.s" -o "$out/kernel.o"
"$LLVM_BIN/ld.lld" -shared --no-undefined "$out/kernel.o" -o "$out/kernel.hsaco"
symbol=$("$LLVM_BIN/llvm-readobj" --notes "$out/kernel.hsaco" | awk '/^    \.name:/ {print $2; ++count} END {if(count!=1) exit 1}')
TL_ROCJITSU_CHECK_BUFFERS=1 "$RUNNER" "$GFX950_PROFILE" "$out/kernel.hsaco" "$symbol" \
    --gfx950-stream-k-32x64-layout bss kn parts
```
