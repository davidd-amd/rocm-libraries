# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Exercise complete K0 generation and repeatability through the CLI."""

import argparse
from hashlib import sha256
from itertools import zip_longest
import json
from pathlib import Path
import re
import subprocess
from tempfile import mkdtemp

from artifact_compare import (compare_artifact_sets, files, first_byte_difference,
                              require_equal_bytes, sha256 as file_sha256)
from test_mapped_probe import CPU, TRIPLE
from test_probe_repeatability import check_mutations


FRESH_PROCESSES = 3
IN_PROCESS_GENERATIONS = 3
ASSEMBLY = 'kernel.s'
LLVM_SPLIT_COUNT_REGION = 'Split-local loop sizing'
VALIDATION_ARTIFACTS = {'kernel.o', 'kernel.elf'}


def read_reference(span_map):
    manifest = json.loads(span_map.read_text())
    reference = (span_map.parent / manifest['reference']).read_bytes()
    if len(reference) != manifest['bytes'] or sha256(reference).hexdigest() != manifest['sha256']:
        raise ValueError('K0 source does not match the pinned span map')
    spans = manifest['spans']
    end = 0
    for span in spans:
        start, stop = span['start_byte'], span['end_byte']
        if start != end or not start < stop <= len(reference):
            raise ValueError(f"invalid K0 interval for {span['region']}")
        if sha256(reference[start:stop]).hexdigest() != span['sha256']:
            raise ValueError(f"K0 interval hash mismatch for {span['region']}")
        end = stop
    if end != len(reference):
        raise ValueError('K0 spans do not cover the complete reference')
    symbol = json.loads((span_map.parent / 'k0-reference-symbol.json').read_text())
    return reference, spans, symbol


def statement_keys(source, banners=()):
    for number, line in enumerate(source.splitlines(), 1):
        line = line.strip()
        if line.startswith(b'/*'):
            banner = b' '.join(line.split())
            if banner in banners:
                yield number, banner
            continue
        statement = line.split(b'//', 1)[0].split()
        if statement:
            yield number, b' '.join(statement[:2]) if statement[0] == b'.set' else statement[0]


def verify_span_order(reference, candidate, spans):
    slices = [reference[span['start_byte']:span['end_byte']] for span in spans]
    banners = {b' '.join(line.split()) for piece in slices if not any(statement_keys(piece))
               for line in piece.splitlines() if line.strip(b'/* *\t')}
    expected = [(index, key) for index, piece in enumerate(slices)
                for _, key in statement_keys(piece, banners)]
    matched = [[] for _ in spans]
    for left, right in zip_longest(expected, statement_keys(candidate, banners)):
        if left is None:
            raise ValueError(f'K0 has an extra statement at line {right[0]}: {right[1]!r}')
        index, key = left
        if right is None or right[1] != key:
            span = spans[index]
            seen = f'line {right[0]} has {right[1]!r}' if right else 'end of file'
            raise ValueError(f"{span['owner']} {span['region']}: expected {key!r}, got {seen}")
        matched[index].append(right[0])
    return [{'owner': span['owner'], 'region': span['region'],
             'reference_lines': [span['first_line'], span['last_line']],
             'candidate_statement_lines': [lines[0], lines[-1]], 'statements': len(lines)}
            for span, lines in zip(spans, matched, strict=True)]


def verify_llvm_split_count(reference, candidate, spans):
    (span,) = [span for span in spans if span['owner'] == 'TL-09'
               and span['region'] == LLVM_SPLIT_COUNT_REGION]
    start, stop = span['start_byte'], span['end_byte']
    candidate_stop = len(candidate) - (len(reference) - stop)
    require_equal_bytes(reference[:start], candidate[:start], 'K0 before split-local loop sizing')
    require_equal_bytes(reference[stop:], candidate[candidate_stop:], 'K0 after split-local loop sizing')
    region = candidate[start:candidate_stop].strip().splitlines()
    begin, end = b'.Ltl_split_count_begin:', b'.Ltl_split_count_end:'
    if len(region) < 3 or region[0] != begin or region[-1] != end or region.count(begin) != 1 or region.count(end) != 1:
        raise ValueError('expected a single LLVM split-count region at the original split-local loop sizing span')
    return start, stop, candidate_stop


def original_difference(reference, candidate, spans):
    difference = first_byte_difference(reference, candidate)
    if difference is None:
        return None
    offset, expected, actual = difference
    owner = next((span for span in spans if span['start_byte'] <= offset < span['end_byte']), None)
    return {'byte_offset': offset, 'reference_line': reference.count(b'\n', 0, offset)+1,
            'expected': f'0x{expected:02x}' if expected is not None else 'EOF',
            'actual': f'0x{actual:02x}' if actual is not None else 'EOF',
            'owner': owner['owner'] if owner else None, 'region': owner['region'] if owner else None}


def metadata_contract(text):
    def record(pattern, block):
        return {key: value.strip(' \t\'"') for key, value in re.findall(pattern, block, re.M)}

    fields = record(r'^  (?:  |- )\.(\w+):[ \t]+(.+)$', text)
    args = re.search(r'^  (?:  |- )\.args:\n((?: {6}[^\n]+\n)+)', text, re.M)
    version = re.search(r'^    KernArgsVersion:[ \t]+(\d+)$', text, re.M)
    if len(re.findall(r'^  - \.', text, re.M)) != 1 or args is None or version is None:
        raise ValueError('expected one AMDGPU metadata record with arguments and KernArgsVersion')
    records = [record(r'^\s*\.(\w+):[ \t]+(.+)$', entry)
               for entry in re.split(r'^      - ', args[1], flags=re.M)[1:]]
    return {'version': int(version[1]), 'kernel': fields, 'args': records}


def descriptor_contract(text, symbol):
    pattern = rf'^[ \t]*\.amdhsa_kernel[ \t]+{re.escape(symbol)}[ \t]*\n(.*?)^[ \t]*\.end_amdhsa_kernel[ \t]*$'
    blocks = re.findall(pattern, text, re.M | re.S)
    if len(blocks) != 1:
        raise ValueError('expected one descriptor for the pinned K0 symbol')
    result = {}
    for line in blocks[0].splitlines():
        directive = line.split('//', 1)[0].split()
        if not directive:
            continue
        name, value = directive
        if name in result:
            raise ValueError(f'duplicate K0 descriptor directive {name}')
        result[name] = int(value, 0)
    return result


def verify_object(info, symbol, *, target='gfx950'):
    for field in ('Machine: EM_AMDGPU', f'EF_AMDGPU_MACH_AMDGCN_{target.upper()}', 'NT_AMDGPU_METADATA'):
        if field not in info:
            raise ValueError(f'K0 object lacks {field}')
    section = re.search(r'^    Name: \.text \([^\n]+\)\n(.*?)^  }$', info, re.M | re.S)
    size = re.search(r'^    Size: (\d+)$', section[1], re.M) if section else None
    if not size or not int(size[1]) or 'SHF_EXECINSTR' not in section[1]:
        raise ValueError('K0 object has no nonempty executable .text section')
    symbols = re.findall(r'^  Symbol \{\n(.*?)^  }$', info, re.M | re.S)
    for name, symbol_type, target in ((symbol, 'Function', '.text'), (symbol+'.kd', 'Object', '.rodata')):
        defined = [entry for entry in symbols if entry.startswith(f'    Name: {name} (')]
        properties = ('Binding: Global (', f'Type: {symbol_type} (', f'Section: {target} (')
        if len(defined) != 1 or any(field not in defined[0] for field in properties):
            raise ValueError(f'K0 object lacks a defined global {symbol_type} symbol {name}')
    relocations = re.search(r'^Relocations \[\n(.*?)^]$', info, re.M | re.S)
    expected = rf'^  Section \(\d+\) \.rela\.rodata \{{\n    0x10 R_AMDGPU_REL64 {re.escape(symbol)} 0x10\n  }}\n$'
    if not relocations or not re.fullmatch(expected, relocations[1]):
        raise ValueError('K0 object has relocations other than the descriptor-to-entry reference')
    return int(size[1])


def verify_contract(reference, candidate, info, symbol):
    expected = reference.decode()
    actual = candidate.decode()
    if descriptor_contract(expected, symbol) != descriptor_contract(actual, symbol):
        raise ValueError('K0 descriptor ABI differs from the pinned declaration')
    metadata = metadata_contract(expected)
    if metadata['kernel']['name'] != symbol or metadata['kernel']['symbol'] != symbol+'.kd':
        raise ValueError('pinned symbol receipt and metadata disagree')
    for label, source in [('source', actual), ('object', info)]:
        observed = metadata_contract(source)
        if observed != metadata:
            raise ValueError(f'K0 {label} argument layout, resource fields or ABI version differ')
    return {'metadata': metadata, 'text_bytes': verify_object(info, symbol), 'descriptor_relocations': 1}


def prepare_run(work, name, flag, program):
    root = work / name
    cwd, artifacts = root / 'cwd', root / 'artifacts'
    cwd.mkdir(parents=True)
    artifacts.mkdir()
    subprocess.run([program, flag, artifacts / ASSEMBLY], cwd=cwd, check=True)
    emitted = files(artifacts)
    if emitted.keys() != {ASSEMBLY} or files(cwd) or not emitted[ASSEMBLY].stat().st_size:
        raise ValueError(f'{name}: expected only one nonempty {ASSEMBLY} CLI artifact')
    if emitted[ASSEMBLY].is_symlink():
        raise ValueError(f'{name}: expected a generated assembly file, found a symlink')
    return artifacts


def assemble(artifacts, args):
    subprocess.run([args.llvm_mc, f'-triple={TRIPLE}', f'-mcpu={CPU}', '-filetype=obj',
                    ASSEMBLY, '-o', 'kernel.o'], cwd=artifacts, check=True)
    info = subprocess.check_output([args.llvm_readobj, '--file-headers', '--sections', '--symbols',
                                    '--notes', '--relocations', 'kernel.o'], cwd=artifacts)
    (artifacts / 'kernel.elf').write_bytes(info)
    if files(artifacts).keys() != {ASSEMBLY} | VALIDATION_ARTIFACTS:
        raise ValueError('expected one assembly file and two validation artifacts')
    return info.decode()


def negative_checks(work, program, generated):
    report = {}
    for name, flag, sentinel in (('unsupported', '--emit-unsupported', None),
                                 ('existing-file', '--emit-k0', b'K0 overwrite sentinel\x00\xff\n')):
        run = work / name
        run.mkdir()
        path = run / ASSEMBLY
        if sentinel is not None:
            path.write_bytes(sentinel)
        result = subprocess.run([program, flag, path], cwd=run, capture_output=True)
        if result.returncode == 0:
            raise ValueError(f'K0 CLI accepted {name}')
        if sentinel is None:
            if list(run.iterdir()):
                raise ValueError('unsupported request wrote output')
        else:
            if list(run.iterdir()) != [path] or not path.is_file():
                raise ValueError('existing output inventory changed')
            require_equal_bytes(sentinel, path.read_bytes(), 'existing output sentinel')
        report[name] = {'exit_code': result.returncode, 'stderr': result.stderr.decode(errors='replace').strip()}

    race = work / 'concurrent-write'
    race.mkdir()
    path = race / ASSEMBLY
    command = [program, '--emit-k0', path]
    with subprocess.Popen(command, cwd=race, stderr=subprocess.PIPE) as first, \
         subprocess.Popen(command, cwd=race, stderr=subprocess.PIPE) as second:
        attempts = []
        for process in (first, second):
            _, stderr = process.communicate()
            attempts.append({'exit_code': process.returncode, 'stderr': stderr.decode(errors='replace').strip()})
    success, refusal = sorted(attempts, key=lambda attempt: attempt['exit_code'])
    if success['exit_code'] != 0 or refusal['exit_code'] != 2 or 'Refusing to overwrite' not in refusal['stderr']:
        raise ValueError(f'expected one successful publication and one refusal, got {attempts}')
    if list(race.iterdir()) != [path] or not path.is_file():
        raise ValueError('concurrent K0 writes left unexpected artifacts')
    require_equal_bytes(generated, path.read_bytes(), 'concurrent K0 output')
    report['concurrent-write'] = {'attempts': attempts, 'sha256': file_sha256(path)}
    return report


def artifact_hashes(root):
    return {name: file_sha256(path) for name, path in sorted(files(root).items())}


def check_composition(args, work, report):
    reference, spans, request = read_reference(args.span_map)
    artifacts = prepare_run(work, 'composition', '--emit-k0', args.program)
    source = (artifacts / ASSEMBLY).read_bytes()
    report.update(reference_sha256=sha256(reference).hexdigest(), request=request,
                  first_original_difference=original_difference(reference, source, spans),
                  artifacts_dir=str(artifacts))
    if args.llvm_split_count:
        start, stop, candidate_stop = verify_llvm_split_count(reference, source, spans)
        report['llvm_split_count'] = {
            'reference_range': [start, stop], 'candidate_range': [start, candidate_stop],
            'unchanged_bytes': start + len(reference) - stop,
        }
    else:
        report['regions'] = verify_span_order(reference, source, spans)
    info = assemble(artifacts, args)
    report['artifact_sha256'] = artifact_hashes(artifacts)
    report['object'] = verify_contract(reference, source, info, request['symbol'])
    report['negative_checks'] = negative_checks(work, args.program, source)


def check_repeatability(args, work, report):
    runs = []
    for index in range(FRESH_PROCESSES):
        artifacts = prepare_run(work, f'process-{index}', '--emit-k0', args.program)
        assemble(artifacts, args)
        if runs:
            compare_artifact_sets(runs[0], artifacts)
        runs.append(artifacts)
    in_process = prepare_run(work, 'in-process', '--verify-k0-repeatability', args.program)
    assemble(in_process, args)
    compare_artifact_sets(runs[0], in_process)
    report.update(fresh_processes=FRESH_PROCESSES, in_process_generations=IN_PROCESS_GENERATIONS,
                  fresh_artifact_dirs=[str(run) for run in runs], in_process_artifact_dir=str(in_process),
                  artifact_sha256=artifact_hashes(runs[0]), mutations=check_mutations(runs[0], work, 'kernel'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('program', 'span-map', 'llvm-mc', 'llvm-readobj', 'output', 'report'):
        parser.add_argument('--'+name, required=True, type=lambda arg: Path(arg).resolve())
    parser.add_argument('--mode', choices=('composition', 'repeatability'), required=True)
    parser.add_argument('--llvm-split-count', action='store_true')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix=f'k0-{args.mode}-', dir=args.output))
    report = {'mode': args.mode, 'target': {'triple': TRIPLE, 'cpu': CPU}, 'passed': False}
    try:
        report['tools'] = {str(path): file_sha256(path) for path in (args.program, args.llvm_mc, args.llvm_readobj)}
        if args.mode == 'composition':
            check_composition(args, work, report)
        else:
            check_repeatability(args, work, report)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        report['failure'] = str(error)
        parser.exit(1, f'K0 {args.mode}: {error}\n')
    else:
        report['passed'] = True
    finally:
        evidence = json.dumps(report, indent=2) + '\n'
        (work / 'result.json').write_text(evidence)
        args.report.write_text(evidence)
    print(f'K0 {args.mode} passed. Evidence in {work}')


if __name__ == '__main__':
    main()
