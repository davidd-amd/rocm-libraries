# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check whole-file parity and repeatability for the pinned gfx950 requests."""

import argparse
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp

from artifact_compare import compare_artifact_sets, require_equal_bytes, sha256
from test_k0_composition import read_reference, verify_llvm_split_count
from test_k0_exact_parity import source_checkout, stage, verify_mutations
from test_k1_regions import K1_ASSEMBLY_SHA256


CONTROL_SHA256 = '44e5ea5b0b78431d56b4640181737b66f7cbd080c5bf804d5c4dba3f2f24ba66'
CONTROL_OBJECT_SHA256 = 'e4a732a267e0167bcd21bede9446d898c772458d37e565f7b54332a56ae6d887'


def emit(args, output, name, reference, k0_spans=None):
    output.mkdir(parents=True)
    command = [args.program, '--emit-config', name, '--output', 'kernel.s']
    subprocess.run(command, cwd=output, check=True)
    assembly = (output / 'kernel.s').read_bytes()
    if name == 'k0' and k0_spans is not None:
        verify_llvm_split_count(reference, assembly, k0_spans)
    else:
        require_equal_bytes(reference, assembly, name + '/kernel.s')
    subprocess.run([args.llvm_mc, '-triple=amdgcn-amd-amdhsa', '-mcpu=gfx950',
                    '-filetype=obj', 'kernel.s', '-o', 'kernel.o'], cwd=output, check=True)
    if name == 'k0-16x16' and sha256(output / 'kernel.o') != CONTROL_OBJECT_SHA256:
        raise ValueError('the 16x16 control object differs from the pinned LLVM 20.1.2 assembly')
    elf = subprocess.check_output([args.llvm_readobj, '--file-headers', '--notes', '--relocations',
                                   'kernel.o'], cwd=output)
    expected = {'k0': (176, 256), 'k1': (144, 64), 'k0-16x16': (176, 64)}[name]
    for token in ('EF_AMDGPU_MACH_AMDGCN_GFX950', '.wavefront_size: 64', 'R_AMDGPU_REL64',
                  f'.kernarg_segment_size: {expected[0]}', f'.max_flat_workgroup_size: {expected[1]}'):
        if token.encode() not in elf:
            raise ValueError(f'{name} assembled object lacks {token}')
    if name == 'k0-16x16':
        note_lines = {b' '.join(line.split()) for line in elf.splitlines()}
        for token in (b'.group_segment_fixed_size: 6400', b'.sgpr_count: 84', b'.vgpr_count: 35'):
            if token not in note_lines:
                raise ValueError(f'the 16x16 control object lacks {token.decode()}')
    (output / 'kernel.elf').write_bytes(elf)
    if {path.name for path in output.iterdir()} != {'kernel.s', 'kernel.o', 'kernel.elf'}:
        raise ValueError(f'{name} generated an unexpected artifact')
    denied = subprocess.run(command, cwd=output, capture_output=True)
    if denied.returncode != 2 or b'Refusing to overwrite' not in denied.stderr:
        raise ValueError(f'{name} did not reject a second write to the same path')
    require_equal_bytes(assembly, (output / 'kernel.s').read_bytes(), name + ' overwrite guard')


def run_checks(args):
    k0 = (args.fixture / 'k0.s').read_bytes()
    reference = args.fixture / 'k1' / 'kernel.s'
    k1 = reference.read_bytes()
    if len(k1) != 536790 or sha256(reference) != K1_ASSEMBLY_SHA256:
        raise ValueError('K1 reference no longer matches its capture')
    args.output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix=args.mode + '-', dir=args.output))
    result = {'checkout': source_checkout(), 'generator_sha256': sha256(args.program), 'cases': {},
              'sample_directory': str(work / 'run-0')}
    if args.mode == 'exact':
        emit(args, work / 'run-0' / 'k1', 'k1', k1)
        original = stage(work / 'original', k1)
        result['mutations'] = verify_mutations(original, k1, (
            ('k0-substitution', k0, (223, 0x47, 0x48)),
            ('changed', bytes([k1[0] ^ 1]) + k1[1:], (0, k1[0], k1[0] ^ 1)),
            ('truncated', k1[:-1], (len(k1) - 1, k1[-1], None)),
            ('appended', k1 + b'\n', (len(k1), None, 0x0a)),
        ), work / 'mutations')
        names = ('k1',)
    elif args.mode == 'k0-16x16':
        name = args.mode
        fixture = args.fixture / 'k0-16x16.s'
        if sha256(fixture) != CONTROL_SHA256:
            raise ValueError('the 16x16 control reference differs from its capture')
        control = fixture.read_bytes()
        for index in range(3):
            run = work / f'run-{index}'
            emit(args, run / name, name, control)
            if index:
                compare_artifact_sets(work / 'run-0', run)
        result['fresh_processes_per_request'] = 3
        names = (name,)
    else:
        subprocess.run([args.configuration_test], cwd=work, check=True)
        k0_spans = None
        if args.llvm_split_count:
            k0, k0_spans, _ = read_reference(args.fixture / 'k0-span-map.json')
        cases = (('k0', k0), ('k1', k1))
        for index in range(3):
            run = work / f'run-{index}'
            for name, source in cases:
                emit(args, run / name, name, source, k0_spans)
            if index:
                compare_artifact_sets(work / 'run-0', run)
        result['fresh_processes_per_request'] = 3
        result['interleaved_in_process_generations_per_request'] = 3
        names = tuple(name for name, _ in cases)
    for name in names:
        result['cases'][name] = {path.name: sha256(path) for path in sorted((work / 'run-0' / name).iterdir())}
    result['passed'] = True
    args.report.write_text(json.dumps(result, indent=2) + '\n')
    if args.mode == 'repeatability' and result['checkout']:
        print(f"TL_PRODUCT_CHECK TL-16 profile=standalone revision={result['checkout']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mode', choices=('exact', 'repeatability', 'k0-16x16'), required=True)
    parser.add_argument('--llvm-split-count', action='store_true')
    for name in ('program', 'fixture', 'llvm-mc', 'llvm-readobj', 'output', 'report', 'configuration-test'):
        parser.add_argument('--' + name, required=True, type=lambda arg: Path(arg).resolve())
    run_checks(parser.parse_args())


if __name__ == '__main__':
    main()
