# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
"""Generate standalone SVG engineering figures from the retained Git evidence."""
import html
import json
from pathlib import Path

ROOT = Path(__file__).parent
DATA = json.loads((ROOT/'evidence.json').read_text())


def text(x, y, value, size=16, color='#172b3a', anchor='start'):
    return f'<text x="{x}" y="{y}" font-size="{size}" fill="{color}" text-anchor="{anchor}">{html.escape(str(value))}</text>'


def save(name, width, height, title, desc, items):
    content = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" role="img" aria-labelledby="title desc">',
               f'<title id="title">{html.escape(title)}</title><desc id="desc">{html.escape(desc)}</desc>',
               f'<rect width="{width}" height="{height}" fill="white"/>',
               '<g font-family="system-ui,sans-serif">', *items, '</g></svg>']
    (ROOT/name).write_text('\n'.join(content)+'\n')


rows = [f for f in DATA['files'] if f['present_at_ref']][:10]
items = [text(25, 30, 'Most frequently changed current files', 23),
         text(25, 57, '110 commits after six declared structural exclusions; one touch per commit', 14, '#526170')]
for i, row in enumerate(rows):
    y = 95+i*38
    path = row['path'].removeprefix('shared/origami/')
    count = row['recurring_commits']
    items += [text(355, y+16, path, 15, anchor='end'),
              f'<rect x="370" y="{y}" width="{count*13}" height="23" rx="3" fill="#087f8c"/>',
              text(380+count*13, y+17, count, 15)]
items += [text(25, 498, 'Historical names are counted separately; deleted paths are omitted from this chart.', 14, '#526170')]
save('frequency.svg', 945, 520, 'Origami file-change frequency',
     'gemm.cpp leads with 36 commits; hardware.hpp 29; types.hpp, hardware.cpp and test_origami.cpp each 22.', items)

groups = [('1 file', 1, 1), ('2–4 files', 2, 4), ('5–9 files', 5, 9), ('10+ files', 10, 100000)]
items = [text(25, 30, 'How many Origami files does one commit touch?', 23),
         text(25, 57, 'Includes tests, baselines and build files; bar length is share of commits', 14, '#526170')]
for i, (label, lo, hi) in enumerate(groups):
    y = 90+i*78
    items.append(text(145, y+28, label, 17, anchor='end'))
    for j, (view, color) in enumerate([('recurring', '#087f8c'), ('last_90_days', '#b75516')]):
        v = DATA['views'][view]
        count = sum(n for k, n in v['breadth_histogram'].items() if lo <= int(k) <= hi)
        share = count/v['commits']
        items += [f'<rect x="165" y="{y+j*30}" width="{share*1300:.2f}" height="23" fill="{color}"/>',
                  text(176+share*1300, y+j*30+17, f'{count}/{v["commits"]} ({share:.1%})', 15)]
items += [text(25, 428, 'Teal: recurring view (110 commits)     Orange: last 90 days (22 commits)', 16),
          text(25, 456, 'Recent changes are broader in this sample; feature mix and sample size can explain differences.', 14, '#526170')]
save('breadth.svg', 945, 480, 'Distribution of change breadth',
     'Single-file changes are 34 of 110 recurring commits and 3 of 22 in the last 90 days.', items)

names = ['include/origami/hardware.hpp', 'src/origami/hardware.cpp',
         'include/origami/types.hpp', 'python/src/origami/bindings.cpp',
         'src/origami/gemm.cpp', 'src/origami/origami.cpp', 'src/origami/streamk.cpp']
labels = ['hardware.hpp', 'hardware.cpp', 'types.hpp', 'bindings.cpp', 'gemm.cpp', 'origami.cpp', 'streamk.cpp']
commits = [c for c in DATA['commits'] if not c['structural_exclusion']]
items = [text(25, 30, 'Files that change together', 23),
         text(25, 58, 'Cell = number of recurring commits touching both files; diagonal = each file’s frequency', 14, '#526170')]
for i, label in enumerate(labels):
    items.append(text(25, 97+i*23, f'{i+1}  {label}', 15))
    items.append(text(340+i*70, 93, i+1, 16, anchor='middle'))
for i, a in enumerate(names):
    for j, b in enumerate(names):
        n = sum('shared/origami/'+a in c['origami_files'] and 'shared/origami/'+b in c['origami_files'] for c in commits)
        opacity = .08+.85*min(n, 20)/20
        x, y = 307+j*70, 108+i*48
        if j == 0:
            items.append(text(296, y+29, i+1, 16, anchor='end'))
        fill = '#e8edf0' if i == j else '#087f8c'
        items += [f'<rect x="{x}" y="{y}" width="66" height="44" fill="{fill}" fill-opacity="{1 if i==j else opacity:.2f}"/>',
                  text(x+33, y+29, n, 17, '#ffffff' if n >= 12 and i != j else '#172b3a', 'middle')]
items += [text(25, 476, 'Co-change is an association, not proof that both edits were necessary.', 15, '#526170')]
save('cochanges.svg', 850, 505, 'Origami co-change matrix',
     'hardware.hpp and hardware.cpp changed together 19 times; types.hpp and gemm.cpp 15 times; types.hpp and bindings.cpp 10 times.', items)
print('Generated frequency.svg, breadth.svg and cochanges.svg from evidence.json')
