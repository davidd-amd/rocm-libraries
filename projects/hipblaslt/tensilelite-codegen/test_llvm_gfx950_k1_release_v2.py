# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the pinned gfx950 K1 v2 layout and replay its packed and external packets."""

import argparse
from dataclasses import dataclass
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes, sha256
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import assemble, kernel_descriptor

@dataclass(frozen=True)
class Comparison:
    profile: str
    symbol: str
    cd_type: str
    replay_mode: str
    solution: int
    native_sha256: str


HSS = Comparison('k1-gfx950-release-v2', 'tensilelite_grouped_release_v2', 'f32',
                 '--gfx950-k1-release-v2', 478706,
                 '5f6a1ad80506f0106d6b6eefa1ae90cc08f37cf953f7b563ceaa8249d768b021')
HHS = Comparison('k1-gfx950-release-v2-hhs', 'tensilelite_grouped_release_v2_hhs', 'f16',
                 '--gfx950-k1-release-v2-hhs', 475760,
                 '440d739795be0c7197e28ff60e13413517fff75fad9c0b0e71f7a235015b74de')
GUARD_MODE = '--gfx950-k1-release-v2-guards'


def expected_arguments(cd_type):
    # The two pinned v2 images differ only in the C and D pointer types.
    fields = (
        ('Gemm info', 0, 4, 'u32'), ('kernel info0', 4, 4, 'u32'),
        ('kernel info1', 8, 4, 'u32'), ('numWG', 12, 4, 'u32'),
        ('SizesFree0', 16, 4, 'u32'), ('SizesFree1', 20, 4, 'u32'),
        ('SizesFree2', 24, 4, 'u32'), ('SizesSum0', 28, 4, 'u32'),
        ('D', 32, 8, cd_type), ('C', 40, 8, cd_type),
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


def verify_metadata(inspection, raw_descriptor_size, cd_type):
    metadata = metadata_contract(inspection)
    if metadata['version'] != 2 or metadata['args'] != expected_arguments(cd_type):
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


def emit(args, source, comparison):
    subprocess.run([args.program, '--emit-config', comparison.profile, '--target', 'gfx950',
                    '--output', source], check=True)
    obj = source.with_suffix('.o')
    symbol = verify_metadata(assemble(args, source, obj), 144, comparison.cd_type)
    if symbol != comparison.symbol:
        raise ValueError(f'expected generated symbol {comparison.symbol}, got {symbol}')
    return obj


def link(args, obj):
    image = obj.with_suffix('.hsaco')
    subprocess.run([args.ld_lld, '-shared', '--no-undefined', obj, '-o', image], check=True)
    return image


def replay(args, image, symbol, mode):
    return subprocess.check_output([args.rocjitsu_runner, args.rocjitsu_config, image, symbol, mode],
                                   env=dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS='1'), text=True)


def verify_replay(args, candidate, repeat, comparison):
    image, repeat_image = link(args, candidate), link(args, repeat)
    require_equal_bytes(image.read_bytes(), repeat_image.read_bytes(), 'v2 linked images')
    fixtures = ((3, 895, 565), (3, 1280, 520), (9, 22161, 3444), (129, 1280, 17656))
    expected = [f'{route} K1, {count} records matched {cells} CPU GEMM values and preserved {padding} padding slots'
                for route in ('packed', 'external') for count, cells, padding in fixtures]
    output = replay(args, image, comparison.symbol, comparison.replay_mode)
    if output.splitlines() != expected:
        raise ValueError(f'expected the eight v2 packed/external CPU fixture receipts\n{output}')
    print(output, end='')
    guards = replay(args, image, comparison.symbol, GUARD_MODE)
    if guards.splitlines() != [
        'packed K1, 1 records matched 0 CPU GEMM values and preserved 392 padding slots',
        'external K1, 1 records matched 0 CPU GEMM values and preserved 392 padding slots',
        'ordinary K1 launch preserved 392 D slots and allocation guards',
    ]:
        raise ValueError(f'expected the v2 unsupported-route and GSU guards\n{guards}')
    print(guards, end='')
    if args.native:
        if sha256(args.native) != comparison.native_sha256:
            raise ValueError(f'expected the pinned ROCm 7.2.4 solution {comparison.solution} image: {args.native}')
        notes = subprocess.check_output([args.llvm_readobj, '--notes', '--hex-dump=.rodata', args.native], text=True)
        native_symbol = verify_metadata(notes, 0, comparison.cd_type)
        native_output = replay(args, args.native, native_symbol, comparison.replay_mode)
        if native_output != output:
            raise ValueError(f'pinned solution {comparison.solution} raw replay differs from LLVM\n{native_output}')
        print(f'Pinned solution {comparison.solution} matched both v2 packet routes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--program', required=True)
    parser.add_argument('--llvm-mc', required=True)
    parser.add_argument('--llvm-readobj', required=True)
    parser.add_argument('--ld-lld')
    parser.add_argument('--rocjitsu-runner')
    parser.add_argument('--rocjitsu-config')
    parser.add_argument('--native', type=Path)
    parser.add_argument('--hhs', action='store_true', help='check the FP16-output solution 475760')
    args = parser.parse_args()
    replay_options = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
    if (any(replay_options) or args.native) and not all(replay_options):
        parser.error('v2 replay requires a runner, simulator configuration, and ld.lld')
    comparison = HHS if args.hhs else HSS
    with TemporaryDirectory(prefix='tl-gfx950-k1-release-v2-') as directory:
        work = Path(directory)
        source, repeat_source = work/'v2.s', work/'repeat.s'
        candidate = emit(args, source, comparison)
        repeat = emit(args, repeat_source, comparison)
        require_equal_bytes(source.read_bytes(), repeat_source.read_bytes(), 'v2 assembly')
        require_equal_bytes(candidate.read_bytes(), repeat.read_bytes(), 'v2 assembled objects')
        if args.rocjitsu_runner:
            verify_replay(args, candidate, repeat, comparison)
    print('gfx950 K1 release-v2 metadata and repeatability passed')


if __name__ == '__main__':
    main()
