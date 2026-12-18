# gfx1250 K1 grouped WMMA tile comparison

The 32×32 tile ran 40% fewer modeled wave instructions on the nine-record
holdout and 22% fewer on the sparse 129-record case. It ran about twice as
many on the three aligned records and uses 156 VGPRs. Keep 16×16 as the
control when measuring these alternatives on hardware.

| Grouped tile | Holdout workgroups | Holdout wave instructions | Aligned wave instructions | Sparse wave instructions | VGPRs |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16×16 | 116 | 277,129 | 5,800 | 18,177 | 68 |
| 32×16 | 73 | 231,806 | 8,652 | 14,990 | 92 |
| 16×32 | 65 | 203,883 | 13,343 | 19,136 | 122 |
| 32×32 | 41 | 165,054 | 12,152 | 14,283 | 156 |

RocJitsu counted the packed route with direct transposing B loads, PGR1,
AMDGPU O2 and device LTO off. The [full table](profile.tsv) includes the
external route, PGR2 and transposing LDS staging. The toolchain was AMD
LLVM 22.0.0git from ROCm 7.2.4, host Clang 20.1.2 and rocJitsu
revision e87e18890e8f. These are instruction
counts from CPU emulation. Register pressure and workgroup count can
affect device performance.

The functional emulator also reproduced the aligned and skewed K1
fixtures at prefetch 1 and 2 with 2, 4 and 8 configured dispatch workers.
The clocked emulator hit its 2,000,000-tick limit on the 16×16
prefetch-0 control and on the tested wider images. Device timing
remains open.

## What changed

A grouped workgroup is one wave. The configuration selects one or two
16-row fragments and one or two 16-column fragments. K0 and K1 call the
same builders to fetch each unique A and B fragment and accumulate each
pair. With LDS staging, a 32-column K1 tile publishes four 16-byte B
slices per lane. The same builder handles direct transposing B loads,
which use zero LDS. The argument packet stays 144 bytes. The host uses
the image's tile to calculate record starts and the total launch grid.

## CPU verification

All 96 wider-column code objects reproduced their assembly and linked
with the same launch ABI across six staging modes, PGR1/PGR2, O1/O2,
and device LTO on/off. Both launch routes matched CPU GEMM and preserved
output padding on ordinary and mixed-epilogue fixtures. Six of the
wider-column images also passed 48,996 dispatches across both routes,
including every K remainder through six full K blocks, grouped record
boundaries, and partial workgroup grids. Launch receipts include each
image's actual grid and check it against the dimensions from the
manifest. The explicit packet test compares packed starts and external
workgroup totals for the new tile shapes. The packer rejects workgroup
counts that overflow the 32-bit launch field.

For an allocation check, set `TL_ROCJITSU_CHECK_BUFFERS=1` when using the
raw GEMM replay. Every routed global or scalar memory request must fit
in a buffer uploaded by the fixture. A shortened A upload makes the check
fail at the first out-of-bounds request. This checks uploaded allocation
boundaries. The CPU GEMM and padding checks cover the expected outputs
within those buffers.

The rocJitsu race detector reported no register or LDS races across
320 K0 and K1 dispatches, including edge, K-tail and skewed grouped cases.
The final 96 K1 wider-column images also passed both routes on the nine-record
holdout with allocation and race checking enabled (192 dispatches).
Raising the first global wait count in a K0 direct-transpose image
produced a VGPR read hazard in the detector.

## Reproduce

Use the standalone generator built with
`-DTL_LLVM_GFX1250_K1_STAGING=wide-transpose`. From the project directory,
build each shape with the [pinned LLVM tools](../../README.md).

```bash
for shape in 16x16 32x16 16x32 32x32; do
  python3 -B bench/gfx90a-k1.py --target gfx1250 --generator "$gen" \
    --llvm-bin "$llvm_bin" --staging wide-transpose --prefetch 1 --build-only \
    --tile-rows "${shape%x*}" --tile-columns "${shape#*x}" \
    --output "$run_dir/k1-$shape"
done

TL_ROCJITSU_CHECK_BUFFERS=1 python3 -B bench/gfx1250-k1-profile.py \
  --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --rocjitsu-config "$rocjitsu_src/configs/gfx1250_mi455x.json" \
  --profile 16x16 "$run_dir/k1-16x16/verification.json" \
  --profile 32x16 "$run_dir/k1-32x16/verification.json" \
  --profile 16x32 "$run_dir/k1-16x32/verification.json" \
  --profile 32x32 "$run_dir/k1-32x32/verification.json" \
  --baseline 16x16 --output "$run_dir/k1-tiles-profile"
```

To check a dispatch for register and LDS hazards, build rocJitsu's
`rocjitsu_plugin_race_so` target. Add these settings to a copy of the
gfx1250 JSON configuration. Set the sink directory to a new path.

```json
{
  "wait_checking": "on",
  "require_all_plugins": true,
  "plugins": {"race": {}},
  "sinks": {"types": ["file"], "dir": "/tmp/k1-32x32-race"}
}
```

```bash
image="$run_dir/k1-32x32/k1"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "$image.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$rocjitsu_build/gfx1250_gemm_replay" \
  "$race_config" "$image.hsaco" "$symbol" --k1-instruction-profile packed holdout 32x32
rg 'No races detected' /tmp/k1-32x32-race/race.log
```

On a gfx1250 system, run correctness with the generated
`hardware-manifest.json` using `bench/gfx90a-k1.py` and
`--skewed-records`. The runner compares both routes with CPU GEMM
and installed hipBLASLt. Use a separate output directory for timing
with `--rounds 31 --warmups 5`.
