# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify that the typed K0 configuration preserves the accepted assembly."""

import argparse
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp

from artifact_compare import ArtifactSetMismatch, compare_artifact_sets, require_equal_bytes, sha256
from test_k0_composition import (ASSEMBLY, artifact_hashes, prepare_run, read_reference,
                                 verify_llvm_split_count)
from test_k0_exact_parity import source_checkout, stage, verify_mutations


def check_configuration(args, work):
    reference, spans, request = read_reference(args.span_map)
    original = stage(work / 'reference', reference)
    legacy = prepare_run(work, 'legacy', '--emit-k0', args.program)
    selected = work / 'selected'
    selected.mkdir()
    subprocess.run([args.program, '--emit-config', 'k0', '--output', selected / ASSEMBLY],
                   cwd=work, check=True)
    if (selected / ASSEMBLY).is_symlink():
        raise ValueError('expected configuration to create a new assembly file')
    compare_artifact_sets(legacy, selected)
    checked = (selected / ASSEMBLY).read_bytes()
    if args.llvm_split_count:
        verify_llvm_split_count(reference, checked, spans)
        accepted = stage(work / 'accepted-llvm-assembly', checked)
    else:
        compare_artifact_sets(original, selected)
        accepted = original
    if args.previous:
        require_equal_bytes(args.previous.read_bytes(), checked, 'preparation baseline')

    invalid = work / 'invalid'
    invalid.mkdir()
    refused = subprocess.run([args.program, '--emit-config', 'unknown', '--output', invalid / ASSEMBLY],
                             cwd=work, capture_output=True, text=True)
    if refused.returncode != 2 or 'Unsupported configuration: unknown' not in refused.stderr or list(invalid.iterdir()):
        raise ValueError('invalid configuration did not fail before output creation')
    try:
        compare_artifact_sets(original, invalid)
    except ArtifactSetMismatch as error:
        if error.missing != [ASSEMBLY] or error.added:
            raise
    else:
        raise ValueError('missing assembly passed the comparison')
    replacement = 0x20 if checked[0] != 0x20 else 0x0a
    mutations = verify_mutations(accepted, checked, (
        ('changed', bytes([replacement]) + checked[1:], (0, checked[0], replacement)),
    ), work / 'mutations', spans)
    return {'passed': True, 'source_revision': source_checkout(),
            'generator_sha256': sha256(args.program), 'request': request, 'bytes': len(checked),
            'reference_sha256': sha256(original / ASSEMBLY),
            'legacy': artifact_hashes(legacy), 'configured': artifact_hashes(selected),
            'previous_sha256': sha256(args.previous) if args.previous else None,
            'invalid_command_exit': refused.returncode, 'missing_assembly_rejected': True,
            'mutation': mutations['changed']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'span-map', 'output', 'report'):
        parser.add_argument('--' + name, type=lambda path: Path(path).resolve(), required=True)
    parser.add_argument('--previous', type=Path)
    parser.add_argument('--llvm-split-count', action='store_true')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='k0-configuration-', dir=args.output))
    result = check_configuration(args, work)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(result, indent=2) + '\n')
    print(f'Both K0 commands produced the same {result["bytes"]} assembly bytes. Evidence in {work}')


if __name__ == '__main__':
    main()
