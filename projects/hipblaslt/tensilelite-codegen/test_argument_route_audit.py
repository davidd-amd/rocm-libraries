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
from test_k0_composition import (ASSEMBLY, LLVM_SPLIT_COUNT_REGION, artifact_hashes, assemble,
                                 prepare_run, read_reference, verify_llvm_split_count)
from test_k0_exact_parity import source_checkout, tools
from test_mapped_probe import CPU


ROUTE_OWNERS = {'TL-03a', 'TL-03', 'TL-04a', 'TL-05'}
ROUTE_CASES = {
    'ordinary-inline': ('host-selectable', 'inline', 0, 'strided'),
    'grouped-packed': ('synthetic', 'grouped-packed', 1, 'grouped'),
    'external-record': ('synthetic', 'external-record', 2, 'grouped'),
    'pointer-array': ('host-selectable', 'pointer-array', 3, 'pointer-array'),
}
FOLLOWUP_CASES = {
    'TL-12b': {'strided-batch-addresses', 'pointer-array-c-d-addresses', 'split-workspace'},
    'TL-12c': {'epilogue-variants'},
    'TL-12d': {'edge-tail', 'grouped-zero-n-stop', 'zero-k-output'},
    'TL-12e': {'pointer-array-zero-effective-k', 'pointer-array-alpha-zero-in-kernel',
               'split-edge-interaction'},
}
FOLLOWUP_SPAN_OWNERS = {
    'TL-12b': {'TL-05', 'TL-09', 'TL-10'},
    'TL-12c': {'TL-07a', 'TL-07b', 'TL-07c'},
}
INPUT_FIELDS = {'route', 'arg_type', 'batch_kind', 'split_count', 'scaling',
                'bias', 'activation', 'tile', 'tail'}


def check_cases(matrix, request, reference, spans, tested, owner='TL-12a'):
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
        if owner != 'TL-12a' and row['owner'] != owner:
            continue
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
        if status == 'passed' and row['owner'] == 'TL-12a':
            route = (kind, inputs['route'], inputs['arg_type'], inputs['batch_kind'])
            if (name != unit or unit not in tested or row['owner'] != 'TL-12a'
                    or route != ROUTE_CASES.get(unit) or inputs['split_count'] != 1):
                raise ValueError(f'{name}: passing row must match the named direct test and host route')
            audited.add(unit)
            covered.update(regions)
        elif row['owner'] == owner and owner != 'TL-12a':
            if status != 'passed' or unit != name or unit not in tested:
                raise ValueError(f'{name}: expected a passing named {owner} case')
            audited.add(unit)
        elif status == 'passed' and row['owner'] in FOLLOWUP_CASES:
            if unit != name or unit not in FOLLOWUP_CASES[row['owner']]:
                raise ValueError(f'{name}: unknown follow-up unit case')
        elif status != 'pending' or unit is not None:
            raise ValueError(f'{name}: invalid status or unit-test case')
        cases[name] = dict(row, assembly_spans='match')
    required = {span['region'] for span in spans if span['owner'] in ROUTE_OWNERS}
    if owner == 'TL-12a' and (audited != ROUTE_CASES.keys() or not required <= covered):
        raise ValueError(f'missing direct route tests or complete argument spans: {sorted(required - covered)}')
    if owner != 'TL-12a' and audited != FOLLOWUP_CASES[owner]:
        raise ValueError(f'missing audited {owner} matrix rows')
    owners = FOLLOWUP_SPAN_OWNERS.get(owner, set())
    return cases, [span for span in spans if span['region'] in mapped or span['owner'] in owners]


def run_audit(args, work, report):
    matrix_bytes = args.matrix.read_bytes()
    matrix = json.loads(matrix_bytes)
    reference, spans, request = read_reference(args.span_map)
    tested = subprocess.check_output([args.unit_test], text=True).splitlines()
    if sorted(tested) != sorted(FOLLOWUP_CASES.get(args.owner, ROUTE_CASES)):
        raise ValueError(f'expected each direct argument test to run once, got {tested}')
    cases, used_spans = check_cases(matrix, request, reference, spans, set(tested), args.owner)
    artifacts = prepare_run(work, 'candidate', '--emit-k0', args.program)
    candidate = (artifacts / ASSEMBLY).read_bytes()
    offset_change = 0
    shift_at = len(reference)
    if args.llvm_split_count:
        _, shift_at, candidate_stop = verify_llvm_split_count(reference, candidate, spans)
        offset_change = candidate_stop - shift_at
        for case in cases.values():
            if LLVM_SPLIT_COUNT_REGION in case['spans']:
                case['assembly_spans'] = 'match outside LLVM split-count region'
    results = []
    for span in used_spans:
        start, stop = span['start_byte'], span['end_byte']
        actual_start = start + (offset_change if start >= shift_at else 0)
        actual_stop = stop + (offset_change if stop >= shift_at else 0)
        actual = candidate[actual_start:actual_stop]
        llvm_region = args.llvm_split_count and span['region'] == LLVM_SPLIT_COUNT_REGION
        if not llvm_region:
            require_equal_bytes(reference[start:stop], actual, span['region'])
        results.append({'region': span['region'], 'owner': span['owner'], 'offset': start,
                        'candidate_offset': actual_start, 'bytes': len(actual),
                        'sha256': sha256(actual).hexdigest(), 'exact_reference_match': not llvm_region})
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
    parser.add_argument('--owner', choices=('TL-12a', *FOLLOWUP_CASES), default='TL-12a')
    parser.add_argument('--llvm-split-count', action='store_true')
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
