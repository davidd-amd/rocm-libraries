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


def lds_bytes(staging, kernel='k0'):
    return {'k0': 2048, 'k1': 1024}[kernel] if staging in ('wide-b', 'wide', 'wide-lds-transpose') else 0


def verify_aligned_prefetch(ops, prefetch, b_slices, barriers, *, transpose=False, lds_transpose=False, a_fragments=1):
    # Each A fragment needs two reads. The row fragments share B.
    a_load_count = 2 * a_fragments
    group_loads = a_load_count + b_slices
    first_wait = f's_wait_loadcnt 0x{group_loads * prefetch:x}'
    if first_wait not in ops:
        raise ValueError(f'gfx1250 prefetch {prefetch} does not leave younger reads in flight')
    start = ops.index(first_wait)
    entry = max((i for i in range(start) if ops[i].startswith(('.LBB', '; %bb.'))), default=0)
    load_prefixes = ('global_load_b128 ', 'global_load_tr16_b128 ') if transpose else ('global_load_b128 ',)
    issued = [op for op in ops[entry:start] if op.startswith(load_prefixes)]
    if len(issued) != group_loads * (prefetch + 1):
        raise ValueError(f'gfx1250 prefetch {prefetch} did not issue all load groups before the first wait')

    def register_and_offset(op, operand):
        offset = re.search(r'\boffset:(\d+)', op)
        return op.split()[operand].rstrip(','), int(offset[1]) if offset else 0

    def registers(operand):
        match = re.fullmatch(r'v\[(\d+):(\d+)\],?', operand)
        if not match:
            raise ValueError(f'Expected a vector register range, found {operand}')
        return set(range(int(match[1]), int(match[2]) + 1))

    for group in range(prefetch + 1):
        loads = issued[group * group_loads:(group + 1) * group_loads]
        end = next((i for i in range(start, len(ops))
                    if ops[i].startswith('v_wmma_f32_16x16x32_f16 ')), None)
        if end is None:
            raise ValueError(f'gfx1250 prefetch {prefetch} is missing a queued WMMA')
        phase = ops[start:end]
        def positions(prefix):
            return [i for i, op in enumerate(phase) if op.startswith(prefix)]

        waits = positions('s_wait_loadcnt')
        if [phase[i] for i in waits] != [
                f's_wait_loadcnt 0x{group_loads * (prefetch - group):x}']:
            raise ValueError(f'gfx1250 prefetch {prefetch} drained a younger group before WMMA')
        consumers = [end]
        for _ in range(1, a_fragments):
            consumer = next((i for i in range(consumers[-1] + 1, len(ops))
                             if ops[i].startswith(('v_wmma_f32_16x16x32_f16 ', 's_wait_loadcnt'))), None)
            if consumer is None or ops[consumer].startswith('s_wait_loadcnt'):
                raise ValueError('gfx1250 waited for another load group before consuming both row fragments')
            consumers.append(consumer)
        b_used = {ops[i].split()[2] for i in consumers}
        if len(b_used) != 1:
            raise ValueError('gfx1250 row fragments did not share their loaded B operand')
        if a_fragments > 1:
            a_loaded = set().union(*(registers(op.split()[1]) for op in loads[:a_load_count]))
            a_used = set().union(*(registers(ops[i].split()[3]) for i in consumers))
            if a_loaded != a_used:
                raise ValueError('gfx1250 row fragments did not consume all queued A registers')
        if transpose:
            b_loads = [op for op in loads if op.startswith('global_load_tr16_b128 ')]
            b_regs = set().union(*(registers(op.split()[1]) for op in b_loads))
            if len(b_loads) != b_slices or b_regs != registers(ops[end].split()[2]):
                raise ValueError(f'gfx1250 prefetch {prefetch} used the wrong transposed B registers')
            start = consumers[-1] + 1
            continue

        b_fragment = sorted(register_and_offset(op, 1) for op in loads[a_load_count:])
        stores = positions('ds_store_b128 ')
        published = sorted(register_and_offset(phase[i], 2) for i in stores)
        if published != b_fragment:
            raise ValueError(f'gfx1250 prefetch {prefetch} published the wrong B slice for group {group}')
        lds_waits = positions('s_wait_dscnt 0x0')
        reads = positions('ds_load_tr16_b128 ' if lds_transpose else 'ds_load_u16 ')
        if lds_transpose:
            b_read_regs = set().union(*(registers(phase[i].split()[1]) for i in reads))
            if b_read_regs != registers(ops[end].split()[2]):
                raise ValueError(f'gfx1250 prefetch {prefetch} used the wrong B LDS transpose registers')
        barrier_waits = positions('s_barrier_wait -1')
        if (len(lds_waits) != 2 or len(reads) != (2 if lds_transpose else 16) or len(barrier_waits) != barriers
                or not waits[0] < stores[0] <= stores[-1] < lds_waits[0] < reads[0] <= reads[-1] < lds_waits[1]):
            raise ValueError(f'gfx1250 prefetch {prefetch} is missing LDS publication or release')
        if barriers and not (lds_waits[0] < barrier_waits[0] < reads[0] and lds_waits[1] < barrier_waits[1]):
            raise ValueError(f'gfx1250 prefetch {prefetch} did not synchronize after the LDS waits')
        start = consumers[-1] + 1


def verify_staging(instructions, staging, prefetch=0, kernel='k0', *, a_fragments=1):
    ops = [line.strip() for line in instructions.splitlines()]
    wide = [i for i, op in enumerate(ops) if op.startswith('global_load_b128 ')]
    transposed = [i for i, op in enumerate(ops) if op.startswith('global_load_tr16_b128 ')]
    transpose = staging == 'wide-transpose'
    lds_transpose = staging == 'wide-lds-transpose'
    has_a = staging in ('wide-a', 'wide', 'wide-transpose', 'wide-lds-transpose')
    has_b = transpose or lds_bytes(staging, kernel) != 0
    b_slices = (2 if transpose or kernel == 'k1' else 1) if has_b else 0
    barriers_per_tile = 0 if kernel == 'k1' else 2
    load_sites = 1 + prefetch
    if prefetch and has_a and has_b:
        # The aligned path has a group of prefetch+1 tiles and one drain site.
        load_sites += prefetch + 2
    if (len(wide) != load_sites * (2 * a_fragments * has_a + (0 if transpose else b_slices))
            or len(transposed) != (load_sites * b_slices if transpose else 0)):
        raise ValueError(f'gfx1250 {staging} has an unexpected number of 128-bit global loads')
    if has_a and not any('offset:32' in ops[i] for i in wide):
        raise ValueError(f'gfx1250 {staging} is missing the second eight-element A fragment')
    if not any(op.startswith('global_load_u16 ') for op in ops):
        raise ValueError(f'gfx1250 {staging} is missing its scalar fallback')
    if not has_b:
        return
    if transpose:
        if any(op.startswith(('ds_load_', 'ds_store_', 's_barrier_')) for op in ops):
            raise ValueError('Direct transposing B loads require zero LDS staging')
        if prefetch:
            verify_aligned_prefetch(ops, prefetch, b_slices, barriers_per_tile, transpose=True, a_fragments=a_fragments)
        elif not any(op == 's_wait_loadcnt 0x0' for op in ops[transposed[-1] + 1:]):
            raise ValueError('The transposed B fragment is missing a load wait')
        return

    stores = [i for i, op in enumerate(ops) if op.startswith('ds_store_b128 ')]
    read_prefix = 'ds_load_tr16_b128 ' if lds_transpose else 'ds_load_u16 '
    reads = [i for i, op in enumerate(ops) if op.startswith(read_prefix)]
    signals = [i for i, op in enumerate(ops) if op == 's_barrier_signal -1']
    barriers = [i for i, op in enumerate(ops) if op == 's_barrier_wait -1']
    if (len(stores) != b_slices * load_sites or len(reads) != (2 if lds_transpose else 16) * load_sites or
            len(signals) != barriers_per_tile * load_sites or len(barriers) != barriers_per_tile * load_sites):
        raise ValueError(f'gfx1250 {staging} is missing the LDS B tile publication or reuse barrier')
    if prefetch:
        if has_a:
            verify_aligned_prefetch(ops, prefetch, b_slices, barriers_per_tile, lds_transpose=lds_transpose,
                                    a_fragments=a_fragments)
        return
    store, = stores
    if not wide[-1] < store < signals[0] < barriers[0] < reads[0] <= reads[-1] < signals[1] < barriers[1]:
        raise ValueError(f'gfx1250 {staging} does not publish and read its LDS B tile in order')
    if ('s_wait_loadcnt 0x0' not in ops[wide[-1] + 1:store] or
            's_wait_dscnt 0x0' not in ops[store + 1:signals[0]] or
            's_wait_dscnt 0x0' not in ops[reads[-1] + 1:signals[1]]):
        raise ValueError(f'gfx1250 {staging} does not complete each LDS dependency before use')


def check_image(args, work, expected, prefetch, yaml=None, explicit=False, *, a_fragments=1):
    kernel = args.kernel
    kernarg_bytes, workgroup_size = {'k0': (176, 128), 'k1': (144, 32)}[kernel]
    label = f'gfx1250 {kernel.upper()}'
    output = work / f'{kernel}.s'
    repeated = work / 'repeated.s'
    config = 'k0-64x32-wmma32' if a_fragments == 2 else kernel
    request = ['--emit-k0-yaml', yaml] if yaml else ['--emit-config', config]
    command = [args.program, *request, '--target', 'gfx1250', '--output']
    options = ['--prefetch', str(prefetch)] if explicit else []
    for path in (output, repeated):
        subprocess.run([*command, path, *options], check=True)
    require_equal_bytes(output.read_bytes(), repeated.read_bytes(), f'{label} repeatability')
    instructions = output.read_text()
    if not re.search(r'^\s*v_wmma_f32_16x16x32_f16\s', instructions, re.M):
        raise ValueError(f'{label} assembly is missing the FP16 wave32 WMMA instruction')
    staging = 'scalar' if kernel == 'k1' and prefetch == 0 else args.staging
    verify_staging(instructions, staging, prefetch, kernel, a_fragments=a_fragments)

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
                         ('lds', lds_bytes(staging, kernel)), ('preload_length', 0), ('workitem_id', 0),
                         ('workgroup_x', 1), ('workgroup_y', 1), ('workgroup_z', 1)):
        if descriptor[field] != value:
            raise ValueError(f'unexpected {label} descriptor {field}')

    if args.rocjitsu_runner and a_fragments == 1:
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
    outputs = {baseline}
    for mode in (0, 1, 2):
        case = work / f'prefetch-{mode}'
        case.mkdir()
        if args.kernel == 'k1':
            assembly = check_image(args, case, expected, mode, explicit=True)
        else:
            yaml = case / 'solution.yaml'
            yaml.write_text(K0_YAML.replace('PrefetchGlobalRead: 1', f'PrefetchGlobalRead: {mode}'))
            assembly = check_image(args, case, expected, mode, yaml)
        if mode == 0:
            require_equal_bytes(baseline, assembly, 'gfx1250 default and explicit prefetch 0')
        elif assembly in outputs:
            raise ValueError(f'gfx1250 prefetch {mode} did not change the emitted {args.kernel.upper()} kernel')
        else:
            outputs.add(assembly)
    if args.kernel == 'k0':
        for mode in (1, 2):
            case = work / f'64x32-prefetch-{mode}'
            case.mkdir()
            check_image(args, case, expected, mode, explicit=True, a_fragments=2)
        invalid = work / '64x32-no-prefetch.s'
        result = subprocess.run([args.program, '--emit-config', 'k0-64x32-wmma32', '--target', 'gfx1250',
                                 '--output', invalid, '--prefetch', '0'], capture_output=True)
        if result.returncode == 0 or invalid.exists() or b'wave fragments require prefetch' not in result.stderr:
            raise ValueError('gfx1250 64x32 accepted a request without prefetch')
    rejected = work / 'rejected.s'
    if args.kernel == 'k1':
        command = ['--emit-config', 'k1', '--target', 'gfx1250', '--output', rejected, '--prefetch', '3']
        diagnostic = b'K1 --prefetch must be 0, 1, or 2'
    else:
        yaml = work / 'solution.yaml'
        yaml.write_text(K0_YAML.replace('PrefetchGlobalRead: 1', 'PrefetchGlobalRead: 3'))
        command = ['--emit-k0-yaml', yaml, '--target', 'gfx1250', '--output', rejected]
        diagnostic = b'Unsupported K0 PrefetchGlobalRead'
    result = subprocess.run([args.program, *command], capture_output=True)
    if result.returncode == 0 or diagnostic not in result.stderr or rejected.exists():
        raise ValueError(f'gfx1250 {args.kernel.upper()} must reject prefetch 3 without publishing assembly')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', choices=('k0', 'k1'), required=True)
    parser.add_argument('--staging', choices=('scalar', 'wide-a', 'wide-b', 'wide', 'wide-transpose', 'wide-lds-transpose'), default='scalar')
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
