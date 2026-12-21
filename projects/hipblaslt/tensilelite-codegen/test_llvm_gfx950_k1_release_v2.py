# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the pinned gfx950 K1 v2 layout and replay its packed and external packets."""

import argparse
from dataclasses import dataclass
from enum import Enum
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes, sha256
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import assemble, kernel_descriptor

class Layout(Enum):
    KN = 'kn'
    KK = 'kk'
    MN = 'mn'
    MK = 'mk'


@dataclass(frozen=True)
class Comparison:
    layout: Layout
    cd_type: str
    solution: int
    native_sha256: str

    @property
    def suffix(self):
        precision = '-hhs' if self.cd_type == 'f16' else ''
        axes = '' if self.layout is Layout.KN else f'-{self.layout.value}'
        return precision + axes

    @property
    def profile(self):
        return f'k1-gfx950-release-v2{self.suffix}'

    @property
    def symbol(self):
        return 'tensilelite_grouped_release_v2' + self.suffix.replace('-', '_')

    @property
    def replay_mode(self):
        return f'--gfx950-k1-release-v2{self.suffix}'


COMPARISONS = {(case.layout, case.cd_type): case for case in (
    Comparison(Layout.KN, 'f32', 478706, '5f6a1ad80506f0106d6b6eefa1ae90cc08f37cf953f7b563ceaa8249d768b021'),
    Comparison(Layout.KN, 'f16', 475760, '440d739795be0c7197e28ff60e13413517fff75fad9c0b0e71f7a235015b74de'),
    Comparison(Layout.KK, 'f32', 478707, '21bedd4d2a30561e5626f6465f5c8c1ac7f4ab05632d4591bf9e855d3551dc0a'),
    Comparison(Layout.KK, 'f16', 475761, '6724c983a9c3c48f256a01e55ab13ba3a01a1708426e15b11b32bc0b2af65e20'),
    Comparison(Layout.MN, 'f32', 478704, '7e3ac856e64c8245ad8864c82267190f1d83f7a319944756c8f12e80e38c769d'),
    Comparison(Layout.MN, 'f16', 475758, '561844364480e39adcd6f5b50344f086aacf32511cc8309c704e5adb80707454'),
    Comparison(Layout.MK, 'f32', 478705, '9e833bd2d992e7c883873865cb48f4a0eac6cfca21db3e03ba636275fe519084'),
    Comparison(Layout.MK, 'f16', 475759, 'a397900e522f635a37e269ff8ddfe88659e1f4152263ecc35b4427c649bd8fe6'),
)}
GUARD_MODE = '--gfx950-k1-release-v2-guards'
KN_FIXTURES = ((3, 895, 565), (3, 1280, 520), (9, 22161, 3444), (129, 1280, 17656))
ALT_LAYOUT_FIXTURES = ((3, 1280, 520), (6, 1734, 910))
FIXTURES = {
    Layout.KN: KN_FIXTURES,
    Layout.KK: ALT_LAYOUT_FIXTURES,
    Layout.MN: ALT_LAYOUT_FIXTURES,
    Layout.MK: ALT_LAYOUT_FIXTURES + ((2, 654, 317),),
}
SWAPPED_LAYOUTS = {
    Layout.KK: (Layout.MN,),
    Layout.MN: (Layout.KK,),
    Layout.MK: (Layout.KK, Layout.MN),
}


def expected_arguments(cd_type):
    # Across the pinned layouts, only the output precision changes the C and D pointer types.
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


def replay(args, image, symbol, mode, *, check=True):
    return subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, image, symbol, mode],
                          env=dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS='1'), text=True,
                          stdout=subprocess.PIPE, stderr=None if check else subprocess.PIPE, check=check)


def verify_swapped_layout(args, image, comparison, other_layout):
    swapped = COMPARISONS[other_layout, comparison.cd_type]
    result = replay(args, image, comparison.symbol, swapped.replay_mode, check=False)
    diagnostics = result.stdout + result.stderr
    if result.returncode != 1 or not any(message in diagnostics for message in (
        'grouped GEMM or padding mismatch', 'outside uploaded buffers',
    )):
        raise ValueError(f'expected the swapped layout to fail the oracle or allocation bounds\n{diagnostics}')
    print(f'The {comparison.layout.value} image detected the {other_layout.value} operand layout')


def verify_replay(args, candidate, repeat, comparison):
    image, repeat_image = link(args, candidate), link(args, repeat)
    require_equal_bytes(image.read_bytes(), repeat_image.read_bytes(), 'v2 linked images')
    fixtures = FIXTURES[comparison.layout]
    expected = [f'{route} K1, {count} records matched {cells} CPU GEMM values and preserved {padding} padding slots'
                for route in ('packed', 'external') for count, cells, padding in fixtures]
    output = replay(args, image, comparison.symbol, comparison.replay_mode).stdout
    if output.splitlines() != expected:
        raise ValueError(f'expected {len(expected)} v2 packed/external CPU fixture receipts\n{output}')
    print(output, end='')
    guards = replay(args, image, comparison.symbol, GUARD_MODE).stdout
    if guards.splitlines() != [
        'packed K1, 1 records matched 0 CPU GEMM values and preserved 392 padding slots',
        'external K1, 1 records matched 0 CPU GEMM values and preserved 392 padding slots',
        'ordinary K1 launch preserved 392 D slots and allocation guards',
    ]:
        raise ValueError(f'expected the v2 unsupported-route and GSU guards\n{guards}')
    print(guards, end='')
    for other_layout in SWAPPED_LAYOUTS.get(comparison.layout, ()):
        verify_swapped_layout(args, image, comparison, other_layout)
    if args.native:
        if sha256(args.native) != comparison.native_sha256:
            raise ValueError(f'expected the pinned ROCm 7.2.4 solution {comparison.solution} image: {args.native}')
        notes = subprocess.check_output([args.llvm_readobj, '--notes', '--hex-dump=.rodata', args.native], text=True)
        native_symbol = verify_metadata(notes, 0, comparison.cd_type)
        native_output = replay(args, args.native, native_symbol, comparison.replay_mode).stdout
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
    reference = parser.add_mutually_exclusive_group()
    reference.add_argument('--native', type=Path)
    reference.add_argument('--native-dir', type=Path, help='directory of gfx950-SOLUTION.hsaco references')
    parser.add_argument('--layout', choices=[layout.value for layout in Layout], default='kn')
    parser.add_argument('--hhs', action='store_true', help='check FP16 C/D instead of FP32 C/D')
    args = parser.parse_args()
    comparison = COMPARISONS[Layout(args.layout), 'f16' if args.hhs else 'f32']
    if args.native_dir is not None:
        args.native = args.native_dir / f'gfx950-{comparison.solution}.hsaco'
    replay_options = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
    if (any(replay_options) or args.native) and not all(replay_options):
        parser.error('v2 replay requires a runner, simulator configuration, and ld.lld')
    with TemporaryDirectory(prefix='tl-gfx950-k1-release-v2-') as directory:
        work = Path(directory)
        if comparison.layout is not Layout.KN:
            invalid = work/'unsupported-target.s'
            result = subprocess.run([args.program, '--emit-config', comparison.profile, '--target', 'gfx942',
                                     '--output', invalid], capture_output=True, text=True)
            if result.returncode != 2 or invalid.exists():
                raise ValueError(f'expected gfx942 to reject {comparison.profile} without writing assembly')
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
