# gfx950 grouped v2 operand layout comparison

The FP32-output (HSS) and FP16-output (HHS) profiles reuse one v2 packet decoder and the existing layout-aware scalar staging. K/K keeps A K-contiguous and switches B to K-contiguous. M/N keeps B N-contiguous and switches A to M-contiguous. M/K combines the two alternate axes. In each K/K and M/N image, four packed and external launches check 6,028 exact D values and 2,860 untouched padding slots. In each M/K image, six launches check 7,336 exact D values and 3,494 untouched padding slots. All scenarios compare D and argument-allocation guards, and both device LTO builds match their pinned originals.

| Named profile suffix | Shipped ROCm 7.2.4 solution | Native LDS bytes | Native VGPR / SGPR | LLVM VGPR / SGPR off | LLVM VGPR / SGPR on |
| --- | ---: | ---: | ---: | ---: | ---: |
| `-kk` | 478707 | 6,336 | 59 / 72 | 108 / 74 | 100 / 76 |
| `-mn` | 478704 | 6,656 | 67 / 70 | 108 / 76 | 100 / 76 |
| `-hhs-kk` | 475761 | 6,336 | 55 / 72 | 108 / 74 | 100 / 76 |
| `-hhs-mn` | 475758 | 6,656 | 63 / 70 | 108 / 76 | 100 / 76 |
| `-mk` | 478705 | 6,464 | 64 / 70 | 108 / 74 | 100 / 76 |
| `-hhs-mk` | 475759 | 6,464 | 60 / 70 | 108 / 74 | 100 / 76 |

All generated images match the 29 ordered v2 ELF records of their pinned original. HHS changes the C/D pointee type and retains every field offset. Metadata reports 144 bytes and alignment 8. The shipped raw descriptor size word is zero and the LLVM word is 144. Both preload 11 words at offset zero. LLVM uses 6,528 bytes of LDS for each layout. All eighteen images have zero private bytes and zero spills.
[HSS K/K and M/N results](gfx950-grouped-release-v2-hss-layouts.tsv) · [HHS K/K and M/N results](gfx950-grouped-release-v2-hhs-layouts.tsv) · [M/K results](gfx950-grouped-release-v2-mk.tsv)

The fixtures use a 16×16, wave64 tile, DepthU32, PGR2 and GSU1, WGM1 and XCC1. They cover independent odd A/B pitches and base offsets, active beta and a two-batch 19×17×65 tail. The M/N fixtures keep M and N at least eight and preserve separate operand-allocation slack for the original's vector edge loads. The M/K catalog predicates set min M/N to 8/1 and A/B shift-pointer allowances to 8/0. Its additional records cover the 8×1×32 boundary and a batched 19×17×65 active-beta tail with both pitches odd and both bases shifted independently. The external reserved word stays zero. The LLVM images reject grouped GSU2 and ordinary packets before accessing data, and the alternate-layout fixture fails against each image in both LTO modes. Each named output is repeatable as assembly, object and linked image. The v2 K/N HSS and HHS, the earlier HSS K/K and M/N, and the v3 K0, K1 and 16×16 outputs are byte-identical in both LTO builds. Physical loader acceptance and timing remain unverified.

## Run the focused checks

Configure both device LTO builds with the [v2 HSS build settings](gfx950-grouped-release-v2.md#run-the-focused-checks). The shared runner checks packed and external routes and rejects the invalid requests. For M/K, one negative check supplies K-contiguous A and another supplies N-contiguous B. Set `TL_ROCJITSU_GFX950_K1_RELEASE_V2_LAYOUT_REFERENCE_DIR` to an optional directory containing `gfx950-478707.hsaco`, `gfx950-478704.hsaco`, `gfx950-478705.hsaco`, `gfx950-475761.hsaco`, `gfx950-475758.hsaco`, and `gfx950-475759.hsaco`. Each replay checks the expected SHA and metadata before dispatching its reference. The extraction commands below produce those names.

```bash
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx950-release-v2-(hhs-)?(kk|mn|mk)(-rocjitsu)?$'
```

## Reproduce the direct comparison

Use the [v2 HSS build settings](gfx950-grouped-release-v2.md#run-the-focused-checks). Set `generator` and `runner` to the generator and shared rocJitsu runner paths and `profile` to the gfx950 raw JSON. Rebuild the runner for the named layout modes. Choose a layout and output precision for each generator LTO build.

```bash
rocm=/opt/rocm-7.2.4
layout=mk   # choose kk, mn, or mk
precision=hhs   # choose hss for FP32 C/D, hhs for FP16 C/D
case "$layout" in
  kk) axes=Alik_Bljk ;;
  mn) axes=Ailk_Bjlk ;;
  mk) axes=Ailk_Bljk ;;
  *) exit 2 ;;
esac
case "$precision" in
  hss) type=HS; family=HH_SH; suffix="$layout"; symbol_suffix="$layout" ;;
  hhs) type=HH; family=HH_HH; suffix="hhs-$layout"; symbol_suffix="hhs_$layout" ;;
  *) exit 2 ;;
esac
case "$layout:$precision" in
  kk:hss) row=478707
          bundle_hash=c1de95e6700349374cbf3b07ace7944c0c5015578415a029989d277de69b1ba3
          image_hash=21bedd4d2a30561e5626f6465f5c8c1ac7f4ab05632d4591bf9e855d3551dc0a ;;
  mn:hss) row=478704
          bundle_hash=56d02580a9d332f61707ad2cc5df53deddd458238faccbf15a68ed6b5383bbee
          image_hash=7e3ac856e64c8245ad8864c82267190f1d83f7a319944756c8f12e80e38c769d ;;
  kk:hhs) row=475761
          bundle_hash=efc18314f80d7bc406608671629730e33a2bb1800b82753328ecdb0ccac429d5
          image_hash=6724c983a9c3c48f256a01e55ab13ba3a01a1708426e15b11b32bc0b2af65e20 ;;
  mn:hhs) row=475758
          bundle_hash=6ad2e296aad29b51e73ed3fa4dbe730104ce29c90805bf55af407d6435a084ac
          image_hash=561844364480e39adcd6f5b50344f086aacf32511cc8309c704e5adb80707454 ;;
  mk:hss) row=478705
          bundle_hash=a78806acc71cc6e25198bac094985d702fdc39465d981eaeaf402eb2975a1c49
          image_hash=9e833bd2d992e7c883873865cb48f4a0eac6cfca21db3e03ba636275fe519084 ;;
  mk:hhs) row=475759
          bundle_hash=f9da7eb41fcf7e593edd649ed5df3f584917b8f8956b895bd34aa10c90772990
          image_hash=a397900e522f635a37e269ff8ddfe88659e1f4152263ecc35b4427c649bd8fe6 ;;
esac
co="$rocm/lib/hipblaslt/library/TensileLibrary_${family}_HA_Bias_GG_SAV_UA_Type_${type}_HPA_Contraction_l_${axes}_Cijk_Dijk_gfx950.co"
printf '%s  %s\n' "$bundle_hash" "$co" | sha256sum -c -
"$rocm/lib/llvm/bin/clang-offload-bundler" --unbundle --type=o --targets=hipv4-amdgcn-amd-amdhsa--gfx950 \
  --input="$co" --output="gfx950-$row.hsaco"
printf '%s  %s\n' "$image_hash" "gfx950-$row.hsaco" | sha256sum -c -
reference_symbol=$("$rocm/lib/llvm/bin/llvm-readobj" --notes "gfx950-$row.hsaco" | awk '$1 == ".symbol:" { sub(/\.kd$/, "", $2); print $2 }')
"$generator" --emit-config "k1-gfx950-release-v2-$suffix" --target gfx950 --output "llvm-$layout.s"
"$rocm/lib/llvm/bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "llvm-$layout.s" -o "llvm-$layout.o"
"$rocm/lib/llvm/bin/ld.lld" -shared --no-undefined "llvm-$layout.o" -o "llvm-$layout.hsaco"
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" "gfx950-$row.hsaco" "$reference_symbol" "--gfx950-k1-release-v2-$suffix" > native.txt
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" "llvm-$layout.hsaco" "tensilelite_grouped_release_v2_$symbol_suffix" "--gfx950-k1-release-v2-$suffix" > llvm.txt
cmp native.txt llvm.txt
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" "llvm-$layout.hsaco" "tensilelite_grouped_release_v2_$symbol_suffix" --gfx950-k1-release-v2-guards
```
