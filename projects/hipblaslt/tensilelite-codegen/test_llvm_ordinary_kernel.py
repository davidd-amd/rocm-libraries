# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the whole-function ordinary LLVM generator's device ABI and repeatability."""

import argparse
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import compare_artifact_sets, require_equal_bytes, sha256
from test_k0_composition import descriptor_contract, metadata_contract, verify_object


def assemble(args, source, object_file):
    subprocess.run([args.llvm_mc, '-triple=amdgcn-amd-amdhsa', '-mcpu=gfx950', '-filetype=obj',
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


def verify_abi(args, source, reference, symbol, workgroup, directory):
    inspection = assemble(args, source, source.with_suffix('.o'))
    # Assemble the independent capture to compare the metadata actually emitted into ELF.
    original = assemble(args, reference, directory / 'original.o')
    expected = metadata_contract(original)
    actual = metadata_contract(inspection)
    if len(actual['args']) != 33 or actual['args'] != expected['args']:
        raise ValueError('ordinary ELF argument records differ from the original K0 layout')
    if actual['version'] != expected['version'] or actual['version'] != 3:
        raise ValueError('ordinary ELF KernArgsVersion differs from the original ABI')
    fields = actual['kernel']
    for field, value in (('kernarg_segment_size', 176), ('kernarg_segment_align', 8),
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
    if compiled['arguments'] != 176 or compiled['preload_length'] != 11 or compiled['preload_offset'] != 0:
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
        verify_lds_sequence(assembly, workgroup)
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


def verify_lds_sequence(assembly, workgroup):
    # This checks the instruction shape of the pinned LLVM 20.1.2 build.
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
    for previous, mfma in zip((prologue_writes[-1], mfmas[0]), mfmas):
        dependencies = [i for i in reads if previous < i < mfma]
        if not dependencies or not any(max(dependencies) < i < mfma for i in waits):
            raise ValueError('MFMA is missing the wait for its LDS operands')


def emit(program, request, directory):
    directory.mkdir()
    path = directory / 'kernel.s'
    subprocess.run([program, '--emit-config', request, '--output', path], cwd=directory, check=True)
    if set(directory.iterdir()) != {path} or path.is_symlink() or not path.stat().st_size:
        raise ValueError(f'{request} did not publish exactly one assembly file')
    return path


def run_checks(args, work):
    reference_symbol = re.search(r'^\s*\.amdhsa_kernel\s+(\S+)', args.reference.read_text(), re.M)[1]
    cases = [('k0', args.reference, reference_symbol, 256),
             ('k0-16x16', args.control_reference, 'tensilelite_ordinary_16x16', 64)]
    for request, reference, symbol, workgroup in cases:
        case = work / request
        case.mkdir()
        output = emit(args.program, request, case / 'run-0')
        object_file = output.with_suffix('.o')
        resources = verify_abi(args, output, reference, symbol, workgroup, case)
        for repeat in (1, 2):
            candidate = emit(args.program, request, case / f'run-{repeat}')
            assemble(args, candidate, candidate.with_suffix('.o'))
            compare_artifact_sets(output.parent, candidate.parent)

        denied = subprocess.run([args.program, '--emit-config', request, '--output', output],
                                cwd=output.parent, capture_output=True)
        if denied.returncode != 2 or b'Refusing to overwrite' not in denied.stderr:
            raise ValueError(f'{request} accepted an overwrite')
        compare_artifact_sets(output.parent, candidate.parent)
        print(f'{symbol}: 33 ABI fields, {workgroup}-thread workgroup, '
              f'VGPR/SGPR/AGPR {resources}, assembly {sha256(output)}, object {sha256(object_file)}')

    repeatability = work / 'same-process'
    repeatability.mkdir()
    output = repeatability / 'kernel.s'
    subprocess.run([args.program, '--verify-k0-repeatability', output], cwd=repeatability, check=True)
    if set(repeatability.iterdir()) != {output}:
        raise ValueError('in-process repeatability check published unexpected artifacts')
    require_equal_bytes((work / 'k0' / 'run-0' / 'kernel.s').read_bytes(), output.read_bytes(),
                        'K0 in-process assembly')

    rejected = work / 'unsupported'
    rejected.mkdir()
    result = subprocess.run([args.program, '--emit-config', 'k1', '--output', rejected / 'kernel.s'],
                            cwd=rejected, capture_output=True)
    if result.returncode == 0 or not result.stderr or list(rejected.iterdir()):
        raise ValueError('the ordinary generator accepted or published an unsupported K1 request')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'reference', 'control-reference', 'llvm-mc', 'llvm-readobj'):
        parser.add_argument('--' + name, required=True, type=lambda value: Path(value).resolve())
    parser.add_argument('--lds-pilot', action='store_true')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='tensilelite-llvm-ordinary-') as scratch:
        run_checks(args, Path(scratch))


if __name__ == '__main__':
    main()
