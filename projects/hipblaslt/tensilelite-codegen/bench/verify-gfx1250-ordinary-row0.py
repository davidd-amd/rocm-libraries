#!/usr/bin/env python3
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
"""Check pinned gfx1250 ordinary row 0 images with identical HIP launch inputs."""

import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import kernel_descriptor


# Image SHA-256, descriptor argument bytes, preload dwords, and fixed LDS bytes.
NATIVE = ('a57135a7d2f3044c1256f58b759809b8d60c18ae64fa2f2f2adb5286a30d4a6d', 0, 26, 114688)
IMAGES = {
    'off': {
        'scalar': ('2372a20f82537000f8f7c0a21b4402f27b23b35ffb84ec15c8f7dc73745114b8', 176, 0, 0),
        'dma': ('b5bbcde929bedf6b4b540d417ddd242a6700ef0dfaa6aaed1550057ac8539e65', 176, 0, 49152),
    },
    'on': {
        'scalar': ('0d4e870a254501096f1b97c0d0b51b6c09e8ccc6fe5ebe9491ea19a64a1f35f6', 176, 0, 0),
        'dma': ('0ac41cd8a9c861900f3ac8a6ce503f7406307131417791694944528c74ebd194', 176, 0, 49152),
    },
}
FIXTURES = {
    'exact': (1, 16384, 24),
    'full': (1, 32768, 2072),
    'partial-k': (1, 32768, 2072),
    'edge': (8, 66306, 3918),
    'epilogue-f32': (2, 646, 286),
    'epilogue-f16': (2, 646, 286),
}


def inspect_image(readobj, path, expected):
    digest = sha256(path.read_bytes()).hexdigest()
    if digest != expected[0]:
        raise ValueError(f'{path} does not match the pinned SHA-256')
    info = subprocess.check_output([readobj, '--file-headers', '--notes', '--hex-dump=.rodata', path],
                                   text=True)
    for field in ('Machine: EM_AMDGPU', 'EF_AMDGPU_MACH_AMDGCN_GFX1250'):
        if field not in info:
            raise ValueError(f'{path} is missing {field}')
    abi = metadata_contract(info)
    fields = abi['kernel']
    descriptor = kernel_descriptor(info)
    if abi['version'] != 3 or len(abi['args']) != 33:
        raise ValueError(f'{path} requires 33 v3 launch fields')
    for key, value in (('kernarg_segment_size', 176), ('kernarg_segment_align', 8),
                       ('wavefront_size', 32), ('max_flat_workgroup_size', 128),
                       ('group_segment_fixed_size', expected[3])):
        if int(fields[key]) != value:
            raise ValueError(f'{path} has unexpected metadata {key}')
    if (descriptor['arguments'], descriptor['preload_length'], descriptor['lds']) != expected[1:]:
        raise ValueError(f'{path} has unexpected raw descriptor size, preload, or LDS')
    if descriptor['preload_offset'] != 0 or descriptor['wave32'] != 1:
        raise ValueError(f'{path} has unexpected descriptor preload offset or wave mode')
    types = {field['name']: field['value_type'] for field in abi['args']}
    if types['C'] != 'f32' or types['D'] != 'f32' or fields['symbol'] != fields['name'] + '.kd':
        raise ValueError(f'{path} requires FP32 C/D and a named kernel descriptor')
    return abi


def verify_receipt(output):
    rows = [tuple(line.split('\t')) for line in output.splitlines()]
    launches = [('row0_verified', case, arm, *map(str, counts))
                for case, counts in FIXTURES.items() for arm in ('native', 'scalar', 'dma')]
    if len(rows) != len(launches) + 3:
        raise ValueError('expected a complete native/scalar/DMA verification receipt')
    device = rows[0]
    if len(device) != 7 or device[0] != 'device' or device[2].split(':')[0] != 'gfx1250' or device[3] != '96':
        raise ValueError('expected one gfx1250 96-CU device receipt')
    profile = ('row0_profile', '176', '128', str(0x18010008), str(0x01200001))
    if rows[1:] != [profile, *launches, ('verification_complete',)]:
        raise ValueError('expected all cases, FP32 D counts and guards for every image')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bench', type=Path, required=True)
    parser.add_argument('--llvm-readobj', type=Path, required=True)
    parser.add_argument('--native', type=Path, required=True)
    for mode in IMAGES:
        for arm in IMAGES[mode]:
            parser.add_argument(f'--{arm}-{mode}', type=Path, required=True)
    args = parser.parse_args()

    native = args.native.resolve()
    original = inspect_image(args.llvm_readobj, native, NATIVE)
    calls = []
    for mode, images in IMAGES.items():
        modules = [('native', native, NATIVE, original)]
        for arm, pin in images.items():
            path = getattr(args, f'{arm}_{mode}').resolve()
            abi = inspect_image(args.llvm_readobj, path, pin)
            if abi['args'] != original['args']:
                raise ValueError(f'{path} launch arguments differ from the pinned native writer')
            modules.append((arm, path, pin, abi))
        calls.append((mode, modules))

    receipts = []
    for mode, modules in calls:
        command = [args.bench.resolve(), '--gfx1250-ordinary-kn-hss-row0', 'verify']
        pins = []
        for arm, path, pin, abi in modules:
            symbol = abi['kernel']['name']
            command.extend((path, symbol))
            pins.append('\t'.join(map(str, ('image', arm, path, symbol, *pin))) + '\n')
        output = subprocess.check_output(command, text=True)
        verify_receipt(output)
        receipts.append(f'device_lto\t{mode}\n' + ''.join(pins) + output)
    print(''.join(receipts) + 'campaign_complete')


if __name__ == '__main__':
    main()
