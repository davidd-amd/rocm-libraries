# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the whole-function ordinary LLVM generator's device ABI and repeatability."""

import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import compare_artifact_sets, require_equal_bytes, sha256
from test_k0_composition import descriptor_contract, metadata_contract, verify_object


def assemble(args, source, object_file, *, target='gfx950'):
    subprocess.run([args.llvm_mc, '-triple=amdgcn-amd-amdhsa', f'-mcpu={target}', '-filetype=obj',
                    source, '-o', object_file], check=True)
    return subprocess.check_output([args.llvm_readobj, '--file-headers', '--sections', '--symbols',
                                    '--notes', '--relocations', '--hex-dump=.rodata', object_file],
                                   text=True)


def kernel_descriptor(inspection):
    section = inspection.split("Hex dump of section '.rodata':\n", 1)
    if len(section) != 2:
        raise ValueError('missing ELF kernel descriptor')
    rows = re.findall(r'^0x[0-9a-f]+ ((?:[0-9a-f]{8} ){4})', section[1], re.M)
    raw = bytes.fromhex(''.join(rows))
    if len(raw) != 64:
        raise ValueError('expected a single 64-byte ELF kernel descriptor')
    # LLVM's AMDHSAKernelDescriptor.h defines these offsets and register fields.
    lds, scratch, arguments = struct.unpack_from('<III', raw)
    rsrc3, rsrc1, rsrc2, properties, preload = struct.unpack_from('<IIIHH', raw, 44)
    return {
        'lds': lds,
        'scratch': scratch,
        'arguments': arguments,
        'accum_offset': ((rsrc3 & 0x3f) + 1) * 4,
        'vgpr_capacity': ((rsrc1 & 0x3f) + 1) * 8,
        'sgpr_capacity': (((rsrc1 >> 6) & 0xf) + 1) * 8,
        'user_sgprs': (rsrc2 >> 1) & 0x1f,
        'workgroup_x': (rsrc2 >> 7) & 1,
        'workgroup_y': (rsrc2 >> 8) & 1,
        'workgroup_z': (rsrc2 >> 9) & 1,
        'workitem_id': (rsrc2 >> 11) & 3,
        'kernarg_pointer': (properties >> 3) & 1,
        'wave32': (properties >> 10) & 1,
        'preload_length': preload & 0x7f,
        'preload_offset': preload >> 7,
    }


def verify_abi(args, source, reference, symbol, workgroup, directory, *,
               argument_count=33, kernarg_bytes=176, k1=False, wide_staging=None):
    inspection = assemble(args, source, source.with_suffix('.o'))
    # Assemble the independent capture to compare the metadata actually emitted into ELF.
    original = assemble(args, reference, directory / 'original.o')
    expected = metadata_contract(original)
    actual = metadata_contract(inspection)
    if len(actual['args']) != argument_count or actual['args'] != expected['args']:
        raise ValueError('generated ELF argument records differ from the original layout')
    if actual['version'] != expected['version'] or actual['version'] != 3:
        raise ValueError('ordinary ELF KernArgsVersion differs from the original ABI')
    fields = actual['kernel']
    for field, value in (('kernarg_segment_size', kernarg_bytes), ('kernarg_segment_align', 8),
                         ('max_flat_workgroup_size', workgroup), ('wavefront_size', 64)):
        if int(fields[field]) != value or fields[field] != expected['kernel'][field]:
            raise ValueError(f'ordinary ELF {field} differs from the reference')
    if fields['name'] != symbol or fields['symbol'] != symbol + '.kd':
        raise ValueError('ELF metadata does not name the candidate kernel and its descriptor')
    verify_object(inspection, symbol)

    compiled = kernel_descriptor(inspection)
    original_descriptor = kernel_descriptor(original)
    for field in ('user_sgprs', 'workgroup_x', 'workgroup_y', 'workgroup_z', 'workitem_id', 'kernarg_pointer',
                  'wave32', 'preload_length', 'preload_offset'):
        if compiled[field] != original_descriptor[field]:
            raise ValueError(f'ELF kernel descriptor {field} differs from the original')
    if (compiled['arguments'] != kernarg_bytes or compiled['preload_length'] != 11
            or compiled['preload_offset'] != 0):
        raise ValueError('ELF descriptor does not expose the expected packed size and preload')

    assembly = source.read_text()
    directives = descriptor_contract(assembly, symbol)
    for field, property_name, compiler_directive in (
        ('lds', 'group_segment_fixed_size', '.amdhsa_group_segment_fixed_size'),
        ('scratch', 'private_segment_fixed_size', '.amdhsa_private_segment_fixed_size'),
    ):
        if compiled[field] != int(fields[property_name]) or compiled[field] != directives[compiler_directive]:
            raise ValueError(f'ELF {field} does not match compiler resource declarations')
    if args.lds_pilot:
        if k1:
            verify_lds_sequence(assembly, workgroup, queued=True)
            if compiled['lds'] != 6528 or compiled['lds'] != original_descriptor['lds']:
                raise ValueError('K1 LDS allocation differs from the captured 6,528 bytes')
        else:
            verify_lds_sequence(scalar_staging_assembly(assembly) if wide_staging else assembly, workgroup)
            if wide_staging:
                verify_wide_staging(assembly, mode=1, operand=wide_staging)
            if compiled['lds'] != {256: 12672, 64: 6400}[workgroup]:
                raise ValueError('unexpected pilot LDS allocation')
    vgprs, sgprs, agprs = (int(fields[name]) for name in ('vgpr_count', 'sgpr_count', 'agpr_count'))
    if (vgprs != directives['.amdhsa_next_free_vgpr']
            or compiled['accum_offset'] != directives['.amdhsa_accum_offset']
            or compiled['accum_offset'] + agprs != vgprs
            or not (0 < vgprs <= compiled['vgpr_capacity'])
            or not (0 < sgprs <= compiled['sgpr_capacity'])
            or agprs <= 0):
        raise ValueError('ELF register resources are inconsistent with LLVM lowering')
    if not re.search(r'^\s*v_mfma_f32_16x16x16_f16\s', assembly, re.M):
        raise ValueError('ordinary gfx950 GEMM output has no MFMA instruction')
    return vgprs, sgprs, agprs


WIDE_GLOBAL_LOAD = r'global_load_dwordx2 v\[\d+:\d+\], v\[\d+:\d+\], off'


def scalar_staging_assembly(assembly):
    boundary = re.search(r'^.*; %staging\.wide\s*$', assembly, re.M)
    # Per-module assembly omits LLVM's basic-block names.
    if not boundary:
        boundary = re.search(rf'^\t{WIDE_GLOBAL_LOAD}$', assembly, re.M)
    if not boundary:
        raise ValueError('missing the separate scalar and wide staging paths')
    return assembly[:boundary.start()]


def verify_wide_staging(assembly, mode, *, operand='both'):
    ops = [line.strip() for line in assembly.splitlines()]
    writes = [i for i, op in enumerate(ops) if op.startswith('ds_write_b64 ')]
    if operand != 'both':
        if len(writes) != 2:
            raise ValueError('mixed staging must publish one 64-bit value per K block')
        loads = [op for op in ops if re.fullmatch(WIDE_GLOBAL_LOAD, op)]
        if len(loads) != (3 if mode == 2 else 2):
            raise ValueError('mixed staging must issue one 64-bit global load per staged operand')
        return
    if len(writes) != 4:
        raise ValueError('the wide path must publish two 64-bit values per K block')
    loads = [i for i, op in enumerate(ops[:writes[-1]]) if re.fullmatch(WIDE_GLOBAL_LOAD, op)]
    if len(loads) != (6 if mode == 2 else 4) or sum(i < writes[0] for i in loads) != 2:
        raise ValueError('the wide path must stage one 64-bit global load per matrix')
    barriers = [i for i in range(writes[1] + 1, writes[2]) if ops[i] == 's_barrier']
    if len(barriers) != 2 or 's_waitcnt lgkmcnt(0)' not in ops[writes[1] + 1:barriers[0]]:
        raise ValueError('the wide path must publish and release LDS across all four waves')

    mfmas = [i for i in range(*barriers) if ops[i].startswith('v_mfma_f32_16x16x16_f16 ')]
    if len(mfmas) != 2:
        raise ValueError('the wide path must issue both matrix multiplies')
    for first, mfma in zip((barriers[0], mfmas[0]), mfmas):
        reads = [i for i in range(first, mfma) if ops[i].startswith('ds_read_')]
        if not reads or 's_waitcnt lgkmcnt(0)' not in ops[reads[-1] + 1:mfma]:
            raise ValueError('the wide path must wait for both LDS fragments before each MFMA')

    primed = [i for i in loads if writes[1] < i < barriers[0]]
    fresh = [i for i in loads if barriers[0] < i < mfmas[0]]
    after_mfma = [i for i in loads if barriers[1] < i < writes[2]]
    if (len(primed), len(fresh), len(after_mfma)) != (2 if mode == 2 else 0, 2 if mode else 0,
                                                    0 if mode else 2):
        raise ValueError('the wide path must issue the requested prefetch groups')
    if fresh and any('vmcnt(' in op for op in ops[fresh[0]:mfmas[-1]]):
        raise ValueError('the wide path waits for fresh prefetches before the current MFMA')
    for source, destination, latest in ((loads[:2], writes[:2], loads[1]),
                                        (primed or fresh or after_mfma, writes[2:], loads[-1])):
        fetched = sorted(ops[i].split()[1].rstrip(',') for i in source)
        staged = sorted(ops[i].split(',')[1].split()[0] for i in destination)
        if fetched != staged:
            raise ValueError('the wide path did not publish the expected prefetched register pairs')
        if 's_waitcnt vmcnt(0)' not in ops[latest + 1:destination[-1]]:
            raise ValueError('the wide path published the final operand before its completion wait')


def verify_lds_sequence(assembly, workgroup, *, queued=False):
    # Check prefetch and wait order in the pinned gfx950 builds.
    ops = [line.strip() for line in assembly.splitlines()]
    writes = [i for i, op in enumerate(ops) if op.startswith('ds_write')]
    reads = [i for i, op in enumerate(ops) if op.startswith('ds_read')]
    mfmas = [i for i, op in enumerate(ops) if op.startswith('v_mfma_f32_16x16x16_f16')]
    waits = [i for i, op in enumerate(ops) if op == 's_waitcnt lgkmcnt(0)']
    barriers = [i for i, op in enumerate(ops) if op == 's_barrier']
    if len(mfmas) != 2 or not reads:
        raise ValueError('missing staged LDS to MFMA sequence')
    prologue_writes = [i for i in writes if i < reads[0]]
    next_writes = [i for i in writes if i > mfmas[-1]]
    if not prologue_writes or not next_writes or len(writes) != len(prologue_writes) + len(next_writes):
        raise ValueError('missing initial or next-bank LDS publication')
    for previous, mfma in zip((prologue_writes[-1], mfmas[0]), mfmas):
        dependencies = [i for i in reads if previous < i < mfma]
        if not dependencies or not any(max(dependencies) < i < mfma for i in waits):
            raise ValueError('MFMA is missing the wait for its LDS operands')
    if queued:
        # The one-wave K1 prologue also issues the following tile before MFMA.
        loads = [i for i, op in enumerate(ops) if op.startswith('global_load_')]
        if not any(prologue_writes[-1] < i < reads[0] for i in loads):
            raise ValueError('the queued kernel did not prefetch before reading LDS')
        return

    loads = [i for i, op in enumerate(ops) if op.startswith('global_load_ushort')]
    prefetches = [i for i in loads if prologue_writes[-1] < i < reads[0]]
    if not prefetches:
        raise ValueError('next-block global loads must issue before current LDS reads')
    loaded = [ops[i].split()[1].rstrip(',') for i in prefetches]
    staged = [ops[i].split(',')[1].split()[0] for i in next_writes]
    if sorted(loaded) != sorted(staged):
        raise ValueError('next-bank LDS stores do not consume the prefetched operands')
    vm_waits = [i for i, op in enumerate(ops) if op.startswith('s_waitcnt') and 'vmcnt(' in op]
    if any(prefetches[0] < i < mfmas[-1] for i in vm_waits):
        raise ValueError('the current MFMA path waits for next-block global loads')
    if not any(mfmas[-1] < i < next_writes[0] and ops[i] == 's_waitcnt vmcnt(0)' for i in vm_waits):
        raise ValueError('missing the completion wait for the next-block loads')
    publish = [i for i in waits if prologue_writes[-1] < i < prefetches[0]]
    if not publish:
        raise ValueError('missing completion wait for current LDS writes')
    if workgroup > 64 and (len(barriers) != 2 or
                          not publish[0] < barriers[0] < prefetches[0] or
                          not mfmas[-1] < barriers[1] < next_writes[0]):
        raise ValueError('missing cross-wave publish or release barrier')


def emit(program, request, directory):
    directory.mkdir()
    path = directory / 'kernel.s'
    subprocess.run([program, '--emit-config', request, '--output', path], cwd=directory,
                   env=dict(os.environ, PATH=''), check=True)
    if set(directory.iterdir()) != {path} or path.is_symlink() or not path.stat().st_size:
        raise ValueError(f'{request} did not publish exactly one assembly file')
    return path


def run_checks(args, work):
    def captured_symbol(path):
        return re.search(r'^\s*\.amdhsa_kernel\s+(\S+)', path.read_text(), re.M)[1]

    cases = [('k0', args.reference, captured_symbol(args.reference), 256, 33, 176),
             ('k0-16x16', args.control_reference, 'tensilelite_ordinary_16x16', 64, 33, 176),
             ('k1', args.k1_reference, captured_symbol(args.k1_reference), 64, 29, 144)]
    for request, reference, symbol, workgroup, argument_count, kernarg_bytes in cases:
        case = work / request
        case.mkdir()
        output = emit(args.program, request, case / 'run-0')
        object_file = output.with_suffix('.o')
        resources = verify_abi(args, output, reference, symbol, workgroup, case,
                               argument_count=argument_count, kernarg_bytes=kernarg_bytes,
                               k1=request == 'k1',
                               wide_staging=args.k0_wide_operand if request == 'k0' and args.k0_wide_staging
                               else None)
        for repeat in (1, 2):
            candidate = emit(args.program, request, case / f'run-{repeat}')
            assemble(args, candidate, candidate.with_suffix('.o'))
            compare_artifact_sets(output.parent, candidate.parent)

        denied = subprocess.run([args.program, '--emit-config', request, '--output', output],
                                cwd=output.parent, capture_output=True)
        if denied.returncode != 2 or b'Refusing to overwrite' not in denied.stderr:
            raise ValueError(f'{request} accepted an overwrite')
        compare_artifact_sets(output.parent, candidate.parent)
        print(f'{request}: {argument_count} ABI fields, {kernarg_bytes} bytes, {workgroup}-thread workgroup, '
              f'VGPR/SGPR/AGPR {resources}, assembly {sha256(output)}, object {sha256(object_file)}')

    for request in ('k0', 'k1'):
        repeatability = work / f'{request}-same-process'
        repeatability.mkdir()
        output = repeatability / 'kernel.s'
        subprocess.run([args.program, f'--verify-{request}-repeatability', output],
                       cwd=repeatability, check=True)
        if set(repeatability.iterdir()) != {output}:
            raise ValueError(f'{request} repeatability check published unexpected artifacts')
        require_equal_bytes((work / request / 'run-0' / 'kernel.s').read_bytes(), output.read_bytes(),
                            f'{request} in-process assembly')

    rejected = work / 'unsupported'
    rejected.mkdir()
    result = subprocess.run([args.program, '--emit-config', 'unknown', '--output', rejected / 'kernel.s'],
                            cwd=rejected, capture_output=True)
    if result.returncode == 0 or not result.stderr or list(rejected.iterdir()):
        raise ValueError('the ordinary generator accepted or published an unsupported request')


    if args.lds_pilot:
        config = 'k0-32x64-256-mfma32'
        baseline = emit(args.program, config, work / 'mfma32-default')
        patched = work / 'mfma32-pad8.s'
        subprocess.run([args.program, '--emit-config', config, '--output', patched,
                        '--lds-b-padding', '8'], check=True)
        inspection = assemble(args, patched, patched.with_suffix('.o'))
        if (kernel_descriptor(inspection)['lds'] != 14592
                or 'v_mfma_f32_16x16x32_f16 ' not in patched.read_text()
                or metadata_contract(inspection)['args'] != metadata_contract(args.reference.read_text())['args']):
            raise ValueError('8-byte B padding must change LDS allocation and preserve K0 launch fields')
        repeated = work / 'mfma32-pad32.s'
        subprocess.run([args.program, '--emit-config', config, '--output', repeated,
                        '--lds-b-padding', '32'], check=True)
        require_equal_bytes(baseline.read_bytes(), repeated.read_bytes(), 'explicit default LDS B padding')

        for tail in ('guarded', 'separate'):
            tail_image = work / f'mfma32-pad8-tail-{tail}.s'
            result = subprocess.run([args.program, '--emit-config', config, '--output', tail_image,
                                     '--lds-b-padding', '8', '--lds-tail', tail], capture_output=True)
            if not args.k0_wide_staging:
                if result.returncode == 0 or b'require wide staging' not in result.stderr or tail_image.exists():
                    raise ValueError(f'{tail} K tail accepted a scalar-only build')
                continue
            result.check_returncode()
            if tail_image.read_bytes() == patched.read_bytes():
                raise ValueError(f'{tail} K tail produced the default scalar fallback')
            tail_notes = assemble(args, tail_image, tail_image.with_suffix('.o'))
            if (kernel_descriptor(tail_notes)['lds'] != 14592
                    or metadata_contract(tail_notes)['args'] != metadata_contract(inspection)['args']):
                raise ValueError(f'{tail} K tail changed the LDS allocation or launch arguments')

        transposed = work / 'mfma32-transpose.s'
        subprocess.run([args.program, '--emit-config', config, '--output', transposed,
                        '--lds-b-read', 'transpose'], check=True)
        transposed_notes = assemble(args, transposed, transposed.with_suffix('.o'))
        if ('ds_read_b64_tr_b16 ' not in transposed.read_text()
                or 'ds_read_b64_tr_b16 ' in baseline.read_text()
                or kernel_descriptor(transposed_notes)['lds'] != 14976
                or metadata_contract(transposed_notes)['args'] != metadata_contract(inspection)['args']):
            raise ValueError('transposing LDS loads must change the opcode and preserve the resources and ABI')

        for shape in ('64x32', '64x64'):
            request = f'k0-{shape}-256-mfma32'
            for prefetch in range(3):
                geometry_image = work / f'{shape}-p{prefetch}.s'
                repeat = work / f'{shape}-p{prefetch}-repeat.s'
                for path in (geometry_image, repeat):
                    subprocess.run([args.program, '--emit-config', request, '--output', path,
                                    '--prefetch', str(prefetch), '--lds-b-read', 'transpose'], check=True)
                require_equal_bytes(geometry_image.read_bytes(), repeat.read_bytes(), f'{shape} prefetch {prefetch}')
                notes = assemble(args, geometry_image, geometry_image.with_suffix('.o'))
                contract = metadata_contract(notes)
                expected_lds = 14848 if shape == '64x32' else 25344
                if (kernel_descriptor(notes)['lds'] != expected_lds
                        or contract['args'] != metadata_contract(inspection)['args']
                        or contract['kernel']['max_flat_workgroup_size'] != '256'
                        or 'ds_read_b64_tr_b16 ' not in geometry_image.read_text()):
                    raise ValueError(f'{shape} prefetch {prefetch} changed the resources or launch ABI')

        large_tiles = {'128x64': (512, 29696), '64x128': (512, 29952), '128x128': (512, 50688)}
        for shape, (threads, expected_lds) in large_tiles.items():
            large = work / f'{shape}.s'
            subprocess.run([args.program, '--emit-config', f'k0-{shape}-{threads}-mfma32',
                            '--output', large, '--lds-b-read', 'transpose'], check=True)
            notes = assemble(args, large, large.with_suffix('.o'))
            contract = metadata_contract(notes)
            if (kernel_descriptor(notes)['lds'] != expected_lds
                    or contract['args'] != metadata_contract(inspection)['args']
                    or contract['kernel']['max_flat_workgroup_size'] != str(threads)):
                raise ValueError(f'{shape} changed its LDS size, launch ABI or required threads')

        for shape, threads in (('256x128', 512), ('256x256', 1024)):
            command = [args.program, '--emit-config', f'k0-{shape}-{threads}-mfma32', '--output']
            result = subprocess.run([*command, rejected / 'kernel.s', '--prefetch', '2'], capture_output=True)
            if result.returncode == 0 or b'require direct128' not in result.stderr or list(rejected.iterdir()):
                raise ValueError(f'{shape} accepted a padded LDS configuration')
            direct = work / f'{shape}-direct.s'
            result = subprocess.run([*command, direct, '--prefetch', '2', '--lds-copy', 'direct128'], capture_output=True)
            if not args.k0_wide_staging or args.k0_wide_operand != 'both':
                if result.returncode == 0 or b'require both-wide staging' not in result.stderr or direct.exists():
                    raise ValueError(f'{shape} accepted a build without both-wide staging')
                continue
            result.check_returncode()
            notes = assemble(args, direct, direct.with_suffix('.o'))
            contract = metadata_contract(notes)
            bank_bytes = 32768
            tile_bytes = 64 * sum(map(int, shape.split('x')))
            if (kernel_descriptor(notes)['lds'] != tile_bytes + 2 * bank_bytes
                    or contract['args'] != metadata_contract(inspection)['args']
                    or contract['kernel']['max_flat_workgroup_size'] != str(threads)
                    or 'global_load_lds_dwordx4 ' not in direct.read_text()):
                raise ValueError(f'{shape} changed the LDS copy, launch ABI or required threads')

        for copy in ('register128', 'direct128', 'interleaved128'):
            for prefetch in range(1 if copy == 'interleaved128' else 0, 3):
                lds_image = work / f'64x64-{copy}-p{prefetch}.s'
                result = subprocess.run([args.program, '--emit-config', 'k0-64x64-256-mfma32',
                                         '--output', lds_image, '--prefetch', str(prefetch), '--lds-copy', copy],
                                        capture_output=True)
                if not args.k0_wide_staging or args.k0_wide_operand != 'both':
                    if result.returncode == 0 or b'require both-wide staging' not in result.stderr or lds_image.exists():
                        raise ValueError(f'{copy} accepted a build without both-wide staging')
                    continue
                result.check_returncode()
                notes = assemble(args, lds_image, lds_image.with_suffix('.o'))
                expected_lds = 8192 * (prefetch + 1 if copy != 'register128' else 2)
                if (kernel_descriptor(notes)['lds'] != expected_lds
                        or metadata_contract(notes)['args'] != metadata_contract(inspection)['args']
                        or ('global_load_lds_dwordx4 ' in lds_image.read_text()) != (copy != 'register128')):
                    raise ValueError(f'{copy} prefetch {prefetch} changed the transfer, LDS size or launch ABI')

        result = subprocess.run([args.program, '--emit-config', 'k0-64x64-256-mfma32',
                                 '--output', rejected / 'kernel.s', '--prefetch', '0',
                                 '--lds-copy', 'interleaved128'], capture_output=True)
        if result.returncode == 0 or b'require prefetch 1 or 2' not in result.stderr or list(rejected.iterdir()):
            raise ValueError('Interleaved LDS transfer accepted a launch with no prefetch')

        unpermuted = work / 'lds-b-unpermuted.s'
        subprocess.run([args.program, '--emit-config', 'k0-64x64-256-mfma32', '--output', unpermuted,
                        '--lds-b-read', 'transpose'], check=True)
        for shift in (0, 1, 4):
            permuted = work / f'lds-b-xor{shift}.s'
            subprocess.run([args.program, '--emit-config', 'k0-64x64-256-mfma32', '--output', permuted,
                            '--lds-b-read', 'transpose', '--lds-b-xor-shift', str(shift)], check=True)
            notes = assemble(args, permuted, permuted.with_suffix('.o'))
            if (kernel_descriptor(notes)['lds'] != 25344
                    or metadata_contract(notes)['args'] != metadata_contract(inspection)['args']
                    or unpermuted.read_bytes() == permuted.read_bytes()):
                raise ValueError(f'LDS B permutation {shift} changed the LDS size or launch ABI')
        result = subprocess.run([args.program, '--emit-config', 'k0-64x64-256-mfma32',
                                 '--output', rejected / 'kernel.s', '--lds-b-xor-shift', '5'], capture_output=True)
        if result.returncode == 0 or b'integer from 0 through 4' not in result.stderr or list(rejected.iterdir()):
            raise ValueError('LDS B permutation accepted a row shift outside the supported range')

        for request, padding in ((config, '7'), (config, '104'), ('k0', '8'), ('k1', '8')):
            result = subprocess.run([args.program, '--emit-config', request, '--output', rejected / 'kernel.s',
                                     '--lds-b-padding', padding], capture_output=True)
            if result.returncode == 0 or b'lds-b-padding' not in result.stderr or list(rejected.iterdir()):
                raise ValueError(f'{request} accepted unsupported LDS B padding {padding}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'reference', 'control-reference', 'k1-reference', 'llvm-mc', 'llvm-readobj'):
        parser.add_argument('--' + name, required=True, type=lambda value: Path(value).resolve())
    parser.add_argument('--lds-pilot', action='store_true')
    parser.add_argument('--k0-wide-staging', action='store_true')
    parser.add_argument('--k0-wide-operand', choices=('both', 'a', 'b'), default='both')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='tensilelite-llvm-ordinary-') as scratch:
        run_checks(args, Path(scratch))


if __name__ == '__main__':
    main()
