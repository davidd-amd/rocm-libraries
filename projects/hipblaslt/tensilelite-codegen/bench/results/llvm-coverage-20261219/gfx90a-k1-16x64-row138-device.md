# MI210 correctness check for grouped 16×64 row 138

Compare the exact native writer image with the LLVM image for **one real 16×64 HHS compact kernel**, through both packed and external launches. The HIP runner checks each image against the CPU result before recording success. The local preparation, HIP host mock and code-object CPU replay passed. Physical MI210 results are pending.

| Source contract | Value |
| --- | --- |
| Catalog row and UID | `138`, `0uTnqGnKS5H3` |
| Layout and precision | A and B contiguous along K, FP16 A/B/C/D, FP32 accumulation |
| Kernel | wave64 MFMA16, DepthU64, prefetch 2, 16×64 tile, 256 threads |
| Launch | GSU1, zero stagger, WGM8, XCC1, 104-byte compact packet |
| Grouped record stride | 88 bytes packed, 196 bytes external |
| MI210 mapping word | `0x1a010008` for 104 CUs. The runner computes this from the device. |

The three records cover a full WGM8 stripe and its remainder, asymmetric M/N edges and leading dimensions, K tails including K=195, beta-active output and strided batches. Each launch dispatches 36 groups and compares 23,502 D values, plus D padding and 16-byte guards on both ends. It verifies that the packed or external argument record allocation retains its contents. Both inputs use ordinary allocations.

## Run the verification

The [verification helper](../../mi210-k1-16x64-row138.sh) builds the existing `k1-bench` and both LTO generator modes, verifies pinned input and emitted hashes, compares the native and LLVM launch metadata and then runs all four arm/route combinations for each mode. Run from the ROCm Libraries repository root. Use the visible MI210 HIP device. Set `LLVM_SDK` to the compiler SDK for ROCm 7.2.4. Use `ROCM_PATH` for the HIP runtime installation and set `HIPBLASLT_ROOT` if the development headers and library live elsewhere.

```bash
export ORIGINAL_HSACO=/absolute/path/to/original.hsaco
export LLVM_SDK=/opt/rocm-7.2.4
export ROCM_PATH=/opt/rocm-7.2.4
export CXX=/usr/bin/clang++-20
bash projects/hipblaslt/tensilelite-codegen/bench/mi210-k1-16x64-row138.sh
```

Set `PREPARE_ONLY=1` to stop after both images and the benchmark executable are prepared. Set `GENERATOR_OFF` and `GENERATOR_ON` to existing compatible builds to use their executables. Set `PINNED_CATALOG` to a separately exported catalog if the repository lacks the pinned object. The recipe saves `OFF/verify.tsv` and `ON/verify.tsv` under the printed output directory. Each log needs four `compact_verified` lines. This command is for correctness verification.

## Get the exact native input

Use an existing copy with the checksum below or reconstruct it with the pinned native writer. The required SHA-256 is `c80d3c3f2b516ddd50b565189ebd27323c3fc32688b2944598f079403df23f08`. The checksum identifies the exact native image, and the generator recipe independently verifies the catalog pin.

To rebuild, set `WRITER_TREE` to ROCm Libraries writer revision `72b46468583fbf282b8b207e756133547aefc3ad`. Set `ROCISA_SITE` to the Python environment with the rocisa extension built at `507324fffa540b53e9e2d4da45ddce57742c5417`. Use Python 3.11 with PyYAML. The assembler and linker come from ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. The first command reads the complete catalog at its pinned source revision. The helper keeps the YAML defaults and exact row, generates native assembly, links it and verifies the original checksum.

```bash
repo=$(git rev-parse --show-toplevel)
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
source=aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HHS_BH_GG.yaml
out=$(mktemp -d)
git -C "$repo" show "$pin:$logic/$source" >"$out/catalog.yaml"
writer="$WRITER_TREE/projects/hipblaslt/tensilelite"
llvm="$LLVM_SDK/lib/llvm/bin"
export HIP_PATH="$LLVM_SDK" ROCM_PATH="$LLVM_SDK"
export PATH="$LLVM_SDK/bin:$llvm:$PATH"
export PYTHONPATH="$writer:$writer/Tensile/Tests/unit/characterization/_codegen:$ROCISA_SITE"
export PYTHONDONTWRITEBYTECODE=1 PYTHONHASHSEED=0
helper="$repo/projects/hipblaslt/tensilelite-codegen/bench/rebuild-mi210-row138-native.py"
(cd "$out" && python3.11 "$helper" "$out/catalog.yaml" "$llvm" "$out/native")
export ORIGINAL_HSACO="$out/native/original.hsaco"
```

## Compare with installed hipBLASLt separately

The direct comparison loads the two specified code objects and symbols. The benchmark links against hipBLASLt for its other commands. The existing installed-library mode runs heuristic-selected grouped GEMM with FP32 C/D and T/T operands. To compare this row with installed hipBLASLt, add or select a grouped FP16 A/B/C/D and FP32-accumulate T/N mode with the same three logical inputs, leading dimensions, batch strides, alpha and beta. Use the same CPU reference and output guards. Record the installed library version and revision, algorithm index, solution name, kernel symbol and workspace size. An installed build can establish that it used the exact row only when its deployed catalog selection and code-object identity match the pinned native reference.

## Local receipts

A host mock decoded the HIP dispatch packet and independently computed GEMM from its record bytes. It passed both arms and routes in both LTO preparation runs, and rejected wrong architecture, changed D, a changed D guard and changed argument records. Actual native and LLVM code objects passed bounds-checked rocJitsu replay using the 104-CU mapping word, including a seven-workgroup prefix and a shifted-A control.
