"""Compare the composed ArgType 2 assembly interval and verify its AMDGPU declarations."""

import json
from pathlib import Path
import subprocess
import sys
from tempfile import mkdtemp

from artifact_compare import require_equal_bytes, sha256


def main(generator, fixture, assembler, readobj, span_file, output):
    manifest = json.loads(span_file.read_text())
    reference_path = span_file.parent / manifest['reference']
    if sha256(reference_path) != manifest['sha256']:
        raise ValueError('pinned reference hash mismatch')
    subprocess.run([fixture, reference_path], check=True)
    interval, = (span for span in manifest['spans'] if span['owner'] == 'TL-04a')
    first, last = interval['start_byte'], interval['end_byte']
    reference = reference_path.read_bytes()[first:last]
    source = subprocess.check_output([generator])
    start_marker = b'label_LoadExternalStruct:\n'
    end_marker = b'label_LoadExternalStructEnd:\n'
    if source.count(start_marker) != 1 or source.count(end_marker) != 1:
        raise ValueError('expected one complete external branch')
    start = source.index(start_marker)
    end = source.index(end_marker, start + len(start_marker)) + len(end_marker)
    require_equal_bytes(reference, source[start:end], 'ArgType 2 external load')
    declarations = subprocess.check_output([generator, '--declarations'])
    if not source.endswith(declarations):
        raise ValueError('standalone declarations differ from the assembled probe suffix')

    output.mkdir(parents=True, exist_ok=True)
    work = Path(mkdtemp(prefix='external-', dir=output))
    (work / 'probe.s').write_bytes(source)
    (work / 'declarations.s').write_bytes(declarations)
    subprocess.run([assembler, '-triple=amdgcn-amd-amdhsa', '-mcpu=gfx950',
                    '-filetype=obj', 'probe.s', '-o', 'probe.o'], check=True, cwd=work)
    object_info = subprocess.check_output(
        [readobj, '--file-headers', '--symbols', '--notes', 'probe.o'], cwd=work)
    for needle in (b'EF_AMDGPU_MACH_AMDGCN_GFX950', b'Name: external_arguments_probe.kd',
                   b'.kernarg_segment_size: 176'):
        if needle not in object_info:
            raise ValueError(f'external probe object missing {needle!r}')
    (work / 'probe.elf').write_bytes(object_info)
    (work / 'result.json').write_text(json.dumps({
        'reference_sha256': manifest['sha256'], 'owner': interval['owner'],
        'reference_range': [first, last], 'candidate_range': [start, end],
        'candidate_sha256': sha256(work / 'probe.s'), 'object_sha256': sha256(work / 'probe.o'),
        'declarations_sha256': sha256(work / 'declarations.s'),
        'external_record_strides': {'synthetic_k0': 228, 'pinned_host': 196},
        'launch_argument_bytes': 176,
    }, indent=2) + '\n')
    print(f'Exact external load bytes [{first},{last}) vs [{start},{end}) in {work}')


if __name__ == '__main__':
    main(*map(lambda value: Path(value).resolve(), sys.argv[1:]))
