# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the first prefetch and tail compositions around the stagger regions."""

from hashlib import sha256
import json

from artifact_compare import ArtifactMismatch, require_equal_bytes
from test_mapped_probe import main


def check_join(source, original, name, index, start, end):
    prefix = f'tl08b_{name}'
    region = f'tl08b_span_{index}'
    markers = [f'{label}:\n'.encode() for label in
               (f'{prefix}_begin', f'{region}_begin', f'{region}_end', f'{prefix}_end')]
    if any(source.count(marker) != 1 for marker in markers):
        raise ValueError(f'TL-08b {name}: expected unique composition markers')
    positions = [source.index(marker) for marker in markers]
    if positions != sorted(positions):
        raise ValueError(f'TL-08b {name}: composition markers out of order')
    leading, stagger, trailing = (source[positions[i]+len(markers[i]):positions[i+1]] for i in range(3))
    expected = original[start:end]
    candidate = leading + stagger + trailing
    require_equal_bytes(expected, candidate, f'TL-08b composed {name}')

    try:
        require_equal_bytes(expected, leading + trailing + stagger,
                            f'TL-08b {name} with stagger moved after the following fragment')
    except ArtifactMismatch as error:
        mutation = str(error)
    else:
        raise ValueError(f'TL-08b {name}: wrong fragment order was accepted')
    return {'region': name, 'original': [start, end], 'bytes': len(candidate),
            'sha256': sha256(candidate).hexdigest(), 'wrong_order_rejected': mutation}


def check_composition(source, span_map):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    return [
        check_join(source, original, 'prefetch', 1, 93402, 96917),
        check_join(source, original, 'tail', 4, 185404, 196418),
    ]


if __name__ == '__main__':
    main(check_composition)
