# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Assemble full gfx1250 kernels and check their launch ABI against the original captures."""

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
    kernel = args.kernel
    kernarg_bytes, workgroup_size = {'k0': (176, 128), 'k1': (144, 32)}[kernel]
    label = f'gfx1250 {kernel.upper()}'
    output = work / f'{kernel}.s'
    repeated = work / 'repeated.s'
    command = [args.program, '--emit-config', kernel, '--target', 'gfx1250', '--output']
    for path in (output, repeated):
        subprocess.run([*command, path], check=True)
    require_equal_bytes(output.read_bytes(), repeated.read_bytes(), f'{label} repeatability')
    instructions = output.read_text()
    if not re.search(r'^\s*v_wmma_f32_16x16x32_f16\s', instructions, re.M):
        raise ValueError(f'{label} assembly is missing the FP16 wave32 WMMA instruction')
    if args.wide_a:
        wide_reads = re.findall(r'^\s*global_load_b128\s.*$', instructions, re.M)
        if len(wide_reads) != 2 or not any('offset:32' in line for line in wide_reads):
            raise ValueError(f'{label} should load both aligned eight-element A fragments')
        if not re.search(r'^\s*global_load_u16\s', instructions, re.M):
            raise ValueError(f'{label} is missing scalar operand loads')

    expected = metadata_contract(assemble(args, args.reference, work / 'original.o'))
    inspection = assemble(args, output, work / f'{kernel}.o', target='gfx1250')
    actual = metadata_contract(inspection)
    verify_object(inspection, expected['kernel']['name'], target='gfx1250')
    if actual['args'] != expected['args'] or actual['version'] != expected['version']:
        raise ValueError(f'{label} argument records or KernArgsVersion differ from the original')
    for field in ('name', 'symbol', 'kernarg_segment_size', 'kernarg_segment_align'):
        if actual['kernel'][field] != expected['kernel'][field]:
            raise ValueError(f'{label} {field} differs from the original')
    for field, value in (('wavefront_size', 32), ('max_flat_workgroup_size', workgroup_size)):
        if int(actual['kernel'][field]) != value:
            raise ValueError(f'unexpected {label} {field}')
    descriptor = kernel_descriptor(inspection)
    for field, value in (('wave32', 1), ('arguments', kernarg_bytes), ('kernarg_pointer', 1),
                         ('lds', 0), ('preload_length', 0), ('workitem_id', 0),
                         ('workgroup_x', 1), ('workgroup_y', 1), ('workgroup_z', 1)):
        if descriptor[field] != value:
            raise ValueError(f'unexpected {label} descriptor {field}')

    if kernel == 'k1':
        return
    yaml = work / 'solution.yaml'
    yaml.write_text(K0_YAML)
    rejected = work / 'rejected.s'
    result = subprocess.run([args.program, '--emit-k0-yaml', yaml, '--target', 'gfx1250',
                             '--output', rejected], capture_output=True)
    if result.returncode == 0 or b'PrefetchGlobalRead 0' not in result.stderr or rejected.exists():
        raise ValueError('gfx1250 K0 must reject LDS prefetch without publishing assembly')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', choices=('k0', 'k1'), required=True)
    parser.add_argument('--wide-a', action='store_true')
    for name in ('program', 'reference', 'llvm-mc', 'llvm-readobj'):
        parser.add_argument('--' + name, required=True, type=Path)
    with TemporaryDirectory(prefix='tensilelite-gfx1250-') as scratch:
        check(parser.parse_args(), Path(scratch))


if __name__ == '__main__':
    main()
