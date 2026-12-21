# gfx942 grouped FP8 row 35 device check

**The verify-only HIP path is ready for the exact 304-CU gfx942 profile.** Local checks cover the shared packet, expected FP16 results, guard verification and failure handling. Physical module loading and launch are pending.

Use the pinned native writer image for the selected gfx942 FreeSize HHS row 35. A is contiguous along M and B is contiguous along K. The selected operand uses one-byte FNUZ. The other operand and C/D use FP16. Both arms use the same device addresses, scalar scales and records for each route.

| FP8 operand | Native row 35 UID | LLVM configuration | Verification command |
| --- | --- | --- | --- |
| A | `0uR2vqB5i1xx` | `k1-32x16-mfma16-fp8-a-scaled` | `--gfx942-fp8-a-row35 verify` |
| B | `0uR2vqFqAqhK` | `k1-32x16-mfma16-fp8-b-scaled` | `--gfx942-fp8-b-row35 verify` |

[Pinned A source and CPU proof](gfx942-k1-fp8-a-row35.md) · [Pinned B source and CPU proof](gfx942-k1-fp8-row35-named.md)

## Prepare the images

Use the pinned ROCm 7.2.4 HIP runtime, Clang host and AMD LLVM tools. Set `component` to the component directory, `generator` to one standalone LLVM build executable, `rocm` to the pinned SDK, `host_cxx` to the pinned host Clang, and `native` to the original HSACO for the chosen operand. Set `side=a` to verify FP8 on A or `side=b` to verify FP8 on B. Repeat in a fresh output directory for each side and LTO mode.

```sh
set -euo pipefail
llvm_bin="$rocm/lib/llvm/bin"
side=${side:-b}
case "$side" in
    a) native_sha=a509df6efc2f6d3cf7062bb66dfc258de67545b7f608bed5aea31c3d08312311 ;;
    b) native_sha=25087bbac57ddf6322692a72046df91d22cf5c0414d916e126223c085de867c5 ;;
    *) printf 'Expected side=a or side=b\n' >&2; exit 2 ;;
esac
printf '%s  %s\n' "$native_sha" "$native" | sha256sum -c -
"$generator" --emit-config "k1-32x16-mfma16-fp8-$side-scaled" --target gfx942 --output row35-llvm.s
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj row35-llvm.s -o row35-llvm.o
"$llvm_bin/ld.lld" -shared --no-undefined row35-llvm.o -o row35-llvm.hsaco
"$llvm_bin/llvm-readobj" --notes --hex-dump=.rodata "$native" > native.notes
"$llvm_bin/llvm-readobj" --notes --hex-dump=.rodata row35-llvm.hsaco > llvm.notes
sha256sum "$native" row35-llvm.hsaco > row35-device-images.sha256

symbols=$(PYTHONPATH="$component" python3 -B - "$side" <<'PY'
from pathlib import Path
import sys
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import kernel_descriptor

notes = [Path(path).read_text() for path in ("native.notes", "llvm.notes")]
original, candidate = map(metadata_contract, notes)
assert original["args"] == candidate["args"] and len(original["args"]) == 31
assert original["version"] == candidate["version"] == 3
for elf in (original, candidate):
    fields = elf["kernel"]
    assert fields["kernarg_segment_size"] == "160" and fields["max_flat_workgroup_size"] == "128"
    assert fields["kernarg_segment_align"] == "8" and fields["wavefront_size"] == "64"
    types = {field["name"]: field["value_type"] for field in elf["args"]}
    fp8_operand = sys.argv[1].upper()
    assert all(types[matrix] == ("fp8" if matrix == fp8_operand else "f16") for matrix in ("A", "B", "C", "D"))
for text, size in zip(notes, (0, 160)):
    descriptor = kernel_descriptor(text)
    assert descriptor["arguments"] == size and descriptor["preload_length"] == 11
    assert descriptor["preload_offset"] == 0
print(original["kernel"]["name"], candidate["kernel"]["name"])
PY
)
read -r native_symbol llvm_symbol <<< "$symbols"

"$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
    -isystem "$rocm/include" "$component/bench/k1-bench.cpp" \
    -L"$rocm/lib" -Wl,-rpath,"$rocm/lib" -lamdhip64 -lhipblaslt -o k1-bench
./k1-bench "--gfx942-fp8-$side-row35" verify "$native" "$native_symbol" \
    row35-llvm.hsaco "$llvm_symbol" 2>&1 | tee row35-device-verify.tsv
test "$(tail -n 1 row35-device-verify.tsv)" = verification_complete
```

The command uses visible HIP device 0 and requires 304 compute units because the fixture uses `0x4c010001`. This check exercises the native raw descriptor kernarg size **0** and the LLVM value **160** using the same fully backed 160-byte host buffer. Both ELF records declare 160 bytes. The raw module loader and symbol lookup happen before launching. The intended success receipt includes two `module_loaded` entries, eight `verified` entries and `verification_complete`.

| Case per record | Groups per launch | FP16 D bits checked per route and arm | Padding | D guards |
| --- | ---: | ---: | ---: | ---: |
| 32×16×64, one batch | 2 | 1,024 | 288 | 32 |
| 40×19×129, two batches | 16 | 3,040 | 672 | 32 |

Packed uses a workgroup prefix, records at stride 140 and scalar pointers at bytes 88/96. External uses stride 196, scalar pointers at 112/120 and a zero reserved word at 164. The same field projection and input values feed raw CPU replay and HIP. Both routes check full D allocations and argument record guards. A failed arm withholds all eight verification receipts. This command accepts only `verify`.

## Local evidence

- Strict host build used the ROCm headers and `-Wall -Wextra -Werror`.
- The HIP mock checked both FP8 sides in both LTO modes. Each pinned image pair produced eight correct mocked launches and rejected ten cases, including wrong target/partition, loader failure in either arm, and late output, allocation guard, record, record guard, launch or synchronization faults. A timing request failed before selecting a device. The mock independently decodes the submitted record and calculates each FP16 D value.
- The shared raw fixture reproduced 64 CPU cases across the four native row 35/258 images and retained LLVM A/B images with device LTO on and off. The 32×16 optional epilogue logs match the prior bytes. Another 20 grouped 64×16 and ordinary FP8 checks matched their saved output logs.
- The 104-byte compact and 144-byte full/release-v2 host launch packets and packed/external records match the previous encoder byte for byte. The combined control SHA-256 is `3d612bca2843a9586e91d86c51c3ca294676439a3a290ee0208720d2844ecf2f`.

[Exact CPU outputs and code-object hashes](gfx942-k1-fp8-epilogue.tsv)
