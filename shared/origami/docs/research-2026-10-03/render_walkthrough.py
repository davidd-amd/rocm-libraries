"""Assemble one visual/code pilot from a pinned source excerpt and runnable examples."""

from pathlib import Path
import re
import subprocess

HERE = Path(__file__).resolve().parent
PILOT = HERE / "walkthrough-attention"
COMMIT = "413bdefb94ab43c65c944a345c7fdae123f53827"
TITLE = "Origami visual/code pilot: attention without a GEMM-shaped boundary"


def code(text):
    return "```cpp\n" + text.rstrip() + "\n```"


def extract(text, start, end):
    if text.count(start) != 1 or text.count(end) != 1:
        raise ValueError(f"Snippet boundary is missing or ambiguous: {start}")
    return text[text.index(start):text.index(end)].rstrip()


def build_walkthrough():
    current = subprocess.run(
        ["git", "show", f"{COMMIT}:shared/origami/src/origami/origami.cpp"],
        cwd=HERE, text=True, capture_output=True, check=True).stdout.splitlines()
    ranking = (PILOT / "ranking.hpp").read_text()
    owner = (PILOT / "attention_fixture.hpp").read_text()
    example = (PILOT / "example.cpp").read_text()
    snippets = {
        "CURRENT_DISPATCH": "`src/origami/origami.cpp:632–656` — complete helper:\n\n"
                            + code("\n".join(current[631:656])),
        "CURRENT_INTENSITY": "`src/origami/origami.cpp:711–721` — lambda inside `rank_configs`:\n\n"
                             + code("\n".join(current[710:721])),
        "OWNER_TYPES": code(extract(owner, "struct AttentionProblem", "struct FixtureEntry")),
        "RESULT_TYPES": code(extract(ranking, "struct RelativeCost", "struct LowestCost")),
        "RANK_FUNCTION": code(ranking[ranking.index("template<class Config, class Evaluate, class Order>"):]
                              .rstrip().removesuffix("}").rstrip()),
        "LOWEST_COST": code(extract(ranking, "struct LowestCost", "template<class Config, class Evaluate, class Order>")),
        "ALTERNATIVE_POLICY": code(owner[owner.index("struct NearBestLargerQueryTile"):]
                                   .rstrip().removesuffix("}").rstrip()),
        "FIXTURE_CALL": code(extract(example, "    const AttentionProblem problem", "    const auto print")),
        "DIAGRAM": (PILOT / "boundary.svg").read_text().rstrip(),
    }
    source = (PILOT / "walkthrough.md").read_text()
    for name, snippet in snippets.items():
        marker = f"@@{name}@@"
        if source.count(marker) != 1:
            raise ValueError(f"Expected one walkthrough marker: {marker}")
        source = source.replace(marker, snippet)
    if re.search(r"@@[A-Z_]+@@", source):
        raise ValueError("Unexpanded walkthrough marker")
    return source


def standalone(body):
    return f'---\ntitle: "{TITLE}"\ndate: "2026-10-03"\nlang: en\n---\n\n' + body


def embedded(body):
    return ("##### Visual/code pilot: the attention selection boundary {#attention-design-pilot .pilot-title}\n\n"
            + re.sub(r"^## (.+) \{#([^}]+)\}$", r"###### \1 {#\2 .pilot-step}", body, flags=re.MULTILINE))
