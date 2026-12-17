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


def lds_bytes(staging):
    return 2048 if staging in ('wide-b', 'wide') else 0


def verify_aligned_prefetch(ops, prefetch):
    # An aligned load group is two A fragments and one B slice per lane.
    first_wait = f's_wait_loadcnt 0x{3 * prefetch:x}'
    if first_wait not in ops:
        raise ValueError(f'gfx1250 prefetch {prefetch} does not leave younger reads in flight')
    start = ops.index(first_wait)
    entry = max((i for i in range(start) if ops[i].startswith(('.LBB', '; %bb.'))), default=0)
    issued = [op.split()[1].rstrip(',') for op in ops[entry:start] if op.startswith('global_load_b128 ')]
    if len(issued) != 3 * (prefetch + 1):
        raise ValueError(f'gfx1250 prefetch {prefetch} did not issue all load groups before publishing to LDS')

    for group, b_slice in enumerate(issued[2::3]):
        end = next((i for i in range(start, len(ops))
                    if ops[i].startswith('v_wmma_f32_16x16x32_f16 ')), None)
        if end is None:
            raise ValueError(f'gfx1250 prefetch {prefetch} is missing a queued WMMA')
        phase = ops[start:end]
        if [op for op in phase if op.startswith('s_wait_loadcnt')] != [
                f's_wait_loadcnt 0x{3 * (prefetch - group):x}']:
            raise ValueError(f'gfx1250 prefetch {prefetch} drained a younger group before WMMA')
        published = [op.split()[-1] for op in phase if op.startswith('ds_store_b128 ')]
        if published != [b_slice]:
            raise ValueError(f'gfx1250 prefetch {prefetch} published the wrong B slice for group {group}')
        if phase.count('s_wait_dscnt 0x0') != 2 or phase.count('s_barrier_wait -1') != 2:
            raise ValueError(f'gfx1250 prefetch {prefetch} is missing LDS publication or release')
        start = end + 1


def verify_staging(instructions, staging, prefetch=0):
    ops = [line.strip() for line in instructions.splitlines()]
    wide = [i for i, op in enumerate(ops) if op.startswith('global_load_b128 ')]
    has_a = staging in ('wide-a', 'wide')
    has_b = lds_bytes(staging) != 0
    load_sites = 1 + prefetch
    if prefetch and has_a and has_b:
        # The aligned path has a group of prefetch+1 tiles and one drain site.
        load_sites += prefetch + 2
    if len(wide) != load_sites * (2 * has_a + has_b):
        raise ValueError(f'gfx1250 {staging} has an unexpected number of 128-bit global loads')
    if has_a and not any('offset:32' in ops[i] for i in wide):
        raise ValueError(f'gfx1250 {staging} is missing the second eight-element A fragment')
    if not any(op.startswith('global_load_u16 ') for op in ops):
        raise ValueError(f'gfx1250 {staging} is missing its scalar fallback')
    if not has_b:
        return

    stores = [i for i, op in enumerate(ops) if op.startswith('ds_store_b128 ')]
    reads = [i for i, op in enumerate(ops) if op.startswith('ds_load_u16 ')]
    signals = [i for i, op in enumerate(ops) if op == 's_barrier_signal -1']
    barriers = [i for i, op in enumerate(ops) if op == 's_barrier_wait -1']
    if (len(stores) != load_sites or len(reads) != 16 * load_sites or
            len(signals) != 2 * load_sites or len(barriers) != 2 * load_sites):
        raise ValueError(f'gfx1250 {staging} is missing the LDS B tile publication or reuse barrier')
    if prefetch:
        if has_a:
            verify_aligned_prefetch(ops, prefetch)
        return
    store, = stores
    if not wide[-1] < store < signals[0] < barriers[0] < reads[0] <= reads[-1] < signals[1] < barriers[1]:
        raise ValueError(f'gfx1250 {staging} does not publish and read its LDS B tile in order')
    if ('s_wait_loadcnt 0x0' not in ops[wide[-1] + 1:store] or
            's_wait_dscnt 0x0' not in ops[store + 1:signals[0]] or
            's_wait_dscnt 0x0' not in ops[reads[-1] + 1:signals[1]]):
        raise ValueError(f'gfx1250 {staging} does not complete each LDS dependency before use')


def check_image(args, work, expected, prefetch, yaml=None):
    kernel = args.kernel
    kernarg_bytes, workgroup_size = {'k0': (176, 128), 'k1': (144, 32)}[kernel]
    label = f'gfx1250 {kernel.upper()}'
    output = work / f'{kernel}.s'
    repeated = work / 'repeated.s'
    request = ['--emit-k0-yaml', yaml] if yaml else ['--emit-config', kernel]
    command = [args.program, *request, '--target', 'gfx1250', '--output']
    for path in (output, repeated):
        subprocess.run([*command, path], check=True)
    require_equal_bytes(output.read_bytes(), repeated.read_bytes(), f'{label} repeatability')
    instructions = output.read_text()
    if not re.search(r'^\s*v_wmma_f32_16x16x32_f16\s', instructions, re.M):
        raise ValueError(f'{label} assembly is missing the FP16 wave32 WMMA instruction')
    verify_staging(instructions, args.staging, prefetch)

    compiled = work / f'{kernel}.o'
    inspection = assemble(args, output, compiled, target='gfx1250')
    repeated_object = repeated.with_suffix('.o')
    assemble(args, repeated, repeated_object, target='gfx1250')
    require_equal_bytes(compiled.read_bytes(), repeated_object.read_bytes(), f'{label} object repeatability')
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
                         ('lds', lds_bytes(args.staging)), ('preload_length', 0), ('workitem_id', 0),
                         ('workgroup_x', 1), ('workgroup_y', 1), ('workgroup_z', 1)):
        if descriptor[field] != value:
            raise ValueError(f'unexpected {label} descriptor {field}')

    if args.rocjitsu_runner:
        image = work / f'{kernel}.hsaco'
        subprocess.run([args.ld_lld, '-shared', '--no-undefined', compiled, '-o', image], check=True)
        command = [args.rocjitsu_runner, args.rocjitsu_config, image, actual['kernel']['name']]
        if kernel == 'k1':
            command.append('--k1')
        elif args.conversion_image:
            command.extend(['--conversion-image', args.conversion_image])
        subprocess.run(command, check=True)
    return output.read_bytes()


def check(args, work):
    expected = metadata_contract(assemble(args, args.reference, work / 'original.o'))
    baseline = check_image(args, work, expected, 0)
    if args.kernel == 'k1':
        return
    outputs = {baseline}
    for mode in (0, 1, 2):
        case = work / f'prefetch-{mode}'
        case.mkdir()
        yaml = case / 'solution.yaml'
        yaml.write_text(K0_YAML.replace('PrefetchGlobalRead: 1', f'PrefetchGlobalRead: {mode}'))
        assembly = check_image(args, case, expected, mode, yaml)
        if mode == 0:
            require_equal_bytes(baseline, assembly, 'gfx1250 default and explicit prefetch 0')
        elif assembly in outputs:
            raise ValueError(f'gfx1250 prefetch {mode} did not change the emitted K0 kernel')
        else:
            outputs.add(assembly)
    yaml = work / 'solution.yaml'
    yaml.write_text(K0_YAML.replace('PrefetchGlobalRead: 1', 'PrefetchGlobalRead: 3'))
    rejected = work / 'rejected.s'
    result = subprocess.run([args.program, '--emit-k0-yaml', yaml, '--target', 'gfx1250',
                             '--output', rejected], capture_output=True)
    if result.returncode == 0 or b'Unsupported K0 PrefetchGlobalRead' not in result.stderr or rejected.exists():
        raise ValueError('gfx1250 K0 must reject prefetch 3 without publishing assembly')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', choices=('k0', 'k1'), required=True)
    parser.add_argument('--staging', choices=('scalar', 'wide-a', 'wide-b', 'wide'), default='scalar')
    for name in ('program', 'reference', 'llvm-mc', 'llvm-readobj'):
        parser.add_argument('--' + name, required=True, type=Path)
    for name in ('rocjitsu-runner', 'rocjitsu-config', 'ld-lld', 'conversion-image'):
        parser.add_argument('--' + name, type=Path)
    args = parser.parse_args()
    replay_inputs = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
    if any(replay_inputs) and not all(replay_inputs):
        parser.error('rocJitsu replay needs the runner, configuration and linker')
    if args.conversion_image and (args.kernel != 'k0' or not args.rocjitsu_runner):
        parser.error('a conversion image requires a K0 replay')
    with TemporaryDirectory(prefix='tensilelite-gfx1250-') as scratch:
        check(args, Path(scratch))


if __name__ == '__main__':
    main()
