# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify a probe's owned K0 intervals and assemble three independent outputs."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess
from tempfile import mkdtemp

from artifact_compare import compare_artifact_sets, require_equal_bytes, sha256 as file_sha256


TRIPLE = 'amdgcn-amd-amdhsa'
CPU = 'gfx950'
FRESH_PROCESSES = 3
GENERATIONS_PER_PROCESS = 2


def read_reference(span_map, owner, region_count):
    mapping = json.loads(span_map.read_text())
    original = (span_map.parent / mapping['reference']).read_bytes()
    digest = sha256(original).hexdigest()
    if digest != mapping['sha256']:
        raise ValueError('K0 source does not match its pinned digest')
    spans = []
    for span in mapping['spans']:
        if span['owner'] != owner:
            continue
        start, stop = span['start_byte'], span['end_byte']
        if not 0 <= start < stop <= len(original) or (spans and start < spans[-1]['end_byte']):
            raise ValueError(f"invalid K0 ownership interval for {span['region']}")
        expected = original[start:stop]
        if sha256(expected).hexdigest() != span['sha256']:
            raise ValueError(f"K0 ownership digest mismatch for {span['region']}")
        spans.append({**span, 'expected': expected})
    if len(spans) != region_count:
        raise ValueError(f'{owner}: expected {region_count} intervals, found {len(spans)}')
    return digest, spans


def verify_intervals(source, spans, owner):
    if not source.startswith(b'.text\n'):
        raise ValueError('probe must start with the .text section')
    prefix = owner.lower().replace('-', '').encode()
    marker_pattern = rb'^' + re.escape(prefix) + rb'_span_([0-9]+)_(begin|end):\n'
    markers = list(re.finditer(marker_pattern, source, re.MULTILINE))
    expected_markers = [(str(index).encode(), side)
                        for index in range(len(spans)) for side in (b'begin', b'end')]
    actual_markers = [marker.groups() for marker in markers]
    if actual_markers != expected_markers:
        raise ValueError(f'expected ordered unique {owner} marker pairs, found {actual_markers}')
    proof = []
    for index, span in enumerate(spans):
        first, last = markers[2 * index].end(), markers[2 * index + 1].start()
        candidate = source[first:last]
        require_equal_bytes(span['expected'], candidate,
                            f"{owner} span {index} lines {span['first_line']}-{span['last_line']} ({span['region']})")
        proof.append({
            'index': index, 'region': span['region'],
            'lines': [span['first_line'], span['last_line']],
            'original': [span['start_byte'], span['end_byte']], 'candidate': [first, last],
            'bytes': len(candidate), 'sha256': span['sha256'],
        })
    return proof


def assemble_and_check(run, assembler, readobj, stem):
    subprocess.run([assembler, f'-triple={TRIPLE}', f'-mcpu={CPU}', '-filetype=obj',
                    f'{stem}.s', '-o', f'{stem}.o'], check=True, cwd=run)
    info = subprocess.check_output(
        [readobj, '--file-headers', '--relocations', f'{stem}.o'], cwd=run)
    (run / f'{stem}.elf').write_bytes(info)
    if (b'Machine: EM_AMDGPU' not in info or b'EF_AMDGPU_MACH_AMDGCN_GFX950' not in info
            or b'Relocations [\n]' not in info):
        raise ValueError(f'expected a gfx950 AMDGPU object with no relocations in {run}')


def main(check_composition=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'span-map', 'llvm-mc', 'llvm-readobj', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--owner', required=True)
    parser.add_argument('--region-count', type=int, required=True)
    parser.add_argument('--stem', required=True)
    parser.add_argument('--report', type=Path,
                        help='also write the verification report to this stable path')
    options = parser.parse_args()
    owner, stem = options.owner, options.stem
    digest, spans = read_reference(options.span_map, owner, options.region_count)
    options.output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix=stem + '-', dir=options.output)).resolve()
    program, assembler, readobj = (path.resolve() for path in
                                   (options.program, options.llvm_mc, options.llvm_readobj))
    first_run = work / 'run-0'
    for repeat in range(FRESH_PROCESSES):
        run = work / f'run-{repeat}'
        run.mkdir()
        source = subprocess.check_output([program, '--verify-repeatability'], cwd=run)
        (run / f'{stem}.s').write_bytes(source)
        proof = verify_intervals(source, spans, owner)
        if check_composition is not None:
            composition = check_composition(source, options.span_map)
        assemble_and_check(run, assembler, readobj, stem)
        if repeat:
            compare_artifact_sets(first_run, run)

    report = {
        'owner': owner, 'reference_sha256': digest, 'spans': proof,
        'matched_bytes': sum(span['bytes'] for span in proof),
        'fresh_processes': FRESH_PROCESSES, 'generations_per_process': GENERATIONS_PER_PROCESS,
        'target': {'triple': TRIPLE, 'cpu': CPU},
        'artifacts': {name: file_sha256(first_run / name)
                      for name in (f'{stem}.s', f'{stem}.o', f'{stem}.elf')},
    }
    if check_composition is not None:
        report['composition'] = composition
    report_text = json.dumps(report, indent=2) + '\n'
    (work / 'result.json').write_text(report_text)
    if options.report is not None:
        options.report.parent.mkdir(parents=True, exist_ok=True)
        options.report.write_text(report_text)
    print(f"Verified {len(spans)} {owner} intervals ({report['matched_bytes']} bytes) and identical gfx950 "
          f'objects across {FRESH_PROCESSES} fresh processes. Evidence in {work}')


if __name__ == '__main__':
    main()
