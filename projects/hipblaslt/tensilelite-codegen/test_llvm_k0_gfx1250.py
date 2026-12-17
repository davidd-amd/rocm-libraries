# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Assemble the full gfx1250 K0 and check its launch ABI against the original K0."""

import argparse
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract, verify_object
from test_llvm_k0_yaml_prefetch import K0_YAML
from test_llvm_ordinary_kernel import assemble, kernel_descriptor


def check(args, work):
    output = work / 'k0.s'
    repeated = work / 'repeated.s'
    command = [args.program, '--emit-config', 'k0', '--target', 'gfx1250', '--output']
    for path in (output, repeated):
        subprocess.run([*command, path], check=True)
    require_equal_bytes(output.read_bytes(), repeated.read_bytes(), 'gfx1250 K0 repeatability')
    if not re.search(r'^\s*v_wmma_f32_16x16x32_f16\s', output.read_text(), re.M):
        raise ValueError('gfx1250 K0 assembly is missing the FP16 wave32 WMMA instruction')

    expected = metadata_contract(assemble(args, args.reference, work / 'original.o'))
    inspection = assemble(args, output, work / 'k0.o', target='gfx1250')
    actual = metadata_contract(inspection)
    verify_object(inspection, expected['kernel']['name'], target='gfx1250')
    if actual['args'] != expected['args'] or actual['version'] != expected['version']:
        raise ValueError('gfx1250 K0 argument records or KernArgsVersion differ from the original')
    for field in ('name', 'symbol', 'kernarg_segment_size', 'kernarg_segment_align'):
        if actual['kernel'][field] != expected['kernel'][field]:
            raise ValueError(f'gfx1250 K0 {field} differs from the original')
    for field, value in (('wavefront_size', 32), ('max_flat_workgroup_size', 128)):
        if int(actual['kernel'][field]) != value:
            raise ValueError(f'unexpected gfx1250 K0 {field}')
    descriptor = kernel_descriptor(inspection)
    for field, value in (('wave32', 1), ('arguments', 176), ('kernarg_pointer', 1),
                         ('lds', 0), ('preload_length', 0), ('workitem_id', 0),
                         ('workgroup_x', 1), ('workgroup_y', 1), ('workgroup_z', 1)):
        if descriptor[field] != value:
            raise ValueError(f'unexpected gfx1250 K0 descriptor {field}')

    yaml = work / 'solution.yaml'
    yaml.write_text(K0_YAML)
    rejected = work / 'rejected.s'
    result = subprocess.run([args.program, '--emit-k0-yaml', yaml, '--target', 'gfx1250',
                             '--output', rejected], capture_output=True)
    if result.returncode == 0 or b'PrefetchGlobalRead 0' not in result.stderr or rejected.exists():
        raise ValueError('gfx1250 K0 must reject LDS prefetch without publishing assembly')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'reference', 'llvm-mc', 'llvm-readobj'):
        parser.add_argument('--' + name, required=True, type=Path)
    with TemporaryDirectory(prefix='tensilelite-gfx1250-') as scratch:
        check(parser.parse_args(), Path(scratch))


if __name__ == '__main__':
    main()
