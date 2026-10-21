"""Validate the pilot diagram and compile/run its CPU-only C++17 examples."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET

from render_walkthrough import PILOT


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check_diagram(folder=PILOT):
    scene = json.loads((folder / "boundary.excalidraw").read_text())
    elements = scene["elements"]
    by_id = {element["id"]: element for element in elements}
    require(len(by_id) == len(elements), "Duplicate Excalidraw element IDs")
    for element in elements:
        for binding in ("startBinding", "endBinding"):
            if element.get(binding):
                target = element[binding]["elementId"]
                require(target in by_id, f"Missing arrow target: {target}")
                require({"id": element["id"], "type": "arrow"} in by_id[target]["boundElements"],
                        f"Missing reverse arrow binding: {target}")
        if element.get("containerId"):
            parent = by_id[element["containerId"]]
            require({"id": element["id"], "type": "text"} in parent["boundElements"],
                    "Missing reverse text binding")
            require(element["x"] >= parent["x"] and element["y"] >= parent["y"]
                    and element["x"] + element["width"] <= parent["x"] + parent["width"]
                    and element["y"] + element["height"] <= parent["y"] + parent["height"],
                    f"Text outside node: {element['id']}")
    svg = ET.fromstring((folder / "boundary.svg").read_text())
    require(svg.attrib.get("role") == "img" and svg.attrib.get("aria-labelledby"), "Diagram needs accessible labels")
    svg_ids = [element.attrib["id"] for element in svg.iter() if "id" in element.attrib]
    require(len(svg_ids) == len(set(svg_ids)), "Duplicate SVG IDs")
    labels = {" ".join(" ".join(element.itertext()).split())
              for element in svg.iter() if element.tag.endswith("}text")}
    for element in elements:
        if element["type"] == "text":
            require(" ".join(element["text"].split()) in labels, f"SVG/Excalidraw label mismatch: {element['id']}")
    print("PASS: diagram IDs, arrow/text bindings, text bounds, SVG labels and accessible description")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    args = parser.parse_args()
    check_diagram()
    expected = re.findall(r"^```text\n(.*?)^```", (PILOT / "walkthrough.md").read_text(),
                          re.MULTILINE | re.DOTALL)
    require(len(expected) == 1, "Expected exactly one documented output block")
    with tempfile.TemporaryDirectory(prefix="origami-design-pilot-") as temporary:
        for name in ("example", "test"):
            binary = Path(temporary) / name
            subprocess.run([args.compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic", "-O2",
                            str(PILOT / f"{name}.cpp"), "-o", str(binary)], check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True, check=True)
            if name == "example":
                require(result.stdout == expected[0], "Example output differs from the document")
            print(result.stdout, end="")
    print("PASS: C++17 examples compile with warnings as errors; fixture output matches the document")


if __name__ == "__main__":
    main()
