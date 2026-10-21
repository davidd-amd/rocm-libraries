#!/usr/bin/env python3
"""Check retained Clang-UML evidence without Docker or temporary build paths."""

import hashlib
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def digest(path):
    return "sha256:" + hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    receipt = json.loads((ROOT / "receipt.json").read_text())
    proof = json.loads((ROOT / "build-input.json").read_text())
    build = json.loads((ROOT / "build-evidence.json").read_text())
    execution, artifacts, provenance = (
        receipt["execution"], receipt["artifacts"], receipt["provenance"]
    )
    assert receipt["tool"] == proof["tool"] == "clang-uml"
    assert execution["exit_code"] == 0 and not execution["timed_out"]
    assert not any(artifacts["truncated"].values())
    assert artifacts["primary_stream"] == "stdout"
    diagram = ROOT / "origami-classes.puml"
    assert digest(diagram) == artifacts["stdout"]["sha256"] == artifacts["diagram"]["sha256"]
    assert diagram.stat().st_size == artifacts["stdout"]["bytes"]
    assert digest(ROOT / "stderr.raw") == artifacts["stderr"]["sha256"]
    assert (ROOT / "stderr.raw").stat().st_size == artifacts["stderr"]["bytes"] == 0
    assert digest(ROOT / "config.json") == provenance["config_sha256"]
    assert digest(ROOT / "compile_commands.json") == provenance["compile_database_sha256"] == proof["compile_database_sha256"]
    assert provenance["image_ref"] == proof["image_id"] == build["image"]["id"]
    assert proof["status"] == "ready"
    assert proof["mode"] == "prepared" and build["status"] == "succeeded"
    assert build["source"]["stable"] and build["source"]["before"] == build["source"]["after"]
    units = proof["selected_translation_units"]
    assert units and set(units) == set(proof["replayed_translation_units"])
    # The fixed Clang-UML collector records [] as the full-database selector.
    assert receipt["selected_translation_units"] == proof["requested_translation_units"] == []
    database = json.loads((ROOT / "compile_commands.json").read_text())
    assert set(units) == {row["file"] for row in database}
    assert len(build["compiler_replay"]) == len(units)
    for replay in build["compiler_replay"]:
        assert replay["exit_code"] == 0 and not replay["timed_out"]
    text = diagram.read_text(encoding="utf-8")
    assert text.count("@startuml") == text.count("@enduml") == 1
    assert re.fullmatch(r"\s*@startuml\b[\s\S]*@enduml\s*", text)
    declarations = re.findall(r'^(?:class|enum|interface|abstract class) "(.+)" as (\w+)$', text, re.M)
    assert declarations and len({alias for _, alias in declarations}) == len(declarations)
    for name in ("origami::problem_t", "origami::config_t", "origami::hardware_t"):
        assert name in {label for label, _ in declarations}, name
    print(f"PASS: {len(units)} replayed translation units; {len(declarations)} named diagram types; {diagram.stat().st_size} diagram bytes")
    print("Verified retained bytes against collection/build receipts; did not rerun the compiler or GPU tests.")
    print("Original absolute paths in receipts are historical; this check uses the adjacent retained files.")


if __name__ == "__main__":
    main()
