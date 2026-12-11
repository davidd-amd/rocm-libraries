"""Assemble the packed route and compare its two owned intervals with K0."""

import json
from pathlib import Path
import subprocess
import sys
from tempfile import mkdtemp

from artifact_compare import compare_artifact_sets, require_equal_bytes, sha256


def locate(source, start_marker, end_marker):
    start = source.index(start_marker)
    end = source.index(end_marker, start + len(start_marker))
    return source[start:end]


def main(generator, assembler, span_file, output):
    spans = json.loads(span_file.read_text())
    reference_path = span_file.parent / spans['reference']
    if sha256(reference_path) != spans['sha256']:
        raise ValueError('pinned reference hash mismatch')
    reference = reference_path.read_bytes()
    owned = [span for span in spans['spans'] if span['owner'] == 'TL-03']
    if len(owned) != 2:
        raise ValueError('grouped route must own the instruction block and join label')
    output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='grouped-', dir=output))
    for index in range(3):
        run = work / str(index)
        run.mkdir()
        source = subprocess.check_output([generator, '--probe'])
        (run / 'probe.s').write_bytes(source)
        subprocess.run([assembler, '-triple=amdgcn-amd-amdhsa', '-mcpu=gfx950',
                        '-filetype=obj', 'probe.s', '-o', 'probe.o'], check=True, cwd=run)
        for interval, candidate in zip(owned, (
            locate(source, b'label_MultiGemm:\n', b'label_LoadExternalStruct:\n'),
            locate(source, b'label_MultiGemmEnd:\n', b's_endpgm\n'),
        ), strict=True):
            require_equal_bytes(reference[interval['start_byte']:interval['end_byte']],
                                candidate, interval['region'])
        if index:
            compare_artifact_sets(work / '0', run)
    print(f'Two exact reference intervals and three repeatable probe artifacts at {work}')


if __name__ == '__main__':
    main(*map(lambda value: Path(value).resolve(), sys.argv[1:]))
