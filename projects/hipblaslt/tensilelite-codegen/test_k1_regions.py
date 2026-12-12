# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare generated K1 regions with the independently captured original."""

import argparse
from hashlib import sha256
from itertools import accumulate
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp

from artifact_compare import compare_artifact_sets, require_equal_bytes


REGIONS = {
    'entry': (1, 543),
    'ordinary-launch': (544, 706),
    'grouped': (707, 807),
    'grouped-launch': (808, 989),
    'tile-grid': (990, 1185),
    'read-addresses': (1186, 1416),
    'reduction-setup': (1417, 1533),
    'prefetch': (1534, 1547),
    'pre-main': (1548, 1699),
    'main': (1700, 1901),
    'optimized-no-load': (1902, 2051),
    'optimized-output': (2052, 2661),
    'ordinary-no-load': (2662, 2707),
    'tail': (2708, 3076),
    'ordinary-output-arguments': (3077, 3111),
    'edge-shift': (3112, 3538),
    'ordinary-remap': (3539, 3599),
    'workspace-output': (3600, 3848),
    'ordinary-output-setup': (3849, 3945),
    'ordinary-full-beta-zero': (3946, 4410),
    'ordinary-n-edge-beta-zero': (4411, 5066),
    'ordinary-m-edge-beta-zero': (5067, 5934),
    'ordinary-beta-active-dispatch': (5935, 5952),
    'ordinary-full-beta-active': (5953, 6453),
    'ordinary-n-edge-beta-active': (6454, 7175),
    'ordinary-m-edge-beta-active': (7176, 8235),
    'kernel-end': (8236, 8239),
}
ASSEMBLY_PROBES = {'reduction': 'assemble', 'entry': 'assemble-entry',
                   'output': 'assemble-output', 'tail': 'assemble-tail'}
K1_ASSEMBLY_SHA256 = 'afc353a0552a6ad28d1e134c765f3773d9d513423ab5a17d0bbcf3b53d10e790'


def run_checks(program, fixture, llvm_mc, llvm_readobj, output):
    capture = json.loads((fixture / 'capture.json').read_bytes())
    provenance = json.loads((fixture / 'k1-symbol.json').read_bytes())
    source = (fixture / 'kernel.s').read_bytes()
    if (len(source) != capture['assembly_bytes']
            or sha256(source).hexdigest() != K1_ASSEMBLY_SHA256
            or capture['assembly_sha256'] != K1_ASSEMBLY_SHA256
            or provenance['source_commit'] != capture['source_revision']
            or provenance['solution_index'] != capture['solution_index']
            or provenance['logic_sha256'] != capture['logic_sha256']
            or sha256((fixture / 'solution.yaml').read_bytes()).hexdigest() != capture['logic_sha256']):
        raise ValueError('the K1 assembly or solution no longer matches the pinned capture')
    lines = source.splitlines(keepends=True)
    offsets = list(accumulate(map(len, lines), initial=0))
    gaps = []
    expected_line = 1
    for first, last in REGIONS.values():
        if not expected_line <= first <= last <= len(lines):
            raise ValueError(f'K1 region {first}–{last} overlaps another region or falls outside the reference')
        if expected_line < first:
            gaps.append({'lines': [expected_line, first - 1],
                         'byte_range': [offsets[expected_line - 1], offsets[first - 1]]})
        expected_line = last + 1
    if expected_line <= len(lines):
        gaps.append({'lines': [expected_line, len(lines)],
                     'byte_range': [offsets[expected_line - 1], len(source)]})
    output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='k1-regions-', dir=output))
    locations = []
    verified = {}
    for repeat in range(3):
        artifacts = work / f'run-{repeat}'
        artifacts.mkdir()
        locations.append(artifacts)
        for region, (first, last) in REGIONS.items():
            actual = subprocess.check_output([program, region, provenance['symbol']], cwd=artifacts)
            (artifacts / f'{region}.s').write_bytes(actual)
            expected = b''.join(lines[first - 1:last])
            require_equal_bytes(expected, actual, f'K1 {region} lines {first}–{last}')
            verified[region] = {'lines': [first, last], 'bytes': len(actual),
                                'byte_range': [offsets[first - 1], offsets[last]],
                                'sha256': sha256(actual).hexdigest()}
        for name, mode in ASSEMBLY_PROBES.items():
            assembly = subprocess.check_output([program, mode, provenance['symbol']], cwd=artifacts)
            stem = f'{name}-probe'
            (artifacts / f'{stem}.s').write_bytes(assembly)
            subprocess.run([llvm_mc, '-triple=amdgcn-amd-amdhsa', '-mcpu=gfx950', '-filetype=obj',
                            f'{stem}.s', '-o', f'{stem}.o'], cwd=artifacts, check=True)
            info = subprocess.check_output([llvm_readobj, '--file-headers', '--sections', '--notes',
                                            f'{stem}.o'], cwd=artifacts)
            if b'EF_AMDGPU_MACH_AMDGCN_GFX950' not in info:
                raise ValueError(f'K1 {name} probe object does not target gfx950')
            if name == 'entry' and (b'.kernarg_segment_size: 144' not in info
                                    or b'.max_flat_workgroup_size: 64' not in info):
                raise ValueError('K1 entry probe lost its launch ABI')
            (artifacts / f'{stem}.elf').write_bytes(info)
        if repeat:
            compare_artifact_sets(locations[0], artifacts)

    files = {path.name: sha256(path.read_bytes()).hexdigest() for path in sorted(locations[0].iterdir())}
    return {'passed': True, 'reference_sha256': K1_ASSEMBLY_SHA256, 'reference_bytes': len(source),
            'regions': verified, 'unverified_intervals': gaps,
            'exact_region_bytes': sum(item['bytes'] for item in verified.values()),
            'fresh_process_runs': len(locations), 'artifacts': files, 'sample_directory': str(locations[0])}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'fixture', 'llvm-mc', 'llvm-readobj', 'output', 'report'):
        parser.add_argument('--' + name, required=True, type=lambda arg: Path(arg).resolve())
    args = parser.parse_args()
    result = run_checks(args.program, args.fixture, args.llvm_mc, args.llvm_readobj, args.output)
    args.report.write_text(json.dumps(result, indent=2) + '\n')
    print(f"K1 regions matched {result['exact_region_bytes']} bytes and assembled for gfx950")


if __name__ == '__main__':
    main()
