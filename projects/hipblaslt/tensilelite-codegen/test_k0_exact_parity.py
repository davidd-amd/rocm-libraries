# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare unmodified K0 assembly bytes with the pinned original."""

import argparse
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp

from artifact_compare import (ArtifactByteMismatch, ArtifactSetMismatch, compare_artifact_sets,
                              sha256)
from test_k0_composition import (ASSEMBLY, artifact_hashes, assemble, prepare_run, read_reference)
from test_mapped_probe import CPU, TRIPLE


def stage(directory, source):
    directory.mkdir(parents=True)
    (directory / ASSEMBLY).write_bytes(source)
    return directory


def byte_value(value):
    return 'EOF' if value is None else f'0x{value:02x}'


def mismatch_record(error, reference, spans=()):
    if isinstance(error, ArtifactSetMismatch):
        return {'kind': 'file-set-mismatch', 'missing': error.missing, 'added': error.added}
    offset = error.byte_offset
    owner = next((span for span in spans if span['start_byte'] <= offset < span['end_byte']), None)
    return {'kind': 'byte-mismatch', 'path': error.path, 'byte_offset': offset,
            'expected': byte_value(error.expected), 'actual': byte_value(error.actual),
            'reference_line': reference.count(b'\n', 0, offset)+1,
            'owner': owner['owner'] if owner else None, 'region': owner['region'] if owner else None}


def compare(reference, candidate, source, spans, report):
    try:
        compare_artifact_sets(reference, candidate)
    except (ArtifactSetMismatch, ArtifactByteMismatch) as error:
        report['comparison'] = mismatch_record(error, source, spans)
        raise
    report['comparison'] = {'kind': 'match'}


def verify_mutations(reference, source, cases, work, spans=()):
    outcomes = {}
    for name, content, expected in cases:
        candidate = stage(work / name, content)
        try:
            compare_artifact_sets(reference, candidate)
        except ArtifactByteMismatch as error:
            actual = (error.byte_offset, error.expected, error.actual)
            if error.path != ASSEMBLY or actual != expected:
                raise ValueError(f'{name}: expected {ASSEMBLY} {expected}, got {error}') from error
            outcomes[name] = mismatch_record(error, source, spans)
        else:
            if expected is not None:
                raise ValueError(f'{name}: comparator accepted changed assembly')
            outcomes[name] = {'kind': 'match'}
    return outcomes


def mutation_checks(work, reference, candidate, source, spans):
    mock = b'abc'
    mock_reference = stage(work / 'three-byte' / 'reference', mock)
    mock_results = verify_mutations(mock_reference, mock, (
        ('match', b'abc', None),
        ('changed', b'axc', (1, 0x62, 0x78)),
        ('truncated', b'ab', (2, 0x63, None)),
        ('appended', b'abc\n', (3, None, 0x0a)),
    ), work / 'three-byte' / 'candidates')
    # Keep the substitution purely textual so this check also catches whitespace drift.
    if not source.startswith(b'\n') or not source.endswith(b'\n'):
        raise ValueError('the pinned K0 mutation fixture expects boundary newlines')
    real_results = verify_mutations(reference, source, (
        ('changed', b' '+candidate[1:], (0, 0x0a, 0x20)),
        ('truncated', candidate[:-1], (len(source)-1, 0x0a, None)),
        ('appended', candidate+b'\n', (len(source), None, 0x0a)),
    ), work / 'generated', spans)
    for name, owner in (('changed', spans[0]['owner']), ('truncated', spans[-1]['owner']), ('appended', None)):
        if real_results[name]['owner'] != owner:
            raise ValueError(f'{name}: wrong reference span attribution')
    return {'three-byte-fixture': mock_results, 'generated-assembly': real_results}


def tools(args):
    result = {role: {'path': str(path), 'sha256': sha256(path)}
              for role, path in (('generator', args.program), ('llvm-mc', args.llvm_mc),
                                 ('llvm-readobj', args.llvm_readobj))}
    for role, path in (('llvm-mc', args.llvm_mc), ('llvm-readobj', args.llvm_readobj)):
        result[role]['version'] = subprocess.check_output([path, '--version'], text=True).splitlines()[0].strip()
    return result


def source_checkout():
    try:
        result = subprocess.run(['git', '-C', str(Path(__file__).resolve().parent), 'rev-parse', 'HEAD'],
                                capture_output=True, text=True)
    except FileNotFoundError:
        return None
    return result.stdout.strip() if result.returncode == 0 else None


def run_parity(args, work, report):
    report['tools'] = tools(args)
    report['source_checkout_head'] = source_checkout()
    source, spans, request = read_reference(args.span_map)
    reference_source = args.span_map.parent / json.loads(args.span_map.read_text())['reference']
    reference = stage(work / 'reference', source)
    reference_hashes = artifact_hashes(reference)
    candidate_run = work / 'candidate'
    candidate = candidate_run / 'artifacts'
    report['reference'] = {'path': str(reference_source), 'sha256': reference_hashes[ASSEMBLY],
                           'request': request, 'span_map': str(args.span_map)}
    report['invocation'] = {'argv': [str(args.program), '--emit-k0', str(candidate / ASSEMBLY)],
                            'cwd': str(candidate_run / 'cwd')}
    report['inventories'] = {'reference': {'directory': str(reference), 'sha256': reference_hashes},
                             'candidate': {'directory': str(candidate)}}
    try:
        prepare_run(work, 'candidate', '--emit-k0', args.program)
    except (ValueError, subprocess.CalledProcessError) as error:
        report['generation_failure'] = str(error)
        compare(reference, candidate, source, spans, report)
        raise
    finally:
        report['inventories']['candidate']['sha256'] = artifact_hashes(candidate)
    compare(reference, candidate, source, spans, report)

    emitted = (candidate / ASSEMBLY).read_bytes()
    report['mutations'] = mutation_checks(work / 'mutations', reference, emitted, source, spans)
    validation = [stage(work / 'validation' / f'run-{index}', emitted) for index in range(2)]
    report['validation'] = {'directories': [str(directory) for directory in validation], 'repeated': False}
    for directory in validation:
        assemble(directory, args)
    compare_artifact_sets(*validation)
    report['validation'].update(sha256={name: digest for name, digest in artifact_hashes(validation[0]).items()
                                        if name != ASSEMBLY}, repeated=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'span-map', 'llvm-mc', 'llvm-readobj', 'output', 'report'):
        parser.add_argument('--'+name, required=True, type=lambda arg: Path(arg).resolve())
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='k0-exact-parity-', dir=args.output))
    report = {'target': {'triple': TRIPLE, 'cpu': CPU}, 'passed': False}
    try:
        run_parity(args, work, report)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        report['failure'] = str(error)
        parser.exit(1, f'K0 exact parity: {error}\nEvidence in {work}\n')
    else:
        report['passed'] = True
    finally:
        evidence = json.dumps(report, indent=2) + '\n'
        (work / 'result.json').write_text(evidence)
        args.report.write_text(evidence)
    print(f'K0 assembly matches the original byte for byte. Evidence in {work}')


if __name__ == '__main__':
    main()
