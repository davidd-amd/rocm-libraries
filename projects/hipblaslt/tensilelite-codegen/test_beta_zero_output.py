# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the ordinary setup, workspace and beta-zero assembly in source order."""

from hashlib import sha256
import json
import re

from artifact_compare import ArtifactMismatch, require_equal_bytes
from test_mapped_probe import main


MARKER = re.compile(
    rb'^tl(?:07a_(?:span_[0-9]+|ordinary)|07b_span_0|08b_(?:span_[0-9]+|tail)|09_(?:span_[0-9]+|tail)'
    rb'|10_span_[0-9]+)_(?:begin|end):\n', re.MULTILINE,
)


def check_composition(source, span_map):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    begin, end = b'tl07a_ordinary_begin:\n', b'tl07b_span_0_end:\n'
    if source.count(begin) != 1 or source.count(end) != 1 or source.index(begin) >= source.index(end):
        raise ValueError('TL-07b: expected ordered composition markers')
    start = 183002
    composed = MARKER.sub(b'', source.split(begin)[1].split(end)[0])
    windows = [('ordinary output handoff', start, 302428), ('beta and tile dispatch', 215043, 216241),
               ('full tile', 216241, 252925), ('edge tile', 252925, 302428)]
    proof = []
    for name, first, last in windows:
        candidate = composed if first == start else composed[first - start:last - start]
        require_equal_bytes(original[first:last], candidate, f'TL-07b {name}')
        proof.append({'region': name, 'original': [first, last], 'bytes': len(candidate),
                      'sha256': sha256(candidate).hexdigest()})

    for name, first, last, old, new in (
        ('raw beta branch', 215043, 216241, b's_cbranch_scc0 label_GW_B1_GSU1',
         b's_cbranch_scc1 label_GW_B1_GSU1'),
        ('edge store clipping', 252925, 302428, b'v_cndmask_b32 v11, v6, v11',
         b'v_cndmask_b32 v11, v11, v11'),
    ):
        candidate = composed[first - start:last - start]
        if old not in candidate:
            raise ValueError(f'TL-07b: missing {name} mutation site')
        try:
            require_equal_bytes(original[first:last], candidate.replace(old, new, 1), name)
        except ArtifactMismatch:
            continue
        raise ValueError(f'TL-07b accepted changed {name}')
    return proof


if __name__ == '__main__':
    main(check_composition)
