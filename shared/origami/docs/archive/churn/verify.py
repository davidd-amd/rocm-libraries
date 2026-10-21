# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
"""Cross-check retained evidence against Git's separate log/numstat interface."""
import collections
import json
from pathlib import Path
import subprocess

root = Path(__file__).parent
data = json.loads((root/'evidence.json').read_text())
ref = data['method']['ref']
raw = subprocess.check_output([
    'git', 'log', ref, '--full-history', '--no-merges', '--no-renames',
    '--format=%x1e%H', '--numstat', '--', 'shared/origami/']).decode()
independent = {}
for chunk in raw.split('\x1e'):
    if not chunk.strip():
        continue
    lines = chunk.strip().splitlines()
    commit, records = lines[0], {}
    for line in lines[1:]:
        if not line.strip():
            continue
        a, d, path = line.split('\t', 2)
        records[path] = (None if a == '-' else int(a), None if d == '-' else int(d))
    independent[commit] = records
frequency = collections.Counter()
churn = collections.Counter()
for commit in data['commits']:
    own = {r['path']: (r['added'], r['deleted']) for r in commit['files']
           if r['category'] != 'outside_origami'}
    assert own == independent[commit['sha']], commit['sha']
    assert len(commit['origami_files']) + commit['outside_count'] == commit['repo_files']
    if not commit['structural_exclusion']:
        frequency.update(own.keys())
        for p, (a, d) in own.items():
            churn[p] += (a or 0) + (d or 0)
for row in data['files']:
    assert row['recurring_commits'] == frequency[row['path']]
    assert row['recurring_added'] + row['recurring_deleted'] == churn[row['path']]
for pair in data['pairs']:
    assert pair['together'] <= min(pair['a_commits'], pair['b_commits'])
    assert abs(pair['b_given_a'] - pair['together']/pair['a_commits']) < 1e-12
    assert abs(pair['a_given_b'] - pair['together']/pair['b_commits']) < 1e-12
for name, view in data['views'].items():
    assert sum(view['breadth_histogram'].values()) == view['commits'], name
    assert view['one_origami_file'] + view['two_plus_origami_files'] == view['commits']
assert len(data['commits']) == 116
assert sum(bool(c['structural_exclusion']) for c in data['commits']) == 6
print('PASS: all 116 per-commit path/line records match independent git log --numstat.')
print('PASS: recurring file frequencies, line totals, pair denominators and breadth totals reconcile.')
