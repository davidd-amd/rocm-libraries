# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the pinned gfx950 K1 v2 layout and replay its packed and external packets."""

import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes, sha256
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import assemble, kernel_descriptor

PROFILE = 'k1-gfx950-release-v2'
SYMBOL = 'tensilelite_grouped_release_v2'
NATIVE_SHA256 = '5f6a1ad80506f0106d6b6eefa1ae90cc08f37cf953f7b563ceaa8249d768b021'


def expected_arguments():
    # Ordered records from the kernel notes of the pinned solution 478706.
    fields = (
        ('Gemm info', 0, 4, 'u32'), ('kernel info0', 4, 4, 'u32'),
        ('kernel info1', 8, 4, 'u32'), ('numWG', 12, 4, 'u32'),
        ('SizesFree0', 16, 4, 'u32'), ('SizesFree1', 20, 4, 'u32'),
        ('SizesFree2', 24, 4, 'u32'), ('SizesSum0', 28, 4, 'u32'),
        ('D', 32, 8, 'f32'), ('C', 40, 8, 'f32'),
        ('A', 48, 8, 'f16'), ('B', 56, 8, 'f16'),
        ('strideD0', 64, 4, 'u32'), ('strideD1', 68, 4, 'u32'),
        ('strideC0', 72, 4, 'u32'), ('strideC1', 76, 4, 'u32'),
        ('strideA0', 80, 4, 'u32'), ('strideA1', 84, 4, 'u32'),
        ('strideB0', 88, 4, 'u32'), ('strideB1', 92, 4, 'u32'),
        ('alpha', 96, 4, 'f32'), ('beta', 100, 4, 'f32'),
        ('AddressScaleAlphaVec', 104, 8, 'f32'), ('bias', 112, 8, 'void'),
        ('biasType', 120, 4, 'u32'), ('StrideBias', 124, 4, 'u32'),
        ('activationAlpha', 128, 4, 'f32'), ('activationBeta', 132, 4, 'f32'),
        ('activationType', 136, 4, 'u32'),
    )
    arguments = []
    for name, offset, size, value_type in fields:
        field = dict(name=name, offset=str(offset), size=str(size), value_type=value_type)
        if size == 8:
            field.update(value_kind='global_buffer', address_space='generic')
        else:
            field['value_kind'] = 'by_value'
        arguments.append(field)
    return arguments


def verify_metadata(inspection, raw_descriptor_size):
    metadata = metadata_contract(inspection)
    if metadata['version'] != 2 or metadata['args'] != expected_arguments():
        raise ValueError('expected all 29 ordered gfx950 K1 release-v2 argument records')
    kernel = metadata['kernel']
    if kernel['symbol'] != kernel['name'] + '.kd':
        raise ValueError('expected the v2 kernel descriptor symbol')
    for key, value in (
        ('kernarg_segment_size', 144), ('kernarg_segment_align', 8),
        ('max_flat_workgroup_size', 64), ('wavefront_size', 64),
    ):
        if int(kernel[key]) != value:
            raise ValueError(f'expected v2 metadata {key}={value}, got {kernel[key]}')

    descriptor = kernel_descriptor(inspection)
    for key, value in (
        ('arguments', raw_descriptor_size), ('preload_length', 11), ('preload_offset', 0),
        ('workgroup_x', 1), ('workgroup_y', 1), ('workgroup_z', 1),
        ('workitem_id', 0), ('kernarg_pointer', 1), ('wave32', 0),
    ):
        if descriptor[key] != value:
            raise ValueError(f'expected v2 descriptor {key}={value}, got {descriptor[key]}')
    return kernel['name']


def emit(args, source):
    subprocess.run([args.program, '--emit-config', PROFILE, '--target', 'gfx950',
                    '--output', source], check=True)
    obj = source.with_suffix('.o')
    symbol = verify_metadata(assemble(args, source, obj), raw_descriptor_size=144)
    if symbol != SYMBOL:
        raise ValueError(f'expected generated symbol {SYMBOL}, got {symbol}')
    return obj


def link(args, obj):
    image = obj.with_suffix('.hsaco')
    subprocess.run([args.ld_lld, '-shared', '--no-undefined', obj, '-o', image], check=True)
    return image


def replay(args, image, symbol, mode):
    return subprocess.check_output([args.rocjitsu_runner, args.rocjitsu_config, image, symbol, mode],
                                   env=dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS='1'), text=True)


def verify_replay(args, candidate, repeat):
    image, repeat_image = link(args, candidate), link(args, repeat)
    require_equal_bytes(image.read_bytes(), repeat_image.read_bytes(), 'v2 linked images')
    fixtures = ((3, 895, 565), (3, 1280, 520), (9, 22161, 3444), (129, 1280, 17656))
    expected = [f'{route} K1, {count} records matched {cells} CPU GEMM values and preserved {padding} padding slots'
                for route in ('packed', 'external') for count, cells, padding in fixtures]
    mode = '--gfx950-k1-release-v2'
    output = replay(args, image, SYMBOL, mode)
    if output.splitlines() != expected:
        raise ValueError(f'expected the eight v2 packed/external CPU fixture receipts\n{output}')
    print(output, end='')
    guards = replay(args, image, SYMBOL, mode + '-guards')
    if guards.splitlines() != [
        'packed K1, 1 records matched 0 CPU GEMM values and preserved 392 padding slots',
        'external K1, 1 records matched 0 CPU GEMM values and preserved 392 padding slots',
        'ordinary K1 launch preserved 392 D slots and allocation guards',
    ]:
        raise ValueError(f'expected the v2 unsupported-route and GSU guards\n{guards}')
    print(guards, end='')
    if args.native:
        if sha256(args.native) != NATIVE_SHA256:
            raise ValueError(f'expected the pinned ROCm 7.2.4 solution 478706 image: {args.native}')
        notes = subprocess.check_output([args.llvm_readobj, '--notes', '--hex-dump=.rodata', args.native], text=True)
        native_symbol = verify_metadata(notes, raw_descriptor_size=0)
        native_output = replay(args, args.native, native_symbol, mode)
        if native_output != output:
            raise ValueError(f'pinned solution 478706 raw replay differs from LLVM\n{native_output}')
        print('Pinned solution 478706 matched both v2 packet routes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--program', required=True)
    parser.add_argument('--llvm-mc', required=True)
    parser.add_argument('--llvm-readobj', required=True)
    parser.add_argument('--ld-lld')
    parser.add_argument('--rocjitsu-runner')
    parser.add_argument('--rocjitsu-config')
    parser.add_argument('--native', type=Path)
    args = parser.parse_args()
    replay_options = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
    if (any(replay_options) or args.native) and not all(replay_options):
        parser.error('v2 replay requires a runner, simulator configuration, and ld.lld')
    with TemporaryDirectory(prefix='tl-gfx950-k1-release-v2-') as directory:
        work = Path(directory)
        source, repeat_source = work/'v2.s', work/'repeat.s'
        candidate = emit(args, source)
        repeat = emit(args, repeat_source)
        require_equal_bytes(source.read_bytes(), repeat_source.read_bytes(), 'v2 assembly')
        require_equal_bytes(candidate.read_bytes(), repeat.read_bytes(), 'v2 assembled objects')
        if args.rocjitsu_runner:
            verify_replay(args, candidate, repeat)
    print('gfx950 K1 release-v2 metadata and repeatability passed')


if __name__ == '__main__':
    main()
