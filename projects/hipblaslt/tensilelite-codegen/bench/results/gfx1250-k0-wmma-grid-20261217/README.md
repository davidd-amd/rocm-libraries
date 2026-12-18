# gfx1250 K0 WMMA tile comparison

The 64×64 tile ran 49% fewer wave instructions than 32×32 for the
aligned 256×256×224 case in rocJitsu. Both executed 1,792 WMMA
instructions. The larger tile needs 159 VGPRs and 4 KiB of LDS,
up from 73 VGPRs and 2 KiB, and launches fewer workgroups.
These differences identify what to measure on a gfx1250 device.

| K0 tile | Workgroups | Wave instructions | Global instructions | LDS instructions | VGPRs | LDS bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 32×32 | 64 | 297,216 | 9,216 | 5,376 | 73 | 2,048 |
| 64×32 | 32 | 201,728 | 7,424 | 2,688 | 98 | 2,048 |
| 32×64 | 32 | 202,624 | 6,528 | 5,376 | 125 | 4,096 |
| 64×64 | 16 | 152,064 | 5,184 | 2,688 | 159 | 4,096 |

The table uses prefetch 1, AMDGPU O2, device LTO off, and
`wide-lds-transpose`. Four wave32s share each workgroup. Each wave
computes up to two output row fragments and two column fragments.
It fetches each A fragment once across both columns and each B
fragment once across both rows. Workgroup dimensions drive the
launch grid. The kernel still accepts the 176-byte K0 argument packet.

The PGR2 64×64 image used 187 VGPRs and ran 151,680 instructions
on the same fixture. With a one-row M edge at 129×64×224, the PGR1
64×64 image executed 336 WMMAs versus 280 in 32×32, but reduced
total instructions from 55,128 to 33,842. The [measurements](profile.tsv)
include both prefetch distances, the M edge and an incomplete K block.

## Correctness

Ninety-six images cover three experimental tile shapes, four staging
modes, both prefetch distances, O1/O2 and device LTO on/off. Each
reproduced its assembly and passed eight CPU GEMM and output-padding
cases in rocJitsu. The cases include odd strides, batches with separate
matrix pointers, short K blocks, M/N edges and alpha zero. The assembly
check tracks the registers left pending by partial waits. Increasing
the first wait count in the 32×64 direct-transpose image deliberately
leaves one B transfer pending and makes the check fail.

The fractional sweep exercised the boundaries immediately below,
at, and above the selected M and N tile sizes. Four images passed
46,656 seeded CPU GEMM and output-padding checks above 4 GiB,
including the masked-A option, both prefetch distances and both
transposing B layouts. Use the same replay command with
`--fractional-grid 64x64` or the selected tile size to repeat it.

The same four tile sizes also passed 3,120 partial-workgroup
dispatches. These cover signed workgroup mapping, XCC interleaving
and batched rectangular grids. The check identifies exactly which D
cells must be written at every dispatch prefix. Run
`--mapping-grid 64x64` with the selected tile to repeat it.

## Split-K workspace

The 96 tile images and six masked-A images passed four additional
workspace fixtures. The checks compare every split plane with the CPU
reference, verify that D and the workspace guards are intact, and run
the original gfx1250 conversion kernel on the generated workspace.
An intentionally shifted workspace pointer makes the guard comparison
fail. The fixtures include both split assignments, a short K tail,
an empty split and batched M/N edges.

```bash
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "$image.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$rocjitsu_build/gfx1250_gemm_replay" \
  "$rocjitsu_src/configs/gfx1250_mi455x.json" "$image.hsaco" "$symbol" \
  --gfx1250-fragment-split 64x64 "$converter"
```

Here `image` is the path to the selected code object without its suffix,
and `converter` is the original linked gfx1250 conversion image.
Use the tile shape recorded in the corresponding manifest.

## Reproduce

From the standalone generator directory, build the images with the
[pinned tools](../../README.md) and compare them against the 32×32
profile using the same B staging and prefetch distance.

```bash
python3 -B bench/gfx90a.py build --target gfx1250 \
  --llvm-bin "$llvm_bin" --llvm-config "$llvm_config" --compiler "$host_cxx" \
  --staging wide-lds-transpose --prefetch 1 --prefetch 2 --lto off \
  --include-gfx1250-wave-fragments --output "$run_dir/k0-wmma-grid"

python3 -B bench/gfx1250-k0-profile.py \
  --manifest "$run_dir/k0-wmma-grid/manifest.json" \
  --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --rocjitsu-config "$rocjitsu_src/configs/gfx1250_mi455x.json" \
  --output "$run_dir/k0-wmma-grid-model"
```
