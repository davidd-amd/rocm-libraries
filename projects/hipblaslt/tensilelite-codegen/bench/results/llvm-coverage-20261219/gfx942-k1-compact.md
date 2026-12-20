# gfx942 grouped alpha/beta-only launch packet

The two gfx942 FreeSize row-4 solutions reuse the 32×32 grouped MFMA16
builder and the existing compact packet. They use A contiguous along M,
B contiguous along K, 256 workitems, DepthU32, prefetch 2, one split,
and scalar output stores. Their source schedule uses WGM=1, XCC=1,
no stagger, and `SourceSwap: false`.

| Catalog under `aquavanjaram/gfx942/FreeSize` | Named request | C/D storage |
| --- | --- | --- |
| `aquavanjaram_Cijk_Ailk_Bljk_HSS_BH_GG_UserArgs.yaml` | `k1-32x32-mfma16-compact` | FP32 |
| `aquavanjaram_Cijk_Ailk_Bljk_HHS_BH_GG_UserArgs.yaml` | `k1-32x32-mfma16-hhs-compact` | FP16 |

The pinned writer and LLVM images agree on all 22 version-3 launch
fields in the 104-byte segment. The writer's address calculations
confirm an 88-byte packed record after the workgroup table and a
196-byte external record. The existing routing, record loaders,
reduction, and alpha/beta output serve both gfx90a and gfx942.

The four generated images match their original writers on the packed
and external routes in both device LTO modes. Ten CPU cases compare
61,802 output values and 85,488 padding slots per image. They exercise
batched tails, beta, zero alpha, 129 records, WGM=1 prefix selection,
and allocation guards. A shifted A pointer fails the affected
record on each route, and a 124-byte packed stride fails the check. The
writer's vector load crosses the lower edge of the A allocation in the
third packed case. The reference fixture uploads each operand inside
one allocation with 32 bytes of slack on both ends. LLVM passes with
standard allocations. Physical GPU timing is open.

Only index 4 in each of the two 460-row compact source files passes the
selector. Named, catalog, and repeated output match bit for bit through
linking. All 60 comparisons of prior admitted assembly bytes passed
across both LTO modes, covering 24 gfx90a rows and six gfx942 rows in each.

## Reproduce

Use the [same pinned catalog and writer revisions](gfx90a-k1-compact.md).
Catalog paths are relative to `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full`.
Select row 4, preserve the YAML defaults and problem type, and run the
writer on gfx942. Repeat with `TL_ENABLE_LLVM_LTO=OFF` and `ON`.

```sh
"$build/generator-llvm-ordinary" --emit-k1-yaml "$catalog" \
  --output "$out/catalog.s" --launch-abi standalone-v3-104 --solution-index 4
"$build/generator-llvm-ordinary" --emit-config "$request" --target gfx942 \
  --output "$out/named.s"
cmp "$out/catalog.s" "$out/named.s"
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj \
  "$out/catalog.s" -o "$out/catalog.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/catalog.o" -o "$out/catalog.hsaco"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "$out/catalog.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$out/catalog.hsaco" \
  "$symbol" --gfx942-k1-compact "$cd"
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx942-catalog$'
```

Set `cd=f32` for HSS or `cd=f16` for HHS.
[Catalog, original writer, and LLVM artifact hashes](gfx942-k1-compact.tsv)
