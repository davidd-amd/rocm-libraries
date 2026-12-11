# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify each owned K0 reduction interval and assemble three independent outputs."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess
from tempfile import mkdtemp

from artifact_compare import compare_artifact_sets, require_equal_bytes, sha256 as file_sha256


MARKER = re.compile(rb'^tl07_span_([0-9]+)_(begin|end):\n', re.MULTILINE)
TRIPLE = 'amdgcn-amd-amdhsa'
CPU = 'gfx950'
FRESH_PROCESSES = 3
GENERATIONS_PER_PROCESS = 2


def read_reference(span_map):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    digest = sha256(original).hexdigest()
    if digest != mapping['sha256']:
        raise ValueError('K0 source does not match its pinned digest')
    spans = []
    for span in mapping['spans']:
        if span['owner'] != 'TL-07':
            continue
        start, stop = span['start_byte'], span['end_byte']
        if not 0 <= start < stop <= len(original) or (spans and start < spans[-1]['end_byte']):
            raise ValueError(f"invalid K0 ownership interval for {span['region']}")
        expected = original[start:stop]
        if sha256(expected).hexdigest() != span['sha256']:
            raise ValueError(f"K0 ownership digest mismatch for {span['region']}")
        spans.append({**span, 'expected': expected})
    if len(spans) != 10:
        raise ValueError(f'expected 10 owned reduction intervals, found {len(spans)}')
    return digest, spans


def verify_intervals(source, spans):
    if not source.startswith(b'.text\n'):
        raise ValueError('reduction probe must start with the .text section')
    markers = list(MARKER.finditer(source))
    expected_markers = [(str(index).encode(), side)
                        for index in range(len(spans)) for side in (b'begin', b'end')]
    actual_markers = [marker.groups() for marker in markers]
    if actual_markers != expected_markers:
        raise ValueError(f'expected ordered unique TL-07 marker pairs, found {actual_markers}')
    proof = []
    for index, span in enumerate(spans):
        first, last = markers[2 * index].end(), markers[2 * index + 1].start()
        candidate = source[first:last]
        require_equal_bytes(span['expected'], candidate,
                            f"TL-07 span {index} lines {span['first_line']}-{span['last_line']} ({span['region']})")
        proof.append({
            'index': index, 'region': span['region'],
            'lines': [span['first_line'], span['last_line']],
            'original': [span['start_byte'], span['end_byte']], 'candidate': [first, last],
            'bytes': len(candidate), 'sha256': span['sha256'],
        })
    return proof


def assemble_and_check(run, assembler, readobj):
    subprocess.run([assembler, f'-triple={TRIPLE}', f'-mcpu={CPU}', '-filetype=obj',
                    'reduction.s', '-o', 'reduction.o'], check=True, cwd=run)
    info = subprocess.check_output(
        [readobj, '--file-headers', '--relocations', 'reduction.o'], cwd=run)
    (run / 'reduction.elf').write_bytes(info)
    if (b'Machine: EM_AMDGPU' not in info or b'EF_AMDGPU_MACH_AMDGCN_GFX950' not in info
            or b'Relocations [\n]' not in info):
        raise ValueError(f'expected a gfx950 AMDGPU object with no relocations in {run}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'span-map', 'llvm-mc', 'llvm-readobj', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--report', type=Path,
                        help='also write the verification report to this stable path')
    options = parser.parse_args()
    digest, spans = read_reference(options.span_map)
    options.output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='reduction-', dir=options.output)).resolve()
    program, assembler, readobj = (path.resolve() for path in
                                   (options.program, options.llvm_mc, options.llvm_readobj))
    first_run = work / 'run-0'
    for repeat in range(FRESH_PROCESSES):
        run = work / f'run-{repeat}'
        run.mkdir()
        source = subprocess.check_output([program, '--verify-repeatability'], cwd=run)
        (run / 'reduction.s').write_bytes(source)
        proof = verify_intervals(source, spans)
        assemble_and_check(run, assembler, readobj)
        if repeat:
            compare_artifact_sets(first_run, run)

    report = {
        'owner': 'TL-07', 'reference_sha256': digest, 'spans': proof,
        'matched_bytes': sum(span['bytes'] for span in proof),
        'fresh_processes': FRESH_PROCESSES, 'generations_per_process': GENERATIONS_PER_PROCESS,
        'target': {'triple': TRIPLE, 'cpu': CPU},
        'artifacts': {name: file_sha256(first_run / name)
                      for name in ('reduction.s', 'reduction.o', 'reduction.elf')},
    }
    report_text = json.dumps(report, indent=2) + '\n'
    (work / 'result.json').write_text(report_text)
    if options.report is not None:
        options.report.parent.mkdir(parents=True, exist_ok=True)
        options.report.write_text(report_text)
    print(f"Verified all ten TL-07 intervals ({report['matched_bytes']} bytes) and identical gfx950 "
          f'objects across {FRESH_PROCESSES} fresh processes. Evidence in {work}')


if __name__ == '__main__':
    main()
