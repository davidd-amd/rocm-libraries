# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the order of K0 workspace regions and their address producers."""

from hashlib import sha256
import json
import re

from artifact_compare import require_equal_bytes
from test_mapped_probe import main


PROBE_MARKER = re.compile(rb'^tl(?:05|10)_span_[0-9]+_(?:begin|end):\n', re.MULTILINE)


def check_composition(source, span_map):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    proof = []
    for name, start, end in [('address', 96917, 106747), ('store', 198424, 209749)]:
        begin = f'tl10_{name}_begin:\n'.encode()
        finish = f'tl10_{name}_end:\n'.encode()
        if source.count(begin) != 1 or source.count(finish) != 1:
            raise ValueError(f'TL-10 {name}: expected unique composition markers')
        candidate = PROBE_MARKER.sub(b'', source.split(begin)[1].split(finish)[0])
        require_equal_bytes(original[start:end], candidate, f'TL-10 composed {name}')
        proof.append({'region': name, 'original': [start, end], 'bytes': len(candidate),
                      'sha256': sha256(candidate).hexdigest()})
    return proof


if __name__ == '__main__':
    main(check_composition)
