#!/usr/bin/env python3
"""Render config_t's outgoing type relations from the retained PlantUML.

The collector remains unfiltered. This presentation-only view preserves its
type IDs, edge kinds and member labels, and omits method/scalar detail.
"""

import json
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def main():
    text = (ROOT / "origami-classes.puml").read_text()
    aliases = dict(
        (alias, label)
        for label, alias in re.findall(
            r'^(?:class|enum|interface|abstract class) "(.+)" as (\w+)$', text, re.M
        )
    )
    source = next(key for key, value in aliases.items() if value == "origami::config_t")
    edges = []
    for line in text.splitlines():
        match = re.fullmatch(r"(C_\d+) (\.\.>|o--) (C_\d+)(?: : (.+))?", line)
        if match and match[1] == source:
            edges.append(match.groups())
    assert edges, "no config_t relationships found"
    nodes = {source} | {target for _, _, target, _ in edges}
    lines = [
        "digraph config_t {",
        'graph [rankdir=LR, bgcolor="white", pad="0.25", nodesep="0.28", ranksep="1.1", fontname="sans-serif"];',
        'node [shape=box, style="rounded,filled", fillcolor="#e1f4f5", color="#087f8c", fontname="sans-serif", fontsize=13, margin="0.15,0.1"];',
        'edge [color="#526170", fontcolor="#344556", fontname="sans-serif", fontsize=11];',
    ]
    for key in sorted(nodes):
        label = aliases[key]
        if label.startswith("std::variant<"):
            label = "std::variant<\n  std::monostate,\n  origami::tensile_params_t>"
        fill = ', fillcolor="#fff0dc"' if key == source else ""
        lines.append(f"{key} [label={json.dumps(label)}{fill}];")
    for start, kind, target, label in edges:
        if kind == "o--":
            # UML aggregation: hollow diamond at the containing type.
            attrs = 'dir=both, arrowtail=odiamond, arrowhead=none'
        else:
            attrs = 'style=dashed, arrowhead=vee'
        if label:
            attrs += f", label={json.dumps(label)}"
        lines.append(f"{start} -> {target} [{attrs}];")
    lines.append("}")
    dot = ROOT / "config-relations.dot"
    dot.write_text("\n".join(lines) + "\n")
    subprocess.run(["dot", "-Tsvg", str(dot), "-o", str(ROOT / "config-relations.svg")], check=True)
    print(f"Rendered {len(nodes)} types and {len(edges)} outgoing config_t relations from PlantUML")


if __name__ == "__main__":
    main()
