"""Compare exact file inventories and bytes, including the first differing byte."""

from hashlib import file_digest
from pathlib import Path


class ArtifactMismatch(ValueError):
    """The candidate generation differs from the reference."""


def files(root):
    return {path.relative_to(root).as_posix(): path
            for path in root.rglob('*') if path.is_file()}


def require_equal_bytes(expected, actual, name):
    if expected == actual:
        return
    for offset, (left, right) in enumerate(zip(expected, actual)):
        if left != right:
            raise ArtifactMismatch(f'{name} byte {offset}: expected 0x{left:02x}, got 0x{right:02x}')
    if len(expected) != len(actual):
        offset = min(len(expected), len(actual))
        left = f'0x{expected[offset]:02x}' if offset < len(expected) else 'EOF'
        right = f'0x{actual[offset]:02x}' if offset < len(actual) else 'EOF'
        raise ArtifactMismatch(f'{name} byte {offset}: expected {left}, got {right}')


def compare_artifact_sets(reference: Path, candidate: Path):
    expected, actual = files(reference), files(candidate)
    if expected.keys() != actual.keys():
        raise ArtifactMismatch(f'missing {sorted(expected.keys() - actual.keys())}, '
                               f'added {sorted(actual.keys() - expected.keys())}')
    for name in sorted(expected):
        require_equal_bytes(expected[name].read_bytes(), actual[name].read_bytes(), name)


def sha256(path):
    with path.open('rb') as stream:
        return file_digest(stream, 'sha256').hexdigest()
