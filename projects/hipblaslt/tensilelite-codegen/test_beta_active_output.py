# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify both ordinary beta paths and their shared exit in the generated probe."""

from hashlib import sha256
import json
import re

from artifact_compare import ArtifactMismatch, require_equal_bytes
from test_mapped_probe import main


MARKER = re.compile(
    rb'^tl(?:07a_(?:span_[0-9]+|ordinary)|07[bc]_span_0|08b_(?:span_[0-9]+|tail)'
    rb'|09_(?:span_[0-9]+|tail)|10_span_[0-9]+)_(?:begin|end):\n', re.MULTILINE,
)


def check_mutations(original, candidate):
    for name, old, new in (
        ('C buffer descriptor', b'buffer_load_dword v12, v8, s[sgprSrdC:',
         b'buffer_load_dword v12, v8, s[sgprSrdD:'),
        ('C load wait', b's_waitcnt lgkmcnt(0), vmcnt(1)', b's_waitcnt lgkmcnt(0), vmcnt(2)'),
        ('C edge clip', b'v_cndmask_b32 v12, v6, v12', b'v_cndmask_b32 v12, v12, v12'),
        ('shared exit', b'label_GW_End_2:\n', b'label_Missing_Exit:\n'),
    ):
        if old not in candidate:
            raise ValueError(f'TL-07c: missing {name} mutation site')
        try:
            require_equal_bytes(original, candidate.replace(old, new, 1), name)
        except ArtifactMismatch:
            continue
        raise ValueError(f'TL-07c accepted changed {name}')


def check_composition(source, span_map):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    begin, end = b'tl07a_ordinary_begin:\n', b'tl07c_exit_end:\n'
    if source.count(begin) != 1 or source.count(end) != 1 or source.index(begin) >= source.index(end):
        raise ValueError('TL-07c: expected ordered composition markers')
    start = 183002
    composed = MARKER.sub(b'', source.split(begin)[1].split(end)[0])
    windows = [('ordinary output and termination', start, 410345), ('tile dispatch', 302428, 303480),
               ('full tile', 303480, 351738), ('edge tile', 351738, 410205),
               ('shared exit and trailer', 410205, 410345)]
    proof = []
    for name, first, last in windows:
        candidate = composed if first == start else composed[first - start:last - start]
        require_equal_bytes(original[first:last], candidate, f'TL-07c {name}')
        proof.append({'region': name, 'original': [first, last], 'bytes': len(candidate),
                      'sha256': sha256(candidate).hexdigest()})
    check_mutations(original[302428:410221], composed[302428 - start:410221 - start])
    return proof


if __name__ == '__main__':
    main(check_composition)
