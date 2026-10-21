"""Assemble connected design walkthroughs from pinned code and executable examples."""

from functools import lru_cache
import importlib.util
import json
from pathlib import Path
import re
import subprocess

from render_walkthrough import COMMIT, code, extract

HERE = Path(__file__).resolve().parent
TOPICS = {
    "outcomes": {
        "title": "Prediction outcomes: preserve evidence before applying policy",
        "card": "F1-costmodels-1",
        "current": {
            "CURRENT_CAPACITY": ("src/origami/origami.cpp", 632, 656),
            "CURRENT_POLICY": ("src/origami/gemm.cpp", 2604, 2617),
            "CURRENT_FALLBACK": ("src/origami/origami.cpp", 683, 700),
        },
        "example": {
            "RESULT_PROTOCOL": ("struct Cycles", "Evaluation estimate_cycles("),
            "ESTIMATE_FACTORY": ("Evaluation estimate_cycles(", "std::optional<std::size_t> choose_lowest("),
            "SELECT_FUNCTION": ("std::optional<std::size_t> choose_lowest(", "int main()"),
        },
    },
    "plans": {
        "title": "Plan identity: separate choosing settings from evaluating them",
        "card": "F3-criticalpath-5",
        "current": {
            "CURRENT_WGM": ("src/origami/gemm.cpp", 108, 110),
            "CURRENT_SIMULATION": ("src/origami/gemm.cpp", 2765, 2769),
        },
        "example": {
            "REQUEST_TYPES": ("struct Tile", "class ResolvedPlan"),
            "RESOLVED_PLAN": ("class ResolvedPlan", "template<class ChooseMapping>"),
            "PREPARE_FUNCTION": ("template<class ChooseMapping>", "double fixture_prediction("),
            "FIXTURE_EVALUATOR": ("double fixture_prediction(", "int main()"),
        },
    },
    "staging": {
        "title": "Staged evaluation: prepare known values and share the formula",
        "card": "F2-staging-1",
        "current": {
            "CURRENT_COMPUTE": ("src/origami/gemm.cpp", 919, 931),
            "CURRENT_PHASE": ("src/origami/gemm.cpp", 2233, 2240),
        },
        "example": {
            "PREPARED_INPUTS": ("struct FixedInputs", "struct Numeric"),
            "PHASE_FORMULA": ("template<class Algebra>", "double reference("),
            "NUMERIC_ALGEBRA": ("struct Numeric", "struct TraceValue"),
            "EXPLANATION_ALGEBRA": ("struct TraceValue", "template<class Algebra>"),
        },
    },
    "binding": {
        "title": "Input binding: compile-time specialization versus runtime reuse",
        "card": "F5-cpp-4",
        "current": {
            "CURRENT_CONTEXT": ("src/origami/gemm.cpp", 51, 66),
            "CURRENT_COMPUTE": ("src/origami/gemm.cpp", 919, 931),
            "CURRENT_ITERATIONS": ("src/origami/gemm.cpp", 2187, 2211),
            "CURRENT_PHASE": ("src/origami/gemm.cpp", 2233, 2240),
        },
        "example_file": "bindings.hpp",
        "example": {
            "BINDING_POLICIES": ("template<class Value>", "template<class HardwareBinding"),
            "BINDING_EVALUATOR": ("template<class HardwareBinding", "inline void validate("),
            "PHASE_FORMULA": ("constexpr double phase(", "template<class Value>"),
            "CHECKED_EVALUATION": ("inline void validate(", "struct Prepared"),
            "PREPARED_RUNTIME": ("struct Prepared", "\n\n}\n"),
        },
    },
}


@lru_cache(maxsize=None)
def source_lines(path):
    result = subprocess.run(["git", "show", f"{COMMIT}:shared/origami/{path}"],
                            cwd=HERE, text=True, capture_output=True, check=True)
    return result.stdout.splitlines()


def build_topic(topic):
    spec = TOPICS[topic]
    folder = HERE / f"walkthrough-{topic}"
    example = (folder / spec.get("example_file", "example.cpp")).read_text()
    replacements = {"DIAGRAM": (folder / "boundary.svg").read_text().rstrip()}
    if topic == "binding":
        module_spec = importlib.util.spec_from_file_location("benchmark_binding", folder / "benchmark_binding.py")
        benchmark = importlib.util.module_from_spec(module_spec)
        module_spec.loader.exec_module(benchmark)
        replacements["BENCHMARK_RESULTS"] = benchmark.table(json.loads((folder / "benchmark-results.json").read_text()))
    for name, (path, first, last) in spec["current"].items():
        lines = source_lines(path)
        if not 1 <= first <= last <= len(lines):
            raise ValueError(f"Invalid pinned source range: {path}:{first}-{last}")
        replacements[name] = f"`{path}:{first}–{last}` — exact excerpt:\n\n" + code("\n".join(lines[first - 1:last]))
    for name, (start, end) in spec["example"].items():
        replacements[name] = code(extract(example, start, end))
    body = (folder / "walkthrough.md").read_text()
    for name, replacement in replacements.items():
        marker = f"@@{name}@@"
        if body.count(marker) != 1:
            raise ValueError(f"Expected one {marker} in {topic}")
        body = body.replace(marker, replacement)
    if re.search(r"@@[A-Z_]+@@", body):
        raise ValueError(f"Unexpanded marker in {topic}")
    return body


def build_series():
    return {topic: build_topic(topic) for topic in TOPICS}


def filename(topic, suffix="md"):
    return f"design-walkthrough-{topic}-2026-10-03.{suffix}"


def standalone(topic, body):
    return f'---\ntitle: "{TOPICS[topic]["title"]}"\ndate: "2026-10-03"\nlang: en\n---\n\n' + body


def embedded(topic, body):
    heading = f"##### Worked design: {TOPICS[topic]['title']} {{#{topic}-design-walkthrough .pilot-title}}\n\n"
    return heading + re.sub(r"^## (.+) \{#([^}]+)\}$", r"###### \1 {#\2 .pilot-step}", body, flags=re.MULTILINE)
