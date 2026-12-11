# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check coverage anchors and the complete K0 argument route spans."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp

from artifact_compare import require_equal_bytes, sha256 as file_sha256
from test_k0_composition import (ASSEMBLY, artifact_hashes, assemble, prepare_run, read_reference)
from test_k0_exact_parity import source_checkout, tools
from test_mapped_probe import CPU


ROUTE_OWNERS = {'TL-03a', 'TL-03', 'TL-04a', 'TL-05'}
ROUTE_CASES = {
    'ordinary-inline': ('host-selectable', 'inline', 0, 'strided'),
    'grouped-packed': ('synthetic', 'grouped-packed', 1, 'grouped'),
    'external-record': ('synthetic', 'external-record', 2, 'grouped'),
    'pointer-array': ('host-selectable', 'pointer-array', 3, 'pointer-array'),
}
INPUT_FIELDS = {'route', 'arg_type', 'batch_kind', 'split_count', 'scaling',
                'bias', 'activation', 'tile', 'tail'}


def check_cases(matrix, request, reference, spans, tested):
    expected_reference = {
        'solution_index': request['solution_index'], 'target': CPU,
        'writer_commit': request['source_commit'], 'logic_sha256': request['logic_sha256'],
        'assembly_sha256': sha256(reference).hexdigest(),
    }
    if matrix['schema_version'] != 1 or matrix['reference'] != expected_reference:
        raise ValueError('coverage matrix names a different K0 generation request')
    lines = reference.decode().splitlines()
    by_region = {span['region']: span for span in spans}
    cases, covered, mapped, audited = {}, set(), set(), set()
    for row in matrix['cases']:
        name = row['id']
        if not name or name in cases or not row['owner'] or not row['expectation']:
            raise ValueError(f'invalid or duplicate case: {name!r}')
        inputs = row['inputs']
        if not INPUT_FIELDS <= inputs.keys():
            raise ValueError(f'{name}: missing inputs {sorted(INPUT_FIELDS - inputs.keys())}')
        availability = row['availability']
        kind = availability['kind']
        if kind not in ('host-selectable', 'synthetic') or not availability['predicate'] or not availability['source']:
            raise ValueError(f'{name}: expected a host reachability decision with source evidence')
        if any(not source['file'] or source['line'] < 1 or not source['symbol']
               for source in availability['source']):
            raise ValueError(f'{name}: invalid host source location')
        regions = row['spans']
        if not regions or len(set(regions)) != len(regions) or not row['anchors']:
            raise ValueError(f'{name}: expected mapped regions and reference anchors')
        intervals = [by_region[region] for region in regions]
        mapped.update(regions)
        for anchor in row['anchors']:
            line, statement = anchor['line'], anchor['text']
            if (not any(span['first_line'] <= line <= span['last_line'] for span in intervals)
                    or not statement.strip() or statement not in lines[line - 1]):
                raise ValueError(f'{name}: invalid reference anchor at line {line}: {statement!r}')
        status, unit = row['status'], row['unit_case']
        if status == 'passed':
            route = (kind, inputs['route'], inputs['arg_type'], inputs['batch_kind'])
            if (name != unit or unit not in tested or row['owner'] != 'TL-12a'
                    or route != ROUTE_CASES.get(unit) or inputs['split_count'] != 1):
                raise ValueError(f'{name}: passing row must match the named direct test and host route')
            audited.add(unit)
            covered.update(regions)
        elif status != 'pending' or (unit is not None and unit not in tested):
            raise ValueError(f'{name}: invalid status or unit-test case')
        cases[name] = dict(row, assembly_spans='match')
    required = {span['region'] for span in spans if span['owner'] in ROUTE_OWNERS}
    if audited != ROUTE_CASES.keys() or not required <= covered:
        raise ValueError(f'missing direct route tests or complete argument spans: {sorted(required - covered)}')
    return cases, [span for span in spans if span['region'] in mapped]


def run_audit(args, work, report):
    matrix_bytes = args.matrix.read_bytes()
    matrix = json.loads(matrix_bytes)
    reference, spans, request = read_reference(args.span_map)
    tested = subprocess.check_output([args.unit_test], text=True).splitlines()
    if sorted(tested) != sorted(ROUTE_CASES):
        raise ValueError(f'expected each direct argument test to run once, got {tested}')
    cases, used_spans = check_cases(matrix, request, reference, spans, set(tested))
    artifacts = prepare_run(work, 'candidate', '--emit-k0', args.program)
    candidate = (artifacts / ASSEMBLY).read_bytes()
    results = []
    for span in used_spans:
        start, stop = span['start_byte'], span['end_byte']
        require_equal_bytes(reference[start:stop], candidate[start:stop], span['region'])
        results.append({'region': span['region'], 'owner': span['owner'], 'offset': start,
                        'bytes': stop - start, 'sha256': span['sha256']})
    assemble(artifacts, args)
    toolchain = tools(args)
    toolchain['unit-test'] = {'path': str(args.unit_test), 'sha256': file_sha256(args.unit_test)}
    report.update(reference=matrix['reference'], matrix=str(args.matrix),
                  matrix_sha256=sha256(matrix_bytes).hexdigest(), tools=toolchain,
                  tested_unit_cases=tested, spans=results, cases=list(cases.values()),
                  artifacts_dir=str(artifacts), artifact_sha256=artifact_hashes(artifacts))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'unit-test', 'matrix', 'span-map', 'llvm-mc', 'llvm-readobj', 'output', 'report'):
        parser.add_argument('--' + name, required=True, type=lambda arg: Path(arg).resolve())
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='argument-route-audit-', dir=args.output))
    report = {'product_revision': source_checkout(), 'passed': False}
    try:
        run_audit(args, work, report)
        report['passed'] = True
    except (OSError, KeyError, ValueError, subprocess.CalledProcessError) as error:
        report['failure'] = str(error)
        parser.exit(1, f'K0 argument route audit: {error}\nEvidence in {work}\n')
    finally:
        evidence = json.dumps(report, indent=2) + '\n'
        (work / 'result.json').write_text(evidence)
        args.report.write_text(evidence)
    print(f"Checked {len(report['cases'])} argument coverage records against K0. Evidence in {work}")


if __name__ == '__main__':
    main()
