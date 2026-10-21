"""Compile the additional C++17 design examples and check their diagrams/output."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

from render_design_series import HERE, TOPICS
from verify_walkthrough import check_diagram, require


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="origami-design-series-") as temporary:
        for topic in TOPICS:
            folder = HERE / f"walkthrough-{topic}"
            print(f"Checking {topic}", flush=True)
            check_diagram(folder)
            expected = re.findall(r"^```text\n(.*?)^```", (folder / "walkthrough.md").read_text(),
                                  re.MULTILINE | re.DOTALL)
            require(len(expected) == 1, f"Expected one documented output block in {topic}")
            binary = Path(temporary) / topic
            subprocess.run([args.compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic", "-O2",
                            str(folder / "example.cpp"), "-o", str(binary)], check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True, check=True)
            require(result.stdout == expected[0], f"Example output differs from the document: {topic}")
            print(result.stdout, end="")
    print(f"PASS: {len(TOPICS)} C++17 examples, assertions, documented outputs, and diagrams")


if __name__ == "__main__":
    main()
