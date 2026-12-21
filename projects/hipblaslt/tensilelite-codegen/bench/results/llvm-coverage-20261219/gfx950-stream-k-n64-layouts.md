# Named gfx950 32×64 Stream-K layouts

Seven additional named LLVM requests generate the verified four-part DepthU128 HSS and BSS profiles. They choose input precision and the contiguous axis of each operand while sharing 32×64 tile geometry, K traversal, four FP32 workspace planes, the ordered fold and FP32 output.

| A contiguous axis | B contiguous axis | HSS row and UID | BSS row and UID |
| --- | --- | --- | --- |
| K | N | 180 · `0uR2gHqlaUIP` · existing control | 180 · `0uR2gHoun4Z3` |
| K | K | 194 · `0uR2gHvBSk5S` | 194 · `0uR2gHsI4Woz` |
| M | K | 180 · `0uR2gHnfJ0GR` | 180 · `0uR2gHlgsENA` |
| M | N | 163 · `0uR2gHkREFfz` | 163 · `0uR2gHivu6oZ` |

Both LTO modes retain all 41 records in the 216-byte argument packet and wave64 with 256 threads. Each image reproduces the earlier CPU-verified assembly and code object. Replays compare 75,177 D values per image with the pinned writer and check all four FP32 planes, markers, tails, active epilogues and malformed launches. [Image hashes and CPU evidence](gfx950-stream-k-n64-native.tsv)

The generated profiles use 6,788 bytes of LDS, 140 VGPRs and zero private memory. LTO off reports zero scalar spills and LTO on reports two. All 116 earlier named assemblies stay byte-identical. These profiles use explicit named selection. GPU timing is pending.

```bash
out=$(mktemp -d)
"$GENERATOR" --emit-config k0-32x64-sk5-split4-depth128-bss-kn --target gfx950 --output "$out/kernel.s"
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$out/kernel.s" -o "$out/kernel.o"
"$LLVM_BIN/ld.lld" -shared --no-undefined "$out/kernel.o" -o "$out/kernel.hsaco"
symbol=$("$LLVM_BIN/llvm-readobj" --notes "$out/kernel.hsaco" | awk '/^    \.name:/ {print $2; ++count} END {if(count!=1) exit 1}')
TL_ROCJITSU_CHECK_BUFFERS=1 "$RUNNER" "$GFX950_PROFILE" "$out/kernel.hsaco" "$symbol" \
    --gfx950-stream-k-32x64-layout bss kn parts
```
