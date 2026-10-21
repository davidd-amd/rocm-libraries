"""Reuse the accepted comparison layout with input-binding-specific labels."""

import json
from pathlib import Path
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
LABELS = {
    "Prepare known values; evaluate one formula in two ways": "Bind stable inputs; keep changing inputs explicit",
    "One prediction request": "Hardware + config + problem",
    "Per-call context\nalready caches intermediates": "Per-call context\ncaches within this evaluation",
    "Concrete double arithmetic\nfixed control flow": "Compute dependent terms\nfrom all three input records",
    "Scalar phase cost\nno expression returned": "Evaluate phase arithmetic\nreturn a numeric cost",
    "Another request\nnew evaluation context": "Next prediction request\nrebuild its context",
    "Inputs known for reuse": "Owner declares stable inputs",
    "Prepare fixed phase terms\nkeep shape terms dynamic": "Check dependencies\nand specialization compatibility",
    "One phase formula\nNumeric or Explain algebra": "Prepare runtime values\nor select compiled variant",
    "Cost / expression trace\nsame arithmetic structure": "Evaluate the same formula\nwith remaining dynamic inputs",
    "More requests\nreuse prepared values": "Reuse while inputs match\notherwise prepare / fall back",
    "Current code already avoids some repetition.": "Per-call reuse is already present.",
    "Preparation does not compile runtime types.": "Prepared values need no new C++ types.",
    "Arrows show evaluation flow, not compile-time dependencies.": "Arrows show request flow. Compiled variants exist before runtime selection.",
}


def main():
    template = HERE.parent / "walkthrough-staging"
    scene = json.loads((template / "boundary.excalidraw").read_text().replace("staging-", "binding-"))
    for element in scene["elements"]:
        if element["type"] == "text" and element["text"] in LABELS:
            element["text"] = LABELS[element["text"]]
            element["originalText"] = element["text"]
    (HERE / "boundary.excalidraw").write_text(json.dumps(scene, indent=2) + "\n")
    namespace = "http://www.w3.org/2000/svg"
    ET.register_namespace("", namespace)
    svg = ET.fromstring((template / "boundary.svg").read_text().replace("staging-", "binding-"))
    for element in svg.iter(f"{{{namespace}}}text"):
        label = "\n".join(child.text or "" for child in element)
        if label in LABELS:
            lines = LABELS[label].splitlines()
            if len(lines) != len(element):
                raise ValueError("Replacement changes the accepted label height")
            for child, line in zip(element, lines):
                child.text = line
    svg.find(f"{{{namespace}}}title").text = "Bind stable inputs; keep changing inputs explicit"
    svg.find(f"{{{namespace}}}desc").text = (
        "Current GEMM context caches values within an evaluation. The proposal checks which inputs remain stable, "
        "then reuses runtime preparation or an already compiled specialization. Changed inputs require "
        "preparation again or a generic fallback; runtime selection does not instantiate templates.")
    (HERE / "boundary.svg").write_text(ET.tostring(svg, encoding="unicode") + "\n")


if __name__ == "__main__":
    main()
