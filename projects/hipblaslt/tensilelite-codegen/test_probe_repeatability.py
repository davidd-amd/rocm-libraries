"""Exercise clean-process builds, exact comparison and controlled mutations."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
from tempfile import mkdtemp

from artifact_compare import ArtifactMismatch, compare_artifact_sets, files, sha256


def generate(generator, assembler, directory, mode):
    directory.mkdir()
    source = directory / 'probe.s'
    subprocess.run([generator, f'--emit-{mode}-probe', source], cwd=directory, check=True)
    subprocess.run([assembler, '-triple=amdgcn-amd-amdhsa', '-mcpu=gfx950', '-filetype=obj',
                    'probe.s', '-o', 'probe.o'], cwd=directory, check=True)


def check_mutations(reference, work, stem='probe'):
    outcomes = {}
    for change, expected in [('byte', f'{stem}.s byte 0'), ('missing', f"missing ['{stem}.o']"),
                             ('added', "added ['extra.s']"), ('renamed', "added ['renamed.s']")]:
        candidate = work / change
        shutil.copytree(reference, candidate)
        if change == 'byte':
            source = candidate / f'{stem}.s'
            content = source.read_bytes()
            source.write_bytes(bytes([content[0] ^ 1]) + content[1:])
        elif change == 'missing':
            (candidate / f'{stem}.o').unlink()
        elif change == 'added':
            (candidate / 'extra.s').write_bytes(b'extra')
        else:
            (candidate / f'{stem}.s').rename(candidate / 'renamed.s')
        try:
            compare_artifact_sets(reference, candidate)
        except ArtifactMismatch as error:
            if expected not in str(error):
                raise
            outcomes[change] = {'candidate': candidate.name, 'diagnostic': str(error)}
        else:
            raise ValueError(f'{change} passed repeatability check')
    return outcomes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('generator', type=Path)
    parser.add_argument('assembler', type=Path)
    parser.add_argument('evidence', type=Path)
    args = parser.parse_args()
    args.evidence.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='repeatability-', dir=args.evidence)).resolve()
    generator, assembler = args.generator.absolute(), args.assembler.absolute()
    evidence = {'target': 'gfx950', 'profiles': {},
                'tools': {str(path): sha256(path) for path in (generator, assembler)}}
    reference = {}
    try:
        for iteration in range(3):
            for mode in ('compute', 'batched-compute'):
                candidate = work / f'{mode}-{iteration}'
                generate(generator, assembler, candidate, mode)
                if iteration == 0:
                    reference[mode] = candidate
                    evidence['profiles'][mode] = {name: sha256(path) for name, path in files(candidate).items()}
                else:
                    compare_artifact_sets(reference[mode], candidate)
        evidence['mutations'] = check_mutations(reference['compute'], work)
    except (ArtifactMismatch, subprocess.CalledProcessError) as error:
        evidence['failure'] = str(error)
        raise
    finally:
        (work / 'result.json').write_text(json.dumps(evidence, indent=2) + '\n')
    print(f'Three clean processes per request and four rejected mutations. Evidence in {work}')


if __name__ == '__main__':
    main()
