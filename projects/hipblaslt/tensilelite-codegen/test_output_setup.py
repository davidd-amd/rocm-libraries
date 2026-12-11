# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the full output setup intervals and their order with reduction and GSU."""

from hashlib import sha256
import json
import re

from artifact_compare import ArtifactMismatch, require_equal_bytes
from test_mapped_probe import main


PROBE_MARKER = re.compile(
    rb'^tl(?:07a_span_[0-9]+|08b_(?:span_[0-9]+|tail)|09_(?:span_[0-9]+|tail)|10_span_[0-9]+)_(?:begin|end):\n',
    re.MULTILINE,
)


def composed_window(source, name):
    begin = f'tl07a_{name}_begin:\n'.encode()
    end = f'tl07a_{name}_end:\n'.encode()
    if source.count(begin) != 1 or source.count(end) != 1 or source.index(begin) >= source.index(end):
        raise ValueError(f'TL-07a {name}: expected ordered composition markers')
    return PROBE_MARKER.sub(b'', source.split(begin)[1].split(end)[0])


def check_mutations(optimized, ordinary):
    changed_store, count = re.subn(rb'^buffer_store_dword v\d+,', b'buffer_store_dword v31,',
                                  optimized, count=1, flags=re.MULTILINE)
    if count != 1:
        raise ValueError('expected an optimized D store to mutate')

    # Exchange the two LDS write destinations in the direct-output staging block.
    before, join, staging = ordinary.partition(b'label_GSU_5:\n')
    write = rb'(^ds_write_b32 [^\n]+ offset:)(0|1024)(?=\s)'
    changed_lds, count = re.subn(write, lambda match: match[1] + (b'1024' if match[2] == b'0' else b'0'),
                                staging, count=2, flags=re.MULTILINE)
    if not join or count != 2:
        raise ValueError('expected bias and scale LDS writes to mutate')

    for name, expected, candidate in [('optimized store register', optimized, changed_store),
                                       ('bias and scale LDS destinations', ordinary, before+join+changed_lds)]:
        try:
            require_equal_bytes(expected, candidate, name)
        except ArtifactMismatch:
            continue
        raise ValueError(f'TL-07a accepted changed {name}')


def check_composition(source, span_map):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    windows = [('optimized', 125748, 183002), ('ordinary', 183002, 215043)]
    proof = []
    candidates = []
    for name, start, end in windows:
        candidate = composed_window(source, name)
        require_equal_bytes(original[start:end], candidate, f'TL-07a composed {name}')
        candidates.append(candidate)
        proof.append({'region': name, 'original': [start, end], 'bytes': len(candidate),
                      'sha256': sha256(candidate).hexdigest()})
    check_mutations(*candidates)
    return proof


if __name__ == '__main__':
    main(check_composition)
