# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Assemble full wave32 kernels and check their launch ABI against the original captures."""

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract, verify_object
from test_llvm_k0_yaml_prefetch import K0_YAML
from test_llvm_ordinary_kernel import assemble, kernel_descriptor


def lds_bytes(staging, kernel='k0', *, b_fragments=1):
    return b_fragments * {'k0': 2048, 'k1': 1024}[kernel] if staging in ('wide-b', 'wide', 'wide-lds-transpose') else 0


def verify_wide_column_schedule(ops, start, issued, group_loads, a_load_count, a_fragments, b_fragments,
                                *, transpose, lds_transpose, barriers):
    def range_of(operand):
        match = re.fullmatch(r'v(?:\[(\d+):(\d+)\]|(\d+))', operand.rstrip(','))
        if match is None:
            raise ValueError(f'Expected VGPR or VGPR range, found {operand}')
        if match[3] is not None:
            return {int(match[3])}
        return set(range(int(match[1]), int(match[2]) + 1))

    def address_slice(op, operand_index):
        offset = re.search(r'\boffset:(\d+)', op)
        return op.split()[operand_index].rstrip(','), int(offset[1]) if offset else 0

    def wait(queue, op):
        count = int(op.split()[1], 0)
        return queue[max(len(queue) - count, 0):]

    def ready(regs, queue):
        return all(regs.isdisjoint(pending) for pending in queue)

    wmma_prefix = 'v_wmma_f32_16x16x32_f16 '
    groups = len(issued) // group_loads
    expected_consumers = groups * a_fragments * b_fragments
    starts = ops[start:]
    consumers = [i for i, op in enumerate(starts) if op.startswith(wmma_prefix)]
    if len(consumers) < expected_consumers:
        raise ValueError('gfx1250 prefetch omitted a queued WMMA fragment')
    last = consumers[expected_consumers - 1]
    barrier_count = barriers * groups
    releases = [i for i, op in enumerate(starts) if op == 's_barrier_wait -1']
    if not transpose and barriers:
        if len(releases) < barrier_count:
            raise ValueError('gfx1250 wide columns are missing the B LDS reuse barrier')
        last = max(last, releases[barrier_count - 1])
    phase = starts[:last + 1]

    pending_vmem = [range_of(op.split()[1]) for op in issued]
    pending_lds = []
    lds_generation = {}
    lds_phase = 0
    matrix_operands = []
    stores = []
    reads = 0

    def finish_lds_phase():
        nonlocal lds_phase, reads
        if pending_lds:
            raise ValueError('gfx1250 reused B in LDS before its reads or writes completed')
        if lds_phase % 2:
            if reads != b_fragments * (2 if lds_transpose else 16):
                raise ValueError('gfx1250 did not read each of the queued B columns')
            reads = 0
        else:
            group = lds_phase // 2
            begin = group * group_loads + a_load_count
            expected = sorted(address_slice(load, 1) for load in issued[begin:(group + 1) * group_loads])
            if sorted(stores) != expected:
                raise ValueError('gfx1250 published the wrong B slices for the queued tile')
            stores.clear()
        lds_phase += 1

    for index, op in enumerate(phase):
        words = op.split()
        if op.startswith('s_wait_loadcnt '):
            pending_vmem = wait(pending_vmem, op)
        elif op.startswith('s_wait_dscnt '):
            pending_lds = wait(pending_lds, op)
        elif op.startswith('global_load_'):
            pending_vmem.append(range_of(words[1]))
        elif op.startswith('ds_store_b128 '):
            if not barriers and lds_phase % 2:
                finish_lds_phase()
            if transpose or lds_phase % 2 or not ready(range_of(words[2]), pending_vmem):
                raise ValueError('gfx1250 published a B tile before its global loads completed')
            stores.append(address_slice(op, 2))
            pending_lds.append(set())
        elif op.startswith(('ds_load_tr16_b128 ', 'ds_load_u16 ')):
            if not barriers and lds_phase % 2 == 0:
                finish_lds_phase()
            if transpose or lds_phase % 2 == 0:
                raise ValueError('gfx1250 read B before synchronization of the LDS writes')
            regs = range_of(words[1])
            lds_generation.update((reg, index) for reg in regs)
            pending_lds.append(regs)
            reads += 1
        elif op == 's_barrier_wait -1':
            finish_lds_phase()
        elif op.startswith(wmma_prefix):
            a, b = range_of(words[3]), range_of(words[2])
            if not ready(a | b, pending_vmem + pending_lds):
                raise ValueError('gfx1250 WMMA consumed a pending B or A load')
            b_key = (tuple(lds_generation.get(reg) for reg in sorted(b)) if lds_transpose
                     else tuple(sorted(b)))
            if lds_transpose and None in b_key:
                raise ValueError('gfx1250 WMMA did not read the transposed B fragment from LDS')
            matrix_operands.append((frozenset(a), b_key, frozenset(b), words[1]))

    if not transpose:
        if not barriers and lds_phase % 2:
            finish_lds_phase()
        if lds_phase != 2 * groups:
            raise ValueError('gfx1250 did not publish and drain the expected number of B tiles')
    consumers_per_group = a_fragments * b_fragments
    for group in range(groups):
        begin = group * group_loads
        operands = matrix_operands[group * consumers_per_group:(group + 1) * consumers_per_group]
        a_regs = set().union(*(a for a, _, _, _ in operands))
        expected_a = set().union(*(range_of(load.split()[1]) for load in issued[begin:begin + a_load_count]))
        if a_regs != expected_a or len({acc for _, _, _, acc in operands}) != consumers_per_group:
            raise ValueError('gfx1250 did not reuse the queued A fragments across separate output accumulators')
        if transpose or lds_transpose:
            if (len({a for a, _, _, _ in operands}) != a_fragments
                    or len({b for _, b, _, _ in operands}) != b_fragments
                    or len({(a, b) for a, b, _, _ in operands}) != consumers_per_group):
                raise ValueError('gfx1250 did not consume the expected combinations of A and B fragments')
        if transpose:
            b_regs = set().union(*(b for _, _, b, _ in operands))
            expected_b = set().union(*(range_of(load.split()[1])
                                       for load in issued[begin + a_load_count:(group + 1) * group_loads]))
            if b_regs != expected_b:
                raise ValueError('gfx1250 did not consume all direct transposing reads')


def verify_aligned_prefetch(ops, prefetch, b_slices, barriers, *, transpose=False, lds_transpose=False, a_fragments=1, b_fragments=1):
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

    if b_fragments > 1:
        # LLVM can consume one B column with a partial group wait and read the next later.
        last_load = max(i for i in range(entry, start) if ops[i].startswith(load_prefixes))
        start = next(i for i in range(last_load + 1, start + 1) if ops[i].startswith('s_wait_loadcnt '))
        if any(op.startswith('s_wait_loadcnt ') for op in ops[entry:last_load]):
            raise ValueError('gfx1250 drained global reads before issuing all queued tiles')
        verify_wide_column_schedule(ops, start, issued, group_loads, a_load_count, a_fragments, b_fragments,
                                    transpose=transpose, lds_transpose=lds_transpose, barriers=barriers)
        return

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
        for _ in range(1, a_fragments * b_fragments):
            consumer = next((i for i in range(consumers[-1] + 1, len(ops))
                             if ops[i].startswith(('v_wmma_f32_16x16x32_f16 ', 's_wait_loadcnt'))), None)
            if consumer is None or ops[consumer].startswith('s_wait_loadcnt'):
                raise ValueError('gfx1250 waited for another load group before consuming all matrix fragments')
            consumers.append(consumer)
        operands = {(ops[i].split()[3], ops[i].split()[2]) for i in consumers}
        a_used = {a for a, _ in operands}
        b_used = {b for _, b in operands}
        if (len(a_used), len(b_used), len(operands)) != (a_fragments, b_fragments, len(consumers)):
            raise ValueError('gfx1250 matrix fragments did not reuse A and B as a Cartesian product')
        if len(consumers) > 1:
            a_loaded = set().union(*(registers(op.split()[1]) for op in loads[:a_load_count]))
            if a_loaded != set().union(*(registers(a) for a in a_used)):
                raise ValueError('gfx1250 row fragments did not consume all queued A registers')
        b_operand_registers = set().union(*(registers(b) for b in b_used))
        if transpose:
            b_loads = [op for op in loads if op.startswith('global_load_tr16_b128 ')]
            b_regs = set().union(*(registers(op.split()[1]) for op in b_loads))
            if len(b_loads) != b_slices or b_regs != b_operand_registers:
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
            if b_read_regs != b_operand_registers:
                raise ValueError(f'gfx1250 prefetch {prefetch} used the wrong B LDS transpose registers')
        barrier_waits = positions('s_barrier_wait -1')
        if (len(lds_waits) != 2 or len(reads) != b_fragments * (2 if lds_transpose else 16) or len(barrier_waits) != barriers
                or not waits[0] < stores[0] <= stores[-1] < lds_waits[0] < reads[0] <= reads[-1] < lds_waits[1]):
            raise ValueError(f'gfx1250 prefetch {prefetch} is missing LDS publication or release')
        if barriers and not (lds_waits[0] < barrier_waits[0] < reads[0] and lds_waits[1] < barrier_waits[1]):
            raise ValueError(f'gfx1250 prefetch {prefetch} did not synchronize after the LDS waits')
        start = consumers[-1] + 1


def verify_staging(instructions, staging, prefetch=0, kernel='k0', *, a_fragments=1, b_fragments=1):
    ops = [line.strip() for line in instructions.splitlines()]
    wide = [i for i, op in enumerate(ops) if op.startswith('global_load_b128 ')]
    transposed = [i for i, op in enumerate(ops) if op.startswith('global_load_tr16_b128 ')]
    transpose = staging == 'wide-transpose'
    lds_transpose = staging == 'wide-lds-transpose'
    has_a = staging in ('wide-a', 'wide', 'wide-transpose', 'wide-lds-transpose')
    has_b = transpose or lds_bytes(staging, kernel) != 0
    b_slices = b_fragments * (2 if transpose or kernel == 'k1' else 1) if has_b else 0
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
            verify_aligned_prefetch(ops, prefetch, b_slices, barriers_per_tile, transpose=True, a_fragments=a_fragments, b_fragments=b_fragments)
        elif not any(op == 's_wait_loadcnt 0x0' for op in ops[transposed[-1] + 1:]):
            raise ValueError('The transposed B fragment is missing a load wait')
        return

    stores = [i for i, op in enumerate(ops) if op.startswith('ds_store_b128 ')]
    read_prefix = 'ds_load_tr16_b128 ' if lds_transpose else 'ds_load_u16 '
    reads = [i for i, op in enumerate(ops) if op.startswith(read_prefix)]
    signals = [i for i, op in enumerate(ops) if op == 's_barrier_signal -1']
    barriers = [i for i, op in enumerate(ops) if op == 's_barrier_wait -1']
    if (len(stores) != b_slices * load_sites or len(reads) != b_fragments * (2 if lds_transpose else 16) * load_sites or
            len(signals) != barriers_per_tile * load_sites or len(barriers) != barriers_per_tile * load_sites):
        raise ValueError(f'gfx1250 {staging} is missing the LDS B tile publication or reuse barrier')
    if prefetch:
        if has_a:
            verify_aligned_prefetch(ops, prefetch, b_slices, barriers_per_tile, lds_transpose=lds_transpose,
                                    a_fragments=a_fragments, b_fragments=b_fragments)
        return
    store, = stores
    if not wide[-1] < store < signals[0] < barriers[0] < reads[0] <= reads[-1] < signals[1] < barriers[1]:
        raise ValueError(f'gfx1250 {staging} does not publish and read its LDS B tile in order')
    if ('s_wait_loadcnt 0x0' not in ops[wide[-1] + 1:store] or
            's_wait_dscnt 0x0' not in ops[store + 1:signals[0]] or
            's_wait_dscnt 0x0' not in ops[reads[-1] + 1:signals[1]]):
        raise ValueError(f'gfx1250 {staging} does not complete each LDS dependency before use')


def check_image(args, work, expected, prefetch, yaml=None, explicit=False, *, a_fragments=1, b_fragments=1,
                extra_options=(), one_wave=False, operand_layout='default', device_alpha=False,
                ordinary_row0=False):
    kernel = args.kernel
    kernarg_bytes, workgroup_size = {'k0': (176, 128), 'k1': (144, 32)}[kernel]
    if one_wave:
        workgroup_size = 32
    label = f'{args.target} {kernel.upper()}'
    output = work / f'{kernel}.s'
    repeated = work / 'repeated.s'
    config = kernel
    if one_wave:
        config = 'k0-16x16-depth64-wmma32'
        if device_alpha:
            config += '-kk-device-alpha'
    elif ordinary_row0:
        config = ordinary_row0_name(args)
    elif a_fragments * b_fragments > 1:
        tile = 16 if kernel == 'k1' else 32
        config = f'{kernel}-{tile * a_fragments}x{tile * b_fragments}-wmma32'
    request = ['--emit-k0-yaml', yaml] if yaml else ['--emit-config', config]
    command = [args.program, *request, '--target', args.target, '--output']
    options = ['--prefetch', str(prefetch)] if explicit else []
    if one_wave and operand_layout != 'default':
        options.extend(['--operand-layout', operand_layout])
    for path in (output, repeated):
        subprocess.run([*command, path, *options, *extra_options], check=True)
    require_equal_bytes(output.read_bytes(), repeated.read_bytes(), f'{label} repeatability')
    instructions = output.read_text()
    width = 16 if args.target == 'gfx1100' else 32
    if not re.search(rf'^\s*v_wmma_f32_16x16x{width}_f16\s', instructions, re.M):
        raise ValueError(f'{label} assembly is missing the FP16 wave32 WMMA instruction')
    staging = 'scalar' if one_wave or ordinary_row0 or (kernel == 'k1' and prefetch == 0) else args.staging
    if args.target == 'gfx1250':
        verify_staging(instructions, staging, prefetch, kernel, a_fragments=a_fragments, b_fragments=b_fragments)

    compiled = work / f'{kernel}.o'
    inspection = assemble(args, output, compiled, target=args.target)
    repeated_object = repeated.with_suffix('.o')
    assemble(args, repeated, repeated_object, target=args.target)
    require_equal_bytes(compiled.read_bytes(), repeated_object.read_bytes(), f'{label} object repeatability')
    actual = metadata_contract(inspection)
    verify_object(inspection, expected['kernel']['name'], target=args.target)
    if actual['args'] != expected['args'] or actual['version'] != expected['version']:
        raise ValueError(f'{label} argument records or KernArgsVersion differ from the original')
    for field in ('name', 'symbol', 'kernarg_segment_size', 'kernarg_segment_align'):
        if actual['kernel'][field] != expected['kernel'][field]:
            raise ValueError(f'{label} {field} differs from the original')
    for field, value in (('wavefront_size', 32), ('max_flat_workgroup_size', workgroup_size)):
        if int(actual['kernel'][field]) != value:
            raise ValueError(f'unexpected {label} {field}')
    descriptor = kernel_descriptor(inspection)
    ordinary_dma = ordinary_row0 and args.ordinary_row0_dma
    lds = 49152 if ordinary_dma else lds_bytes(staging, kernel, b_fragments=b_fragments)
    for field, value in (('wave32', 1), ('arguments', kernarg_bytes), ('kernarg_pointer', 1),
                         ('lds', lds), ('preload_length', 0), ('workitem_id', 0),
                         ('workgroup_x', 1), ('workgroup_y', 1), ('workgroup_z', 1)):
        if descriptor[field] != value:
            raise ValueError(f'unexpected {label} descriptor {field}')

    if ordinary_row0:
        publication = ['tensor_load_to_lds', 'tensor_load_to_lds', 's_wait_tensorcnt']
        tensor = re.findall(r'^\s*(tensor_load_to_lds|s_wait_tensorcnt)\s', instructions, re.M)
        if descriptor['scratch'] or (ordinary_dma and
                (not tensor or tensor != publication * (len(tensor) // len(publication)))) or (not ordinary_dma and tensor):
            raise ValueError('gfx1250 ordinary row 0 has unexpected scratch or Tensor DMA publication')
        if args.rocjitsu_runner:
            check_ordinary_row0_replay(args, compiled, repeated_object, actual['kernel']['name'])
    elif args.rocjitsu_runner and a_fragments == 1 and b_fragments == 1:
        image = work / f'{kernel}.hsaco'
        subprocess.run([args.ld_lld, '-shared', '--no-undefined', compiled, '-o', image], check=True)
        command = [args.rocjitsu_runner, args.rocjitsu_config, image, actual['kernel']['name']]
        if one_wave:
            command.extend(['--gfx1250-catalog-row1', operand_layout])
        elif kernel == 'k1':
            command.append('--k1')
        elif args.conversion_image:
            command.extend(['--conversion-image', args.conversion_image])
        subprocess.run(command, check=True)
        if device_alpha:
            for suffix in ('', '-reject'):
                subprocess.run([*command[:4], '--gfx1250-grid-kk-device-alpha' + suffix], check=True)
    return output.read_bytes()


def ordinary_row0_name(args):
    suffixes = {'kn': '', 'mn': '-mn', 'mk': '-mk', 'kk': '-kk-device-alpha'}
    staging = '-tensor-dma' if args.ordinary_row0_dma else ''
    return 'k0-256x128-depth64-wmma32' + suffixes[args.ordinary_row0] + staging


def ordinary_row0_reference(args):
    path = args.ordinary_row0_native
    if not path:
        return None
    digests = {
        'kn': 'a57135a7d2f3044c1256f58b759809b8d60c18ae64fa2f2f2adb5286a30d4a6d',
        'mn': '05626aaa72eb666bbd6b17a3a70b4cb56fc6fdc6f34eb82b830174a795d9034d',
        'mk': '378290bb82b79996d718209a3f8c048091ecee40e230d18a41a579817d0dcb08',
        'kk': 'f698267f4665c1bb9aa65a88f925a875b4cdc88e86cf3efc5d4bbc036c5e35e9',
    }
    if sha256(path.read_bytes()).hexdigest() != digests[args.ordinary_row0]:
        raise ValueError(f'gfx1250 ordinary {args.ordinary_row0.upper()} HSS row 0 requires its pinned writer image')
    notes = subprocess.check_output([args.llvm_readobj, '--notes', path], text=True)
    return metadata_contract(notes)


def check_ordinary_row0_replay(args, compiled, repeated, symbol):
    images = [obj.with_suffix('.hsaco') for obj in (compiled, repeated)]
    for obj, image in zip((compiled, repeated), images, strict=True):
        subprocess.run([args.ld_lld, '-shared', '--no-undefined', obj, '-o', image], check=True)
    require_equal_bytes(images[0].read_bytes(), images[1].read_bytes(), 'gfx1250 ordinary row-0 HSACO repeatability')

    pairs = [(images[0], symbol, args.ordinary_row0_dma)]
    if native := ordinary_row0_reference(args):
        pairs.append((args.ordinary_row0_native, native['kernel']['name'], False))
    fixtures = ['exact', 'full', 'edge', 'zero-alpha', 'zero-beta']
    if args.ordinary_row0_dma:
        fixtures += ['long', 'partial-k', 'odd-a', 'shifted-b']
    operands = {'kn': 'default', 'mn': 'a-free', 'mk': 'a-free-b-k', 'kk': 'b-k'}[args.ordinary_row0]
    dma = ['--gfx1250-ordinary-depth64-tensor-dma']
    if args.ordinary_row0 == 'mn':
        dma.append(operands)
    for image, entry, observed_dma in pairs:
        command = [args.rocjitsu_runner, args.rocjitsu_config, image, entry]
        scalar = ['--gfx1250-catalog-row0', operands]
        mode = dma if observed_dma else scalar
        for fixture in fixtures:
            subprocess.run([*command, *mode, fixture], check=True)
        subprocess.run([*command, *scalar, 'vector'], check=True)
        if args.ordinary_row0 == 'kk':
            for fixture in ('full', 'edge', 'mixed'):
                subprocess.run([*command, '--gfx1250-grid-row0-kk-device-alpha', fixture], check=True)
        if observed_dma:
            subprocess.run([*command, *mode, 'reject'], check=True)
    if args.ordinary_row0 == 'kk':
        subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, images[0], symbol,
                        '--gfx1250-grid-row0-kk-device-alpha-reject'], check=True)


def check_ordinary_row0(args, work):
    expected = metadata_contract(assemble(args, args.reference, work / 'original.o'))
    if native := ordinary_row0_reference(args):
        if native['args'] != expected['args'] or native['version'] != 3 or len(native['args']) != 33:
            raise ValueError('gfx1250 ordinary writer does not match the 33 v3 argument fields')
        for field, value in (('kernarg_segment_size', '176'), ('kernarg_segment_align', '8'),
                             ('max_flat_workgroup_size', '128'), ('wavefront_size', '32')):
            if native['kernel'][field] != value:
                raise ValueError(f'gfx1250 ordinary writer has unexpected {field}')
    check_image(args, work, expected, 2, a_fragments=8, b_fragments=4, ordinary_row0=True)
    layout = {'kn': 'K/N', 'mn': 'M/N', 'mk': 'M/K', 'kk': 'K/K'}[args.ordinary_row0]
    mismatched = {'kn': 'a-free', 'mn': 'a-free-b-k', 'mk': 'a-free', 'kk': 'a-free-b-k'}[args.ordinary_row0]
    other_layout = 'a-free' if args.ordinary_row0 == 'kk' else 'b-k'
    for option in (('--prefetch', '1'), ('--operand-layout', mismatched), ('--operand-layout', other_layout),
                   ('--cd-format', 'f16')):
        rejected = work / 'rejected.s'
        attempt = subprocess.run([args.program, '--emit-config', ordinary_row0_name(args),
                                  '--target', 'gfx1250', '--output', rejected, *option], capture_output=True, text=True)
        if attempt.returncode == 0 or rejected.exists() or f'requires {layout} HSS' not in attempt.stderr:
            raise ValueError(f'gfx1250 ordinary {layout} HSS row 0 accepted {option}')
    if args.ordinary_row0 == 'kk':
        rejected = work / 'rejected_dma.s'
        attempt = subprocess.run([args.program, '--emit-config', ordinary_row0_name(args) + '-tensor-dma',
                                  '--target', 'gfx1250', '--output', rejected], capture_output=True, text=True)
        if attempt.returncode == 0 or rejected.exists() or 'Unsupported' not in attempt.stderr:
            raise ValueError('gfx1250 ordinary K/K HSS row 0 unexpectedly accepted Tensor DMA')


def check_gfx1100(args, work, expected, baseline):
    explicit_work = work / 'prefetch-0'
    explicit_work.mkdir()
    yaml = explicit_work / 'solution.yaml'
    if args.kernel == 'k0':
        yaml.write_text(K0_YAML.replace('PrefetchGlobalRead: 1', 'PrefetchGlobalRead: 0'))
    explicit = check_image(args, explicit_work, expected, 0, yaml if args.kernel == 'k0' else None,
                           explicit=args.kernel == 'k1')
    require_equal_bytes(baseline, explicit, 'gfx1100 default and explicit prefetch 0')

    outputs = {baseline}
    for layout in ('a-free', 'b-k', 'a-free-b-k'):
        case = work / layout
        case.mkdir()
        candidate = check_image(args, case, expected, 0, extra_options=['--operand-layout', layout])
        if candidate in outputs:
            raise ValueError(f'gfx1100 {args.kernel.upper()} did not apply operand layout {layout}')
        outputs.add(candidate)

    rejected = work / 'rejected.s'
    if args.kernel == 'k0':
        yaml.write_text(K0_YAML)
        request = ['--emit-k0-yaml', yaml]
        options = []
    else:
        request = ['--emit-config', 'k1']
        options = ['--prefetch', '1']
    result = subprocess.run([args.program, *request, '--target', 'gfx1100', '--output', rejected, *options],
                            capture_output=True)
    if result.returncode == 0 or rejected.exists() or b'gfx1100 requires PrefetchGlobalRead 0' not in result.stderr:
        raise ValueError(f'gfx1100 {args.kernel.upper()} accepted prefetch 1')


def check(args, work):
    expected = metadata_contract(assemble(args, args.reference, work / 'original.o'))
    baseline = check_image(args, work, expected, 0)
    if args.target == 'gfx1100':
        check_gfx1100(args, work, expected, baseline)
        return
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
        for layout in ('default', 'a-free', 'a-free-b-k', 'b-k'):
            case = work / f'16x16-depth64-{layout}'
            case.mkdir()
            check_image(args, case, expected, 2, explicit=True, one_wave=True, operand_layout=layout)
        device_alpha = work / '16x16-depth64-kk-device-alpha'
        device_alpha.mkdir()
        check_image(args, device_alpha, expected, 2, explicit=True, one_wave=True, operand_layout='b-k',
                    device_alpha=True)
        invalid_one_wave = work / '16x16-depth64-rejected.s'
        for flags in (('--prefetch', '1'), ('--cd-format', 'f16'), ('--cd-format', 'bf16')):
            result = subprocess.run([args.program, '--emit-config', 'k0-16x16-depth64-wmma32', '--target', 'gfx1250',
                                     '--output', invalid_one_wave, *flags], capture_output=True)
            if (result.returncode == 0 or invalid_one_wave.exists() or
                    b'DepthU64 requires prefetch 2' not in result.stderr):
                raise ValueError(f'gfx1250 16x16 DepthU64 accepted {flags}')
        for a, b in ((2, 1), (1, 2), (2, 2)):
            for mode in (1, 2):
                case = work / f'{32 * a}x{32 * b}-prefetch-{mode}'
                case.mkdir()
                check_image(args, case, expected, mode, explicit=True, a_fragments=a, b_fragments=b)
        invalid = work / '64x32-no-prefetch.s'
        result = subprocess.run([args.program, '--emit-config', 'k0-64x32-wmma32', '--target', 'gfx1250',
                                 '--output', invalid, '--prefetch', '0'], capture_output=True)
        if result.returncode == 0 or invalid.exists() or b'wave fragments require prefetch' not in result.stderr:
            raise ValueError('gfx1250 64x32 accepted a request without prefetch')
    if args.kernel == 'k1':
        for a, b in ((2, 1), (1, 2), (2, 2)):
            for mode in (1, 2):
                case = work / f'{16 * a}x{16 * b}-prefetch-{mode}'
                case.mkdir()
                check_image(args, case, expected, mode, explicit=True, a_fragments=a, b_fragments=b)
        invalid = work / '32x16-no-prefetch.s'
        result = subprocess.run([args.program, '--emit-config', 'k1-32x16-wmma32', '--target', 'gfx1250',
                                 '--output', invalid, '--prefetch', '0'], capture_output=True)
        if result.returncode == 0 or invalid.exists() or b'wave fragments require prefetch' not in result.stderr:
            raise ValueError('gfx1250 K1 32x16 accepted a request without prefetch')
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


def tensor_overlap_faults(assembly):
    # Scope faults to the trailing wait and the two copies that precede the eight WMMA instructions.
    wmma = list(re.finditer(r'^\tv_wmma_f32[^\n]*\n', assembly, re.M))[-8:]
    if len(wmma) != 8:
        raise ValueError('The Tensor DMA loop does not consume eight WMMA slices')
    pending = assembly[wmma[-1].end():]
    wait = re.search(r'^\ts_wait_tensorcnt 0x0[^\n]*\n', pending, re.M)
    issued = list(re.finditer(r'^\ttensor_load_to_lds s\[(\d+):\d+\][^\n]*\n', assembly[:wmma[0].start()], re.M))[-2:]
    if not wait or len(issued) != 2:
        raise ValueError('The Tensor DMA loop has no deferred wait or upcoming pair')
    begin, end = wmma[-1].end() + wait.start(), wmma[-1].end() + wait.end()
    if 's_wait_tensorcnt' in assembly[issued[0].start():begin] or 'v_readfirstlane_b32' not in pending[:wait.start()]:
        raise ValueError('Tensor DMA must wait for the next pair after WMMA using a wave-uniform decision')
    yield 'missing-wait', assembly[:begin] + assembly[end:], 'lds-race'

    branch = re.match(r'\ts_branch (\.LBB[0-9_]+)', assembly[end:])
    start = re.search('^' + re.escape(branch[1]) + ':', assembly, re.M).start() if branch else end
    barrier = re.search(r'^\ts_barrier_signal -1[^\n]*\n\ts_barrier_wait -1[^\n]*\n', assembly[start:start+500], re.M)
    if not barrier:
        raise ValueError('The Tensor DMA loop has no workgroup publication following its wait')
    yield 'missing-publication', assembly[:start+barrier.start()] + assembly[start+barrier.end():], 'lds-race'

    first = issued[0]
    source = int(first[1]) + 2
    wrong_source = assembly[:first.start()] + f'\ts_xor_b32 s{source}, s{source}, 2\n' + assembly[first.start():]
    yield 'wrong-address', wrong_source, 'invalid-address'
    changed = assembly
    for issue in reversed(issued):
        lds = int(issue[1]) + 1
        changed = changed[:issue.start()] + f'\ts_xor_b32 s{lds}, s{lds}, 0x8000\n' + changed[issue.start():]
    yield 'overwrite-consumer-bank', changed, 'lds-race'


def check_tensor_overlap(args, work, asm, image, symbol, operand_layout):
    work.mkdir()
    profile = json.loads(args.rocjitsu_config.read_text())
    profile.update(wait_checking='on', require_all_plugins=True, plugins={'race': {}})
    env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS='1')

    def replay(path, route, name, arguments, failure=None):
        case = work / f'overlap-{route}-{name}'
        case.mkdir()
        config = case / 'profile.json'
        config.write_text(json.dumps(dict(profile, sinks={'types': ['file'], 'dir': str(case)})))
        result = subprocess.run([args.rocjitsu_runner, config, path, symbol, *arguments],
                                capture_output=True, text=True, check=False, env=env)
        race_log = case / 'race.log'
        report = race_log.read_text() if race_log.exists() else ''
        if failure == 'lds-race':
            passed = result.returncode != 0 and 'Race on LDS byte' in report
        elif failure == 'invalid-address':
            diagnostic = any(message in result.stderr for message in (
                'grouped GEMM or padding mismatch', 'tensor panel footprint', 'outside uploaded buffers'))
            passed = result.returncode != 0 and diagnostic and 'No races detected.' in report
        else:
            passed = result.returncode == 0 and 'No races detected.' in report
        if not passed:
            raise ValueError(f'{case.name} replay did not meet its expected result\n{result.stdout}{result.stderr}')
        print(f'{case.name} {result.stdout.strip()}')

    faults = []
    for name, mutation, failure in tensor_overlap_faults(asm.read_text()):
        source = work / f'overlap-{name}.s'
        source.write_text(mutation)
        obj = source.with_suffix('.o')
        replay_image = source.with_suffix('.hsaco')
        assemble(args, source, obj, target='gfx1250')
        subprocess.run([args.ld_lld, '-shared', '--no-undefined', obj, '-o', replay_image], check=True)
        faults.append((name, replay_image, failure))
    for route in ('packed', 'external'):
        throughput = ['--gfx1250-gridbased-throughput', route, 'tensor-pair-double']
        fixtures = ['tensor-pair-double', 'tensor-pair-double-high']
        if operand_layout == 'b-k':
            throughput.append(operand_layout)
            fixtures.append('tensor-pair-double-device')
        replay(image, route, 'throughput', throughput)
        for fixture in fixtures:
            replay(image, route, fixture, ['--gfx1250-gridbased-grouped', operand_layout, 'f32', route, fixture])
        if operand_layout == 'default':
            replay(image, route, 'k-tail', ['--gfx1250-gridbased-depth-holdouts', route, 'k-tail'])
        for name, replay_image, failure in faults:
            replay(replay_image, route, name, throughput, failure=failure)


def check_gridbased_row0(args, work, expected, layout='kn', half_cd=False, native_image=None):
    precision = 'hhs' if half_cd else 'hss'
    name = f'k1-gfx1250-gridbased-{layout}-256x128-{precision}'
    products = [work / f'{name}{suffix}.s' for suffix in ('', '-repeat')]
    for product in products:
        subprocess.run([args.program, '--emit-config', name, '--target', 'gfx1250', '--output', product],
                       check=True)
    first, second = products
    require_equal_bytes(first.read_bytes(), second.read_bytes(), f'{name} assembly repeatability')

    asm = first.read_text()
    if not re.search(r'^\s*v_wmma_f32_16x16x32_f16\s', asm, re.M):
        raise ValueError(f'{name} did not emit FP16 WMMA')
    tensor = re.findall(r'^\s*(tensor_load_to_lds|s_wait_tensorcnt)\s', asm, re.M)
    publication = ['tensor_load_to_lds', 'tensor_load_to_lds', 's_wait_tensorcnt']
    if args.row0_tensor_dma and (not tensor or tensor != publication * (len(tensor) // len(publication))):
        raise ValueError(f'{name} did not publish both operand panels before consuming them')
    if not args.row0_tensor_dma and tensor:
        raise ValueError(f'{name} emitted Tensor DMA without selecting it')
    wide_load = bool(re.search(r'^\s*global_load_b128\s', asm, re.M))
    wide_store = bool(re.search(r'^\s*global_store_b128\s', asm, re.M))
    if not half_cd and (wide_load != args.row0_vector_output or wide_store != args.row0_vector_output):
        raise ValueError(f'{name} has unexpected 128-bit C/D generation')

    first_obj, second_obj = (product.with_suffix('.o') for product in products)
    abi = metadata_contract(assemble(args, first, first_obj, target='gfx1250'))
    assemble(args, second, second_obj, target='gfx1250')
    require_equal_bytes(first_obj.read_bytes(), second_obj.read_bytes(), f'{name} object repeatability')
    expected_args = [dict(field, value_type='f16') if half_cd and field['name'] in ('D', 'C') else field
                     for field in expected['args']]
    if abi['args'] != expected_args or abi['version'] != expected['version']:
        raise ValueError(f'{name} did not preserve the 29-field grouped v3 packet')
    for field, value in (('kernarg_segment_size', '144'), ('kernarg_segment_align', '8'),
                         ('max_flat_workgroup_size', '128'), ('wavefront_size', '32'),
                         ('group_segment_fixed_size', '98304' if args.row0_tensor_dma else '0')):
        if abi['kernel'][field] != value:
            raise ValueError(f'{name} has unexpected {field}')
    if args.rocjitsu_runner:
        first_img, second_img = (product.with_suffix('.hsaco') for product in products)
        for obj, image in ((first_obj, first_img), (second_obj, second_img)):
            subprocess.run([args.ld_lld, '-shared', '--no-undefined', obj, '-o', image], check=True)
        require_equal_bytes(first_img.read_bytes(), second_img.read_bytes(), f'{name} linked repeatability')
        fixtures = ['aligned', 'edge', 'mixed']
        if args.row0_vector_output:
            fixtures += ['aligned-cd', 'shifted-cd', 'mixed-cd', 'no-c']
        for route in ('packed', 'external'):
            if half_cd:
                images = [('llvm', first_img, abi['kernel']['name'])]
                if native_image:
                    images.append(('native', native_image, expected['kernel']['name']))
                for role, image, symbol in images:
                    for fixture in ('full', 'edge', 'odd-a', 'mixed'):
                        subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, image, symbol,
                                        f'--gfx1250-gridbased-{layout}-hhs-row0', route, role, fixture], check=True)
                continue
            if layout == 'kk':
                fixtures_kk = ('inline-full', 'inline-m-edge', 'inline-n-edge', 'inline-zero',
                               'device-full', 'device-m-edge', 'device-n-edge', 'device-odd-a',
                               'device-k129', 'device-k257', 'device-zero')
                for fixture in fixtures_kk:
                    subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, first_img, abi['kernel']['name'],
                                    '--gfx1250-gridbased-row0', route, f'kk-{fixture}', 'composed'], check=True)
                continue
            if layout in ('mn', 'mk'):
                fixture_names = ['full-cd', 'aligned-m-edge-cd', 'odd-a']
                if layout == 'mk':
                    fixture_names.append('aligned-n-edge-cd')
                for fixture in fixture_names:
                    subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, first_img, abi['kernel']['name'],
                                    '--gfx1250-gridbased-row0', route, f'{layout}-{fixture}', 'composed'], check=True)
                continue
            for fixture in fixtures:
                subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, first_img, abi['kernel']['name'],
                                '--gfx1250-gridbased-row0', route, fixture], check=True)
            if args.row0_clipped_spatial:
                arm = 'composed' if args.row0_vector_output else 'clipped'
                for fixture in ('full-cd', 'aligned-n-edge-cd', 'odd-cd', 'edge'):
                    subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, first_img, abi['kernel']['name'],
                                    '--gfx1250-gridbased-row0', route, fixture, arm], check=True)


HHS_ROW0_NATIVE_DIGESTS = {
    'kn': '6b5c43eefc7ec2c099302c29fe178ab0c94eedf66f314a3a5a9d744554d68f5e',
    'mk': '4518760d6c79d6e2a47d5ab7f6fef737a6ed4f32595aa2109c8472427e4686e7',
    'mn': 'f804d7b8eb2735b74fa8f6d6ea077fe6fd6b6006763f2820688ed90737a7b5cb',
    'kk': '5ef3af859a0781f7cc71fdd7d7b2c3a8f130cbbd046fa032bb6656938c263661',
}


def hhs_row0_enabled(args, layout):
    axis_dma = args.hhs_tensor_dma if layout in ('kn', 'kk') else args.m_contiguous_a_tensor_dma
    return axis_dma and args.row0_tensor_dma and args.row0_clipped_spatial


def check_hhs_row0(args, work):
    layout = args.hhs_row0
    native = args.hhs_row0_native
    if native:
        if sha256(native.read_bytes()).hexdigest() != HHS_ROW0_NATIVE_DIGESTS[layout]:
            raise ValueError(f'{layout.upper()} HHS row 0 requires its pinned native image')
        notes = subprocess.run([args.llvm_readobj, '--notes', native], check=True, text=True, capture_output=True).stdout
    else:
        notes = assemble(args, args.reference, work / 'original.o')
    check_gridbased_row0(args, work, metadata_contract(notes), layout=layout, half_cd=True, native_image=native)


def check_gridbased_grouped(args, work):
    expected = metadata_contract(assemble(args, args.reference, work / 'original.o'))
    layouts = {'kn': 'default', 'kk': 'b-k', 'mk': 'a-free-b-k', 'mn': 'a-free'}
    for axes, operand_layout in layouts.items():
        for precision, output_type in (('hss', 'f32'), ('hhs', 'f16')):
            name = f'k1-gfx1250-gridbased-{axes}-{precision}'
            command = [args.program, '--emit-config', name, '--target', 'gfx1250', '--output']
            first, second = (work / f'{name}{suffix}.s' for suffix in ('', '-repeat'))
            for target in (first, second):
                subprocess.run([*command, target], check=True)
            require_equal_bytes(first.read_bytes(), second.read_bytes(), f'{name} assembly repeatability')
            if not re.search(r'^\s*v_wmma_f32_16x16x32_f16\s', first.read_text(), re.M):
                raise ValueError(f'{name} does not emit wave32 FP16 WMMA')
            obj = first.with_suffix('.o')
            notes = assemble(args, first, obj, target='gfx1250')
            repeat_obj = second.with_suffix('.o')
            assemble(args, second, repeat_obj, target='gfx1250')
            require_equal_bytes(obj.read_bytes(), repeat_obj.read_bytes(), f'{name} object repeatability')
            abi = metadata_contract(notes)
            expected_args = [dict(field, value_type=output_type) if field['name'] in ('D', 'C') else field
                             for field in expected['args']]
            if abi['args'] != expected_args or abi['version'] != expected['version']:
                raise ValueError(f'{name} did not preserve the 29-field grouped v3 packet')
            for field, value in (('kernarg_segment_size', '144'), ('kernarg_segment_align', '8'),
                                 ('max_flat_workgroup_size', '128'), ('wavefront_size', '32')):
                if abi['kernel'][field] != value:
                    raise ValueError(f'{name} has unexpected {field}')
            tensor_mode = 'off'
            if precision == 'hss':
                tensor_mode = {'kn': args.tensor_dma, 'kk': args.kk_tensor_dma}.get(axes, 'off')
            elif args.hhs_tensor_dma and axes in ('kn', 'kk'):
                tensor_mode = 'ab-depth-loop'
            if args.m_contiguous_a_tensor_dma and axes in ('mk', 'mn'):
                tensor_mode = 'ab-depth-loop'
            tensor = re.findall(r'^\s*(tensor_load_to_lds|s_wait_tensorcnt)\s', first.read_text(), re.M)
            if tensor_mode == 'off':
                if tensor:
                    raise ValueError(f'{name} unexpectedly emitted Tensor DMA')
            else:
                paired = tensor_mode.startswith('ab-depth')
                lds = {'b-step': '2048', 'b-depth': '16384', 'ab-depth': '32768',
                       'ab-depth-loop': '32768', 'ab-depth-overlap': '65536'}[tensor_mode]
                if abi['kernel']['group_segment_fixed_size'] != lds:
                    raise ValueError(f'{name} {tensor_mode} has the wrong LDS panel size')
                group = ['tensor_load_to_lds'] * (2 if paired else 1) + ['s_wait_tensorcnt']
                if not tensor or tensor != group * (len(tensor) // len(group)):
                    raise ValueError(f'{name} {tensor_mode} did not wait for the complete panel publication')
                if axes == 'kk' and 'ds_load_tr16_b128' in first.read_text():
                    raise ValueError(f'{name} requires the direct K-contiguous LDS reader')
            rejected = work / f'{name}-invalid.s'
            result = subprocess.run([*command, rejected, '--prefetch', '1'], capture_output=True)
            if result.returncode == 0 or rejected.exists() or b'requires' not in result.stderr:
                raise ValueError(f'{name} accepted a request for prefetch 1')
            if args.rocjitsu_runner:
                img = first.with_suffix('.hsaco')
                subprocess.run([args.ld_lld, '-shared', '--no-undefined', obj, '-o', img], check=True)
                if tensor_mode == 'ab-depth-overlap':
                    repeat_image = repeat_obj.with_suffix('.hsaco')
                    subprocess.run([args.ld_lld, '-shared', '--no-undefined', repeat_obj, '-o', repeat_image], check=True)
                    require_equal_bytes(img.read_bytes(), repeat_image.read_bytes(), f'{name} linked repeatability')
                    check_tensor_overlap(args, work / f'{axes}-overlap', first, img, abi['kernel']['name'], operand_layout)
                command = [args.rocjitsu_runner, args.rocjitsu_config, img, abi['kernel']['name'],
                           '--gfx1250-gridbased-grouped', operand_layout, output_type]
                fixtures = ['extended', 'mixed', 'reject']
                if axes == 'kk' and precision == 'hss':
                    fixtures.append('device')
                for route in ('packed', 'external'):
                    for fixture in fixtures:
                        subprocess.run([*command, route, fixture], check=True)
                    hss_spatial = precision == 'hss' and tensor_mode == 'ab-depth-loop' and args.hss_clipped_spatial
                    if hss_spatial:
                        for shape in ('n', 'mn'):
                            subprocess.run([*command[:4], '--gfx1250-tdm-clipped-spatial', route, shape,
                                            'spatial', 'mixed', operand_layout, 'f32'], check=True)
                        if axes == 'kk':
                            for fixture in ('device-alpha', 'device-zero', 'device-null'):
                                subprocess.run([*command[:4], '--gfx1250-tdm-clipped-spatial', route, 'mn',
                                                'spatial', fixture, operand_layout, 'f32'], check=True)
                    if axes == 'kn' and precision == 'hss' and not hss_spatial:
                        for holdout in ('k-tail', 'unaligned-a', 'unaligned-b', 'far-tiles'):
                            if tensor_mode == 'ab-depth-overlap' and holdout == 'k-tail':
                                continue
                            subprocess.run([*command[:4], '--gfx1250-gridbased-depth-holdouts', route, holdout], check=True)
                        if tensor_mode not in ('off', 'ab-depth-overlap'):
                            for fixture in {
                                'b-step': ('tensor-b', 'tensor-high-b'),
                                'b-depth': ('tensor-depth', 'tensor-high-depth'),
                                'ab-depth': ('tensor-pair', 'tensor-pair-high'),
                                'ab-depth-loop': ('tensor-pair', 'tensor-pair-high'),
                            }[tensor_mode]:
                                subprocess.run([*command, route, fixture], check=True)
                        if tensor_mode == 'ab-depth-loop':
                            subprocess.run([*command[:4], '--gfx1250-gridbased-throughput', route, 'tensor-pair'],
                                           check=True)
                    if precision == 'hss' and axes == 'kk' and tensor_mode == 'ab-depth-loop' and not hss_spatial:
                        for fixture in ('tensor-pair', 'tensor-pair-high', 'tensor-pair-device'):
                            subprocess.run([*command, route, fixture], check=True)
                        subprocess.run([*command[:4], '--gfx1250-gridbased-throughput', route, 'tensor-pair', 'b-k'],
                                       check=True)
                    if precision == 'hhs' and tensor_mode == 'ab-depth-loop':
                        spatial = (axes == 'kn' and args.hhs_clipped_spatial) or (
                            axes == 'kk' and args.kk_hhs_clipped_spatial) or (
                            axes in ('mk', 'mn') and args.m_contiguous_a_hhs_clipped_spatial)
                        if spatial:
                            if axes == 'kn':
                                subprocess.run([*command[:4], '--gfx1250-tdm-clipped-k', route, 'real', '--timed-only'],
                                               check=True)
                            orientation = [] if axes == 'kn' else [operand_layout]
                            for shape in ('n', 'mn'):
                                subprocess.run([*command[:4], '--gfx1250-tdm-clipped-spatial', route,
                                                shape, 'spatial', 'mixed', *orientation], check=True)
                            subprocess.run([*command, route, 'hhs-device-mixed'], check=True)
                        else:
                            if axes == 'kn' and args.hhs_clipped_k:
                                subprocess.run([*command[:4], '--gfx1250-tdm-clipped-k', route, 'real'], check=True)
                            for fixture in ('tensor-pair', 'tensor-pair-high', 'tensor-pair-mixed', 'hhs-device-mixed'):
                                subprocess.run([*command, route, fixture], check=True)
                    if precision == 'hss' and axes in ('mk', 'mn') and tensor_mode == 'ab-depth-loop' and not hss_spatial:
                        for fixture in ('tensor-pair', 'tensor-pair-high', 'tensor-pair-mixed', 'm-contiguous-device-mixed'):
                            subprocess.run([*command, route, fixture], check=True)


    check_gridbased_row0(args, work, expected)
    for layout in ('kn', 'mk', 'mn', 'kk'):
        diagnostic = '/'.join(layout.upper())
        if hhs_row0_enabled(args, layout):
            continue
        unexpected = work / f'unconfigured-{layout}-hhs-row0.s'
        result = subprocess.run([args.program, '--emit-config', f'k1-gfx1250-gridbased-{layout}-256x128-hhs',
                                 '--target', 'gfx1250', '--output', unexpected], capture_output=True, text=True)
        if not result.returncode or unexpected.exists() or f'256x128 {diagnostic} HHS requires' not in result.stderr:
            raise ValueError(f'{diagnostic} HHS row 0 should require its DMA, paired 256x128 DMA and clipping')
    for layout, diagnostic in (('mn', 'M/N'), ('mk', 'M/K'), ('kk', 'K/K')):
        if (args.row0_tensor_dma and args.row0_clipped_spatial and args.row0_vector_output
                and (layout != 'kk' or args.row0_kk_device_alpha)):
            check_gridbased_row0(args, work, expected, layout)
        else:
            unexpected = work / f'unconfigured-{layout}.s'
            result = subprocess.run([args.program, '--emit-config', f'k1-gfx1250-gridbased-{layout}-256x128-hss',
                                     '--target', 'gfx1250', '--output', unexpected], capture_output=True, text=True)
            if not result.returncode or unexpected.exists() or f'256x128 {diagnostic} HSS requires' not in result.stderr:
                raise ValueError(f'{diagnostic} row0 should require DMA, spatial clipping and vector output')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--target', choices=('gfx1100', 'gfx1250'), default='gfx1250')
    parser.add_argument('--kernel', choices=('k0', 'k1'), required=True)
    parser.add_argument('--gridbased-grouped', action='store_true')
    ordinary_row0 = parser.add_mutually_exclusive_group()
    ordinary_row0.add_argument('--ordinary-row0', choices=('kn', 'mn', 'mk', 'kk'))
    ordinary_row0.add_argument('--ordinary-kn-row0', action='store_const', const='kn', dest='ordinary_row0')
    dma = parser.add_mutually_exclusive_group()
    dma.add_argument('--ordinary-row0-dma', action='store_true')
    dma.add_argument('--ordinary-kn-row0-dma', action='store_true')
    parser.add_argument('--ordinary-row0-native', '--ordinary-kn-row0-native', type=Path)
    hhs_row0 = parser.add_mutually_exclusive_group()
    hhs_row0.add_argument('--hhs-row0', choices=('kn', 'mk', 'mn', 'kk'))
    hhs_row0.add_argument('--kn-hhs-row0', action='store_const', const='kn', dest='hhs_row0')
    parser.add_argument('--hhs-row0-native', '--kn-hhs-row0-native', type=Path)
    parser.add_argument('--tensor-dma', choices=('off', 'b-step', 'b-depth', 'ab-depth', 'ab-depth-loop', 'ab-depth-overlap'),
                        default='off')
    parser.add_argument('--kk-tensor-dma', choices=('off', 'ab-depth-loop', 'ab-depth-overlap'), default='off')
    parser.add_argument('--hhs-tensor-dma', action='store_true')
    parser.add_argument('--hss-clipped-spatial', action='store_true')
    parser.add_argument('--hhs-clipped-k', action='store_true')
    parser.add_argument('--hhs-clipped-spatial', action='store_true')
    parser.add_argument('--kk-hhs-clipped-spatial', action='store_true')
    parser.add_argument('--m-contiguous-a-tensor-dma', action='store_true')
    parser.add_argument('--m-contiguous-a-hhs-clipped-spatial', action='store_true')
    parser.add_argument('--row0-tensor-dma', action='store_true')
    parser.add_argument('--row0-clipped-spatial', action='store_true')
    parser.add_argument('--row0-vector-output', action='store_true')
    parser.add_argument('--row0-kk-device-alpha', action='store_true')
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
    if args.target == 'gfx1100' and (args.staging != 'scalar' or args.rocjitsu_runner):
        parser.error('gfx1100 requires scalar staging and the standalone ABI check')
    if args.gridbased_grouped and (args.target != 'gfx1250' or args.kernel != 'k1'):
        parser.error('GridBased grouped check requires gfx1250 K1')
    if args.row0_clipped_spatial and not (args.gridbased_grouped and args.row0_tensor_dma and args.staging == 'scalar'):
        parser.error('row0 spatial clipping requires the grouped 256x128 paired Tensor DMA profile')
    if args.hhs_clipped_k and not (args.gridbased_grouped and args.hhs_tensor_dma and args.staging == 'scalar'):
        parser.error('clipped K Tensor DMA checking requires the grouped HHS Tensor DMA profile')
    if args.hhs_clipped_spatial and not args.hhs_clipped_k:
        parser.error('spatially clipped Tensor DMA checking requires clipped K')
    if args.kk_hhs_clipped_spatial and not (args.gridbased_grouped and args.hhs_tensor_dma and args.staging == 'scalar'):
        parser.error('K/K clipped Tensor DMA checking requires the grouped HHS Tensor DMA profile')
    if args.m_contiguous_a_hhs_clipped_spatial and not (args.gridbased_grouped and args.m_contiguous_a_tensor_dma
                                                        and args.staging == 'scalar'):
        parser.error('M-contiguous HHS clipping checking requires the grouped M-contiguous Tensor DMA profile')
    if args.hss_clipped_spatial and not (args.gridbased_grouped and args.staging == 'scalar' and (
            args.tensor_dma == 'ab-depth-loop' or args.kk_tensor_dma == 'ab-depth-loop'
            or args.m_contiguous_a_tensor_dma)):
        parser.error('HSS clipping requires a grouped single-bank paired Tensor DMA profile')
    if (args.tensor_dma != 'off' or args.kk_tensor_dma != 'off') and (not args.gridbased_grouped or args.staging != 'scalar'):
        parser.error('Tensor DMA checking requires the grouped K1 profile with scalar staging')
    if args.hhs_row0 and not (args.gridbased_grouped and hhs_row0_enabled(args, args.hhs_row0)):
        parser.error('HHS row 0 requires its layout DMA, paired 256x128 DMA and clipping')
    if args.hhs_row0_native and not args.hhs_row0:
        parser.error('HHS native image requires the focused row-0 check')
    if args.ordinary_row0 and (args.target != 'gfx1250' or args.kernel != 'k0' or args.conversion_image):
        parser.error('ordinary row 0 requires gfx1250 K0 with no converter')
    if args.ordinary_row0_native and not args.ordinary_row0:
        parser.error('ordinary native image requires the focused row-0 check')
    if args.ordinary_kn_row0_dma:
        if args.ordinary_row0 != 'kn':
            parser.error('ordinary Tensor DMA requires the K/N row-0 check')
        args.ordinary_row0_dma = True
    if args.ordinary_row0_dma and args.ordinary_row0 not in ('kn', 'mn'):
        parser.error('ordinary Tensor DMA requires the K/N or M/N row-0 check')
    with TemporaryDirectory(prefix=f'tensilelite-{args.target}-') as scratch:
        if args.ordinary_row0:
            check_profile = check_ordinary_row0
        else:
            check_profile = check_hhs_row0 if args.hhs_row0 else check_gridbased_grouped if args.gridbased_grouped else check
        check_profile(args, Path(scratch))


if __name__ == '__main__':
    main()
