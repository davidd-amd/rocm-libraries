# gfx90a grouped K1 with DepthU64

Two original row 126 solutions reuse K1's 32×32 grouped tile,
K-contiguous FP16 inputs, prefetch 2 and one split. They use the
same argument routing, staging and MFMA builders. The C/D storage
type selects the corresponding 144-byte version-3 layout.

```bash
"$generator" --emit-config k1-32x32-mfma16 --target gfx90a \
  --output "$out/k1-hss.s" --operand-layout b-k --depth-u 64
"$generator" --emit-config k1-32x32-mfma16-hhs --target gfx90a \
  --output "$out/k1-hhs.s" --operand-layout b-k --depth-u 64
"$generator" --emit-k1-yaml "$catalog" --output "$out/k1-yaml.s" \
  --solution-index 126 --launch-abi standalone-v3
```

Each YAML selection matches the named and repeated artifacts within
its LTO build. Both LTO builds match the original's 29 argument
fields. The two originals and four LLVM images pass 96 packed and
external CPU launches and detect 24 malformed inputs. Record guards
remain intact in complete grids and seven-workgroup prefixes.

[Original source and writer hashes](next-catalog-writer-abi.tsv)
