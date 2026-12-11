"""Compare and assemble the K0 declaration blocks and verify the synthetic ArgType 2 probe."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp

from artifact_compare import ArtifactMismatch, require_equal_bytes


def fingerprint(data):
    return sha256(data).hexdigest()


def find_block(source, start, end):
    first = source.index(start)
    return source[first:source.index(end, first) + len(end)]


def assemble(llvm_mc, source, destination):
    subprocess.run([llvm_mc, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                    "-filetype=obj", "-o", destination, "-"], input=source, check=True)


def check_object(llvm_readobj, obj, symbol):
    text = subprocess.check_output([llvm_readobj, "--file-headers", "--symbols", "--notes", obj])
    for field in (b"EM_AMDGPU", b"EF_AMDGPU_MACH_AMDGCN_GFX950",
                  b"AMDGPU Metadata", symbol + b".kd", b".kernarg_segment_size: 176"):
        if field not in text:
            raise ValueError(f"{obj.name} is missing {field!r}")


def report_mismatch(original, edited, name):
    try:
        require_equal_bytes(original, edited, name)
    except ArtifactMismatch as error:
        return str(error)
    raise ValueError(f"{name} mutation matched the reference")


def main(args):
    symbol = json.loads(args.symbol_input.read_text())["symbol"]
    source = subprocess.check_output([args.program, "--assemble", symbol])
    declarations = {
        "descriptor": find_block(source, b".amdhsa_kernel ", b".end_amdhsa_kernel\n"),
        "metadata": find_block(source, b".amdgpu_metadata\n", b".end_amdgpu_metadata\n"),
    }
    for name, emitted in declarations.items():
        require_equal_bytes(emitted, subprocess.check_output([args.program, f"--{name}", symbol]),
                            f"standalone {name} differs from composed {name}")
    span_map = json.loads(args.span_map.read_text())
    reference = (args.span_map.parent / span_map["reference"]).read_bytes()
    if fingerprint(reference) != span_map["sha256"]:
        raise ValueError("pinned reference hash mismatch")
    owned = [span for span in span_map["spans"] if span["owner"] == "TL-04b"]
    if len(owned) != len(declarations):
        raise ValueError("expected two owned declaration spans")

    args.output.mkdir(parents=True, exist_ok=True)
    output = Path(mkdtemp(prefix="declarations-", dir=args.output))
    results = {}
    for (name, actual), span in zip(declarations.items(), owned, strict=True):
        start, end = span["start_byte"], span["end_byte"]
        expected = reference[start:end]
        require_equal_bytes(expected, actual, name)
        source_start = source.index(actual)
        results[name] = {"reference": [start, end], "generated": [source_start, source_start + len(actual)],
                         "sha256": fingerprint(actual)}

    obj = output / "reference.o"
    assemble(args.llvm_mc, source, obj)
    check_object(args.llvm_readobj, obj, symbol.encode())
    metadata = declarations["metadata"]
    old = b"        .offset:          32\n"
    field = b"      - .name:            A\n        .size:            8\n"
    wrong_offset = metadata.replace(field + old, field + old.replace(b"32", b"40"), 1)
    wrong_spacing = metadata.replace(field + old, field + old.replace(b"32", b" 32"), 1)
    mismatches = {label: report_mismatch(metadata, mutant, label)
                  for label, mutant in (("wrong A byte offset", wrong_offset),
                                        ("formatting only", wrong_spacing))}
    for tag, mutant in (("offset", wrong_offset), ("formatting", wrong_spacing)):
        assemble(args.llvm_mc, source.replace(metadata, mutant, 1), output / f"{tag}-mutation.o")

    external = None
    if args.external_provider is not None:
        external = subprocess.check_output([args.external_provider])
        for literal in (b".amdhsa_kernarg_size 176\n", b".kernarg_segment_size: 176\n", b", 228"):
            if literal not in external:
                raise ValueError(f"ArgType 2 probe is missing {literal!r}")
        obj = output / "external.o"
        assemble(args.llvm_mc, external, obj)
        check_object(args.llvm_readobj, obj, b"external_arguments_probe")
        (output / "external.s").write_bytes(external)

    (output / "reference.s").write_bytes(source)
    (output / "result.json").write_text(json.dumps({
        "symbol": symbol, "spans": results, "negative_checks": mismatches,
        "external_probe_checked": external is not None,
    }, indent=2) + "\n")
    print(f"Exact descriptor and metadata, separately assembled ArgType 2 probe={external is not None}, "
          f"and two rejected text changes at {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, required=True)
    parser.add_argument("--symbol-input", type=Path, required=True)
    parser.add_argument("--span-map", type=Path, required=True)
    parser.add_argument("--llvm-mc", type=Path, required=True)
    parser.add_argument("--llvm-readobj", type=Path, required=True)
    parser.add_argument("--external-provider", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    main(parser.parse_args())
