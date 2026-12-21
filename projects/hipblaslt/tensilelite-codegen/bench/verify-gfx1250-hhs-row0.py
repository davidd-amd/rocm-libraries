#!/usr/bin/env python3
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
"""Verify pinned native and LLVM gfx1250 HHS row-0 images on the same input."""
import argparse
from collections import Counter
from hashlib import sha256
from itertools import product
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from test_k0_composition import metadata_contract
from test_llvm_gfx1250 import HHS_ROW0_NATIVE_DIGESTS

LLVM_DIGESTS = {
    'kn': ('b69dc9bbc727bc0874fe61c95ec67507f0452aaa7859e91375089ae333d36262',
           '8881283bc98c2c6260314be34154137920f4881448b0ef5c6e2acf05d4e6e0fc'),
    'mk': ('d50eb976dd690de7ab6f9f16b2c0f86e357cba4b752a68a7d438d0d0a8290c94',
           '4968d9394265561257c43e836ed55e5fa892f808a2c2a44dda416922918dce9b'),
    'mn': ('a0d6d4294983d1395c68f3003f35861bcc5681b1255d8473d7ee01ea1b69a259',
           '014998aec2c404ef3da012a08346cd1deb87288db01df17c9699aa90ee93433d'),
    'kk': ('9e663c54e1e037e576977be592bbf934cf8f6f241c844d9e8338ab725f4d48b5',
           'c4d2577ef06204a7ed7b6f8452be48ea0833a08d9c279868bf44ef59d30d2e5f'),
}

def checked_image(readobj, path, digest):
    if sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f'{path} does not match the pinned code object')
    notes = subprocess.check_output([readobj, '--notes', path], text=True)
    abi = metadata_contract(notes)
    if abi['version'] != 3 or len(abi['args']) != 29:
        raise ValueError(f'{path} requires the 29-field v3 ABI')
    for field, value in (('kernarg_segment_size', '144'), ('kernarg_segment_align', '8'),
                         ('max_flat_workgroup_size', '128'), ('wavefront_size', '32')):
        if abi['kernel'][field] != value:
            raise ValueError(f'{path} has unexpected {field}')
    fields = {field['name']: field['value_type'] for field in abi['args']}
    if fields['C'] != 'f16' or fields['D'] != 'f16':
        raise ValueError(f'{path} requires FP16 C and D')
    return abi

def verify_receipt(layout, output, modules):
    fixtures = {
        'full': (1, 2, 65536), 'odd-a': (1, 2, 65536), 'mixed': (3, 4, 3846),
        'edge': {'kn': (1, 2, 33024), 'mk': (1, 2, 32896)}.get(layout, (1, 4, 33153)),
    }
    expected = Counter(('verified', case, route, arm, *map(str, values))
                       for case, values in fixtures.items()
                       for route, arm in product(('packed', 'external'), ('native', 'llvm')))
    rows = output.splitlines()
    records = [tuple(line.split('\t')) for line in rows]
    device = [record for record in records if record[0] == 'device']
    if len(device) != 1 or len(device[0]) != 6 or device[0][2].split(':')[0] != 'gfx1250':
        raise ValueError('expected one gfx1250 device receipt')
    mapping = 8 | (1 << 16) | (int(device[0][3]) << 22)
    profile = (f'gfx1250-{layout}-row0-hhs-profile', '0', str(mapping), '144', '124', '196')
    loaded = [record for record in records if record[0] == 'module_loaded']
    actual = Counter(record for record in records if record[0] == 'verified')
    if (rows[-1] != 'verification_complete' or actual != expected or records.count(profile) != 1
        or loaded != [('module_loaded', arm, str(path), symbol) for arm, path, symbol in modules]
        or len(rows) != len(actual) + 5):
        raise ValueError(f'{layout} requires a complete guarded verification receipt')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bench', type=Path, required=True)
    parser.add_argument('--llvm-readobj', type=Path, required=True)
    parser.add_argument('--images', type=Path, required=True)
    args = parser.parse_args()
    calls = []
    for layout, digests in LLVM_DIGESTS.items():
        directory = args.images.resolve() / layout
        native = directory / 'original.hsaco'
        reference = checked_image(args.llvm_readobj, native, HHS_ROW0_NATIVE_DIGESTS[layout])
        for mode, digest in zip(('off', 'on'), digests, strict=True):
            image = directory / mode / 'llvm.hsaco'
            generated = checked_image(args.llvm_readobj, image, digest)
            if generated['args'] != reference['args'] or generated['kernel']['group_segment_fixed_size'] != '98304':
                raise ValueError(f'{image} does not preserve the original ABI and paired LDS allocation')
            calls.append((layout, mode, native, reference['kernel']['name'], image, generated['kernel']['name']))

    receipts = []
    for layout, mode, native, native_symbol, image, llvm_symbol in calls:
        output = subprocess.check_output(
            [args.bench.resolve(), f'--gfx1250-gridbased-{layout}-hhs-row0', 'verify',
             native, native_symbol, image, llvm_symbol], text=True)
        verify_receipt(layout, output, (('native', native, native_symbol), ('llvm', image, llvm_symbol)))
        receipts.append(f'campaign\t{layout}\t{mode}\n{output}')
    print(''.join(receipts) + 'campaign_complete')

if __name__ == '__main__':
    main()
