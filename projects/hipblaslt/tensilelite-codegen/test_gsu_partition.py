# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the exact order of split setup and tail ownership with their consumers."""

from hashlib import sha256
import json
import re

from artifact_compare import require_equal_bytes
from test_mapped_probe import main


PROBE_MARKER = re.compile(rb'^tl(?:05|08a|08b|09)_(?:span_[0-9]+|tail)_(?:begin|end):\n', re.MULTILINE)


def check_composition(source, span_map):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    proof = []
    for name, start, end in [('setup', 55040, 93402), ('tail', 183002, 196418)]:
        begin = f'tl09_{name}_begin:\n'.encode()
        finish = f'tl09_{name}_end:\n'.encode()
        if source.count(begin) != 1 or source.count(finish) != 1:
            raise ValueError(f'TL-09 {name}: expected unique composition markers')
        # Strip only the synthetic program markers. Leave the assembly bytes untouched.
        between = source.split(begin)[1].split(finish)[0]
        candidate = PROBE_MARKER.sub(b'', between)
        require_equal_bytes(original[start:end], candidate, f'TL-09 composed {name}')
        proof.append({'region': name, 'original': [start, end], 'bytes': len(candidate),
                      'sha256': sha256(candidate).hexdigest()})
    return proof


if __name__ == '__main__':
    main(check_composition)
