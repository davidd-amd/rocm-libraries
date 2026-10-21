# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
"""Reproducible, path-scoped Git churn analysis; uses no external packages.

Generated outputs are evidence, not hand-edited source. A commit is an observed
change unit, not a guarantee of one logical feature or the minimum necessary edits.
"""
import argparse
import collections
import csv
import datetime as dt
import itertools
import json
import math
from pathlib import Path
import statistics
import subprocess

PREFIX = 'shared/origami/'
STRUCTURAL = {
    'f064f26117e': 'standalone extraction/import',
    '283f438877a': 'major refactor',
    'b3055edfdf4': 'revert major refactor',
    '92d85e8f214': 'reapply major refactor',
    '5712cdd6641': 'Python packaging/layout restructuring',
    '85eb6366a3b': 'line-ending normalization',
}


def git(*args):
    return subprocess.check_output(['git', *args])


def category(path):
    p = path.removeprefix(PREFIX)
    if not path.startswith(PREFIX):
        return 'outside_origami'
    if '/baselines/' in p:
        return 'baselines'
    if p.startswith('tests/') or p.startswith('python/tests/') or p.endswith('_test.py'):
        return 'tests'
    if p.startswith(('include/', 'src/')) and p.endswith(('.hpp', '.h', '.cpp', '.cc')):
        return 'core'
    if p.startswith('python/src/') or p == 'python/origami_module.cpp':
        return 'python_api'
    if 'CMakeLists.txt' in p or p.startswith('cmake/') or p.endswith(('.cmake', '.cmake.in', '.toml', '.rc.in')) or p == 'python/setup.py':
        return 'build'
    return 'docs_other'


def percentile(values, q):
    """Nearest-rank percentile, reported explicitly in method."""
    return sorted(values)[max(0, math.ceil(len(values) * q) - 1)] if values else 0


def stats(commits):
    widths = [len(c['origami_files']) for c in commits]
    product = [sum(category(p) in ('core', 'python_api') for p in c['origami_files']) for c in commits]
    return {
        'commits': len(commits),
        'median_origami_files': statistics.median(widths) if widths else 0,
        'p90_origami_files': percentile(widths, .9),
        'max_origami_files': max(widths, default=0),
        'one_origami_file': sum(n == 1 for n in widths),
        'two_plus_origami_files': sum(n >= 2 for n in widths),
        'five_plus_origami_files': sum(n >= 5 for n in widths),
        'median_product_files': statistics.median(product) if product else 0,
        'two_plus_product_files': sum(n >= 2 for n in product),
        'cross_repo_commits': sum(c['outside_count'] > 0 for c in commits),
        'breadth_histogram': {str(n): widths.count(n) for n in sorted(set(widths))},
    }


def mine(ref, as_of):
    sha = git('rev-parse', ref).decode().strip()
    # Full path history; omit merge commits to avoid double-counting merged work.
    selected = git('log', sha, '--full-history', '--no-merges', '--format=%H', '--', PREFIX).decode().splitlines()
    print(f'Selected {len(selected)} path-history commits', flush=True)
    commits = []
    current_paths = set(git('ls-tree', '-r', '--name-only', sha, '--', PREFIX).decode().splitlines())
    for index, commit in enumerate(selected):
        if index % 25 == 0:
            print(f'Reading commit {index + 1}/{len(selected)}', flush=True)
        fields = git('show', '-s', '--format=%H%x00%cI%x00%s', commit).decode().strip().split('\0', 2)
        date = dt.datetime.fromisoformat(fields[1]).astimezone(dt.timezone.utc).date()
        if date > as_of:
            continue
        raw = git('diff-tree', '--root', '--no-commit-id', '-r', '--no-renames', '--numstat', '-z', commit, '--', PREFIX)
        records = []
        for record in raw.split(b'\0'):
            if not record:
                continue
            added, deleted, path = record.decode('utf-8', errors='surrogateescape').split('\t', 2)
            records.append({'path': path, 'added': None if added == '-' else int(added),
                            'deleted': None if deleted == '-' else int(deleted), 'category': category(path)})
        own = list(records)
        if not own:
            continue
        all_paths = git('diff-tree', '--root', '--no-commit-id', '-r', '--no-renames', '--name-only', '-z', commit)
        outside = [p.decode('utf-8', errors='surrogateescape') for p in all_paths.split(b'\0')
                   if p and not p.startswith(PREFIX.encode())]
        records.extend({'path': p, 'added': None, 'deleted': None, 'category': 'outside_origami'} for p in outside)
        commits.append({'sha': commit, 'date': str(date), 'subject': fields[2],
                        'structural_exclusion': next((v for k, v in STRUCTURAL.items() if commit.startswith(k)), None),
                        'origami_files': sorted(r['path'] for r in own),
                        'outside_count': len(records)-len(own), 'repo_files': len(records), 'files': records})
    recurring = [c for c in commits if not c['structural_exclusion']]
    windows = {'all_path_history': commits, 'recurring': recurring}
    for days in (90, 180):
        start = as_of - dt.timedelta(days=days-1)
        windows[f'last_{days}_days'] = [c for c in commits if c['date'] >= str(start)]
    file_rows = []
    paths = sorted({p for c in commits for p in c['origami_files']})
    for path in paths:
        row = {'path': path, 'category': category(path), 'present_at_ref': path in current_paths}
        for name, subset in windows.items():
            changes = [r for c in subset for r in c['files'] if r['path'] == path]
            row[name+'_commits'] = len(changes)
            row[name+'_added'] = sum(r['added'] or 0 for r in changes)
            row[name+'_deleted'] = sum(r['deleted'] or 0 for r in changes)
            row[name+'_binary_records'] = sum(r['added'] is None for r in changes)
        file_rows.append(row)
    frequency = collections.Counter(p for c in recurring for p in c['origami_files'])
    pair_counts = collections.Counter(pair for c in recurring for pair in itertools.combinations(c['origami_files'], 2))
    pairs = []
    for (a, b), support in pair_counts.items():
        if support < 3:
            continue
        bounded = sum(a in c['origami_files'] and b in c['origami_files'] and len(c['origami_files']) <= 10 for c in recurring)
        recent = sum(a in c['origami_files'] and b in c['origami_files'] for c in windows['last_180_days'])
        pairs.append({'a': a, 'b': b, 'together': support, 'a_commits': frequency[a], 'b_commits': frequency[b],
                      'b_given_a': support/frequency[a], 'a_given_b': support/frequency[b],
                      'jaccard': support/(frequency[a]+frequency[b]-support),
                      'together_in_commits_at_most_10_origami_files': bounded,
                      'together_last_180_days': recent})
    pairs.sort(key=lambda p: (-p['together'], -p['jaccard'], p['a'], p['b']))
    monthly = collections.Counter(c['date'][:7] for c in recurring)
    return {
        'method': {'ref': sha, 'as_of_inclusive_utc': str(as_of),
                   'shallow': git('rev-parse', '--is-shallow-repository').decode().strip() == 'true',
                   'path_prefix': PREFIX, 'dates': 'UTC committer date', 'merge_commits': 'excluded',
                   'history_selection': 'git log --full-history --no-merges',
                   'renames': 'disabled: count historical path spellings separately, no pre-extraction history',
                   'line_churn': 'added+deleted; binary records excluded from line totals',
                   'structural_exclusions_from_recurring_only': STRUCTURAL,
                   'percentile': 'nearest rank', 'current_tracked_paths': len(current_paths)},
        'views': {name: stats(subset) for name, subset in windows.items()},
        'monthly_recurring_commits': dict(sorted(monthly.items())),
        'files': sorted(file_rows, key=lambda r: (-r['recurring_commits'], r['path'])),
        'pairs': pairs, 'commits': sorted(commits, key=lambda c: (c['date'], c['sha'])),
    }


def write_csv(path, rows):
    if not rows:
        return
    with path.open('w', newline='') as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--ref', default='413bdefb94ab43c65c944a345c7fdae123f53827')
    parser.add_argument('--as-of', default='2026-10-02')
    parser.add_argument('--output', type=Path, default=Path(__file__).parent)
    args = parser.parse_args()
    result = mine(args.ref, dt.date.fromisoformat(args.as_of))
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output/'evidence.json').write_text(json.dumps(result, indent=2)+'\n')
    write_csv(args.output/'files.csv', result['files'])
    write_csv(args.output/'cochanges.csv', result['pairs'])
    write_csv(args.output/'commits.csv', [
        {'sha': c['sha'], 'date': c['date'], 'subject': c['subject'],
         'origami_files': len(c['origami_files']),
         'product_files': sum(category(p) in ('core', 'python_api') for p in c['origami_files']),
         'repo_files': c['repo_files'], 'outside_origami_files': c['outside_count'],
         'structural_exclusion': c['structural_exclusion'] or ''} for c in result['commits']])
    print(json.dumps(result['views'], indent=2))
    print('Top recurring files:')
    for row in result['files'][:15]:
        print(row['recurring_commits'], row['last_180_days_commits'], row['path'])
    print('Top recurring pairs:')
    for pair in result['pairs'][:12]:
        print(pair['together'], pair['a'], pair['b'])


if __name__ == '__main__':
    main()
