# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp

from artifact_compare import require_equal_bytes, compare_artifact_sets


def main():
    parser = argparse.ArgumentParser()
    for name in ('program', 'span-map', 'llvm-mc', 'llvm-readobj', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    options = parser.parse_args()
    mapping = json.loads(options.span_map.read_text())
    original = (options.span_map.parent / mapping['reference']).read_bytes()
    if sha256(original).hexdigest() != mapping['sha256']:
        raise ValueError('K0 source does not match its pinned digest')
    spans = [item for item in mapping['spans'] if item['owner'] == 'TL-05']
    if len(spans) != 5:
        raise ValueError('expected five owned batch transport spans')
    options.output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='batch-transport-', dir=options.output))
    proof = {}
    for repeat in range(3):
        run = work / f'run-{repeat}'
        run.mkdir()
        source = subprocess.check_output([options.program])
        (run / 'batch-transport.s').write_bytes(source)
        for index, span in enumerate(spans):
            begin = f'tl05_span_{index}_begin:\n'.encode()
            end = f'tl05_span_{index}_end:\n'.encode()
            if source.count(begin) != 1 or source.count(end) != 1:
                raise ValueError(f'expected one marker pair for span {index}')
            first = source.index(begin) + len(begin)
            last = source.index(end, first)
            candidate = source[first:last]
            name = span['region']
            start, stop = span['start_byte'], span['end_byte']
            expected = original[start:stop]
            if sha256(expected).hexdigest() != span['sha256']:
                raise ValueError(f'K0 ownership digest mismatch for {name}')
            require_equal_bytes(expected, candidate, name)
            proof[name] = {'original': [start, stop], 'candidate': [first, last],
                           'bytes': len(candidate), 'sha256': span['sha256']}
        subprocess.run([options.llvm_mc, '-triple=amdgcn-amd-amdhsa', '-mcpu=gfx950', '-filetype=obj',
                        'batch-transport.s', '-o', 'batch-transport.o'], check=True, cwd=run)
        info = subprocess.check_output([options.llvm_readobj, '--file-headers', '--relocations',
                                        'batch-transport.o'], cwd=run)
        if b'EF_AMDGPU_MACH_AMDGCN_GFX950' not in info or b'Relocations [\n]' not in info:
            raise ValueError('expected a gfx950 object without unresolved branch targets')
        if repeat:
            compare_artifact_sets(work / 'run-0', run)
    (work / 'result.json').write_text(json.dumps({'spans': proof, 'fresh_processes': 3}, indent=2) + '\n')
    print(f'All five exact K0 batch transport spans assemble on gfx950. Evidence in {work}')


if __name__ == '__main__':
    main()
