"""Compare exact file inventories and bytes, including the first differing byte."""

from hashlib import file_digest
from pathlib import Path


class ArtifactMismatch(ValueError):
    """The candidate generation differs from the reference."""


def files(root):
    return {path.relative_to(root).as_posix(): path
            for path in root.rglob('*') if path.is_file()}


def first_byte_difference(expected, actual):
    if expected == actual:
        return None
    for offset, (left, right) in enumerate(zip(expected, actual)):
        if left != right:
            return offset, left, right
    offset = min(len(expected), len(actual))
    return (offset, expected[offset] if offset < len(expected) else None,
            actual[offset] if offset < len(actual) else None)


def require_equal_bytes(expected, actual, name):
    difference = first_byte_difference(expected, actual)
    if difference is not None:
        offset, left, right = difference
        expected_byte = f'0x{left:02x}' if left is not None else 'EOF'
        actual_byte = f'0x{right:02x}' if right is not None else 'EOF'
        raise ArtifactMismatch(f'{name} byte {offset}: expected {expected_byte}, got {actual_byte}')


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
