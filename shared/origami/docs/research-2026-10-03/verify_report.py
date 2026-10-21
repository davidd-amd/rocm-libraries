"""Check corrected research artifacts and their historical evidence without network access."""

import argparse
from collections import Counter, defaultdict
from html.parser import HTMLParser
import json
from pathlib import Path
import re
import subprocess
from urllib.parse import unquote, urlsplit

import render_report

HERE = Path(__file__).resolve().parent
CARD_ID = re.compile(r"F[1-6]-[a-z0-9]+-\d+")
PUNCTUATION = str.maketrans({"‘": "'", "’": "'", "“": '"', "”": '"',
                           "–": "--", "—": "---", "\u00a0": " "})
LIST_MARKER = re.compile(r"^\s*(?:(?:[-+*]|\(?\d+[.)]|\(?(?:[a-zA-Z]|[ivxlcIVXLC]{1,5})[.)])\s+)+")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def normalize(value):
    return re.sub(r"\s+", " ", value.translate(PUNCTUATION).replace("…", "...")).strip()


def source_normalize(value):
    return normalize(" ".join(LIST_MARKER.sub("", line) for line in value.splitlines())).replace("`", "")


class Document(HTMLParser):
    def __init__(self, source):
        super().__init__()
        self.parts = []
        self.hrefs = []
        self.ids = []
        self.cards = defaultdict(list)
        self.active_card = None
        self.code_blocks = []
        self.active_code = None
        self.skip = 0
        self.feed(source)

    def append(self, value):
        if not self.skip:
            self.parts.append(value)
            if self.active_card:
                self.cards[self.active_card].append(value)

    def handle_starttag(self, tag, attributes):
        attributes = dict(attributes)
        if tag in ("style", "script"):
            self.skip += 1
        if "id" in attributes:
            self.ids.append(attributes["id"])
        if tag == "a":
            self.hrefs.append(attributes.get("href", ""))
        if tag == "pre":
            self.active_code = []
        if tag in ("h1", "h2", "h3", "h4"):
            candidate = attributes.get("id", "")
            self.active_card = candidate if CARD_ID.fullmatch(candidate) else None
        if tag in ("p", "li", "br", "div", "h1", "h2", "h3", "h4", "blockquote", "summary"):
            self.append(" ")

    def handle_endtag(self, tag):
        if tag == "pre":
            self.code_blocks.append("".join(self.active_code))
            self.active_code = None
        if tag in ("style", "script"):
            self.skip -= 1
        if tag in ("p", "li", "div", "h1", "h2", "h3", "h4", "blockquote", "summary"):
            self.append(" ")

    def handle_data(self, value):
        self.append(value)
        if self.active_code is not None:
            self.active_code.append(value)

    @property
    def text(self):
        return normalize("".join(self.parts))


def original_fields(research, evidence):
    fields = []
    urls = set()
    for family in research["families"]:
        for tension in family["shortlist"].get("competing", []):
            fields.extend([tension["tension"], tension["what_would_decide"], *tension["sides"]])
        for entry in family["cards"]:
            card, verification = entry["card"], entry["verify"]
            fields.extend(card[key] for key in (
                "title", "mechanism", "need", "published_results", "extrapolation", "assumptions",
                "limitations", "negative_results", "experiment", "transfers", "new_research", "maturity"))
            for source in card["sources"]:
                fields.extend([source["title"], source["supports"]])
                urls.add(source["url"].strip())
            fields.extend([verification["corrections"], verification.get("labeling_issue")])
            for check in verification["source_checks"]:
                fields.append(check["note"])
                urls.add(check["url"].strip())
        for negative in (family.get("negatives") or {}).get("negative_results", []):
            fields.extend([negative["finding"], negative["lesson"]])
    combined = research["combined"]
    for combination in combined["combinations"]:
        fields.extend(combination[key] for key in ("title", "mechanism", "why_together", "risks", "experiment"))
    for tension in combined["tensions"]:
        fields.extend([tension["tension"], tension["evidence_that_would_decide"], *tension["positions"]])
    for question in combined["questions"]:
        fields.extend(question[key] for key in ("question", "why_it_matters", "ask"))
    fields.extend([*combined["gaps"], evidence["summary"]])
    fields.extend(finding["claim"] for finding in evidence["findings"])
    return [value for value in fields if value and value.strip()], urls


def markdown_text(source):
    result = subprocess.run(["pandoc", "-f", "markdown-smart", "-t", "html"],
                            input=source, text=True, capture_output=True, check=True)
    require('class="math' not in result.stdout, "Unexpected math rendering in reviewed source")
    return Document(result.stdout).text


def check_links(documents):
    total = 0
    for path, document in list(documents.items()):
        require(len(document.ids) == len(set(document.ids)), f"Duplicate HTML IDs: {path.name}")
        for href in document.hrefs:
            link = urlsplit(href)
            if link.scheme or link.netloc:
                continue
            target = (path.parent / unquote(link.path)).resolve() if link.path else path
            require(target.is_file(), f"Missing link target in {path.name}: {href}")
            if link.fragment and target.suffix == ".html":
                if target not in documents:
                    documents[target] = Document(target.read_text())
                require(unquote(link.fragment) in documents[target].ids,
                        f"Missing anchor in {path.name}: {href}")
            total += 1
    return total


def check_counts(research, evidence):
    entries = [entry for family in research["families"] for entry in family["cards"]]
    require(sum(len(results) for results in evidence.values()) == 104, "Evidence result count changed")
    require(len(research["families"]) == 6 and len(entries) == 42, "Family/card count changed")
    require(Counter(entry["verify"]["status"] for entry in entries) == {"ok": 7, "corrected": 35},
            "Historical verification counts changed")
    require(Counter(source["fetched"] for entry in entries for source in entry["card"]["sources"])
            == {True: 158, False: 50}, "Historical source-entry counts changed")
    require(Counter(entry["verdict"] for family in research["families"]
                    for entry in family["negatives"]["negative_results"])
            == {"supports": 19, "partial": 7, "unreachable": 4}, "Negative-result verdict counts changed")
    votes = defaultdict(list)
    for entry in evidence["Verify"]:
        votes[entry["label"].split(":", 1)[1]].append(entry["result"]["refuted"])
    require(len(votes) == 25 and all(len(group) == 3 for group in votes.values()), "Claim/vote counts changed")
    require(sum(sum(group) for group in votes.values()) == 26, "Refutation count changed")
    require(sum(sum(group) >= 2 for group in votes.values()) == 8, "Majority-refuted count changed")
    require(sum(any(group) for group in votes.values()) == 10, "Any-refutation count changed")
    synthesis = (HERE / "reviewed-synthesis.md").read_text()
    sections = dict(re.findall(r"^## ([^\n]+)\n(.*?)(?=^## |\Z)", synthesis, re.MULTILINE | re.DOTALL))
    for name, pattern, expected in (
        ("Cross-family combinations", r"^### ", 8), ("Cross-family tensions", r"^### ", 7),
        ("Questions for the developers", r"^\d+\. ", 16), ("Gaps in this study", r"^- ", 15),
        ("Evidence base after correction", r"^\*\*E\d+ —", 10)):
        require(len(re.findall(pattern, sections[name], re.MULTILINE)) == expected, f"Wrong count: {name}")
    sweep = (HERE / "evidence/wgm/outC.txt").read_text()
    for arch, groups in (("gfx942", 2900600), ("gfx950", 2349600)):
        require(f"{arch} f16 rank_calls=800 tile_groups={groups} groups_with_nonidentical_latency=0" in sweep,
                f"Saved WGM totals differ for {arch}")
    require(sweep.count("baseline_top5_mismatch=0/800") == 2, "Saved baseline mismatch counts differ")


def check_baselines():
    import yaml

    baseline_dir = HERE.parents[1] / "python/tests/baselines/rankings"
    counts = {}
    maximum = 0
    for path in sorted(baseline_dir.glob("*.yaml")):
        if hasattr(yaml, "CSafeLoader"):
            results = yaml.load(path.read_text(), Loader=yaml.CSafeLoader)
        else:
            results = yaml.safe_load(path.read_text())
        count = 0
        for transposes in results.values():
            for problems in transposes.values():
                for rows in problems.values():
                    require(len(rows) == 5, f"Expected top-five in {path.name}")
                    require([row[-1] for row in rows[:3]] == [1, 4, 8]
                            and all(row[:-1] == rows[0][:-1] for row in rows[:3]),
                            f"Top-three WGM pattern differs in {path.name}")
                    maximum = max(maximum, len({tuple(row[:3]) for row in rows}))
                    count += 1
        counts[path.stem] = count
    require(counts == {"gfx1100": 1600, "gfx1101": 1600, "gfx1200": 2400, "gfx1201": 2400,
                       "gfx90a": 3200, "gfx942": 3200, "gfx950": 4000}, "Baseline row counts differ")
    require(maximum == 2, "Distinct macrotile maximum differs")
    print(f"Baseline inspection: {sum(counts.values()):,} rows, {len(counts)} architectures, max {maximum} macrotiles")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check-baselines", action="store_true", help="Also inspect saved ranking YAML (requires PyYAML)")
    args = parser.parse_args()
    render_report.validate_manifest()
    research = json.loads((HERE / "divergent-v2-results.json").read_text())
    evidence = json.loads((HERE / "deep-research-results.json").read_text())
    main_path = HERE.parent / "origami-research-2026-10-03.html"
    audit_path = HERE / "research-audit.html"
    documents = {path: Document(path.read_text()) for path in (main_path, audit_path)}
    reviewed, audit = documents[main_path], documents[audit_path]
    fields, urls = original_fields(research, evidence["Synthesize"][0]["result"])
    require(len(fields) == 1535, "Original nonempty text-field count changed")
    audit_text = audit.text
    missing = [value[:100] for value in fields if source_normalize(value) not in audit_text]
    require(not missing, f"Missing original text fields: {missing[:5]}")
    web_urls = {unquote(value) for value in urls if re.fullmatch(r"https?://\S+", value)}
    require(len(web_urls) == 181, "Original web-source count changed")
    require(web_urls <= {unquote(href) for href in audit.hrefs}, "Original web-source links missing")
    for value in urls:
        if not re.fullmatch(r"https?://\S+", value):
            require(normalize(value) in audit_text, f"Missing non-web source: {value}")
    cards = render_report.load_reviewed_cards()
    require(set(cards) == {entry["card"]["id"] for family in research["families"] for entry in family["cards"]},
            "Reviewed/original card IDs differ")
    for path, document in documents.items():
        require({value for value in document.ids if CARD_ID.fullmatch(value)} == set(cards),
                f"Missing or extra card anchors in {path.name}")
    for card_id, card in cards.items():
        require(markdown_text(card["body"]) in normalize("".join(reviewed.cards[card_id])),
                f"Reviewed body missing from its section: {card_id}")
    synthesis = (HERE / "reviewed-synthesis.md").read_text()
    for section in re.split(r"(?=^## )", synthesis, flags=re.MULTILINE):
        if section.strip():
            require(markdown_text(section) in reviewed.text, f"Missing corrected synthesis: {section.splitlines()[0]}")
    pilot_path = HERE.parent / "design-walkthrough-attention-2026-10-03.html"
    documents[pilot_path] = Document(pilot_path.read_text())
    pilot = render_report.render_walkthrough.build_walkthrough()
    require(markdown_text(pilot) in documents[pilot_path].text, "Missing standalone visual/code pilot text")
    require(markdown_text(pilot) in reviewed.text, "Missing embedded visual/code pilot text")
    snippets = re.findall(r"^```cpp\n(.*?)^```", pilot, re.MULTILINE | re.DOTALL)
    for document in (reviewed, documents[pilot_path]):
        for snippet in snippets:
            require(snippet.rstrip() in {block.rstrip() for block in document.code_blocks},
                    "A visual/code pilot listing differs from its source")
    snippet_count = len(snippets)
    for topic, body in render_report.render_design_series.build_series().items():
        path = HERE.parent / render_report.render_design_series.filename(topic, "html")
        documents[path] = Document(path.read_text())
        require(markdown_text(body) in documents[path].text, f"Missing standalone {topic} walkthrough")
        require(markdown_text(body) in reviewed.text, f"Missing embedded {topic} walkthrough")
        topic_snippets = re.findall(r"^```cpp\n(.*?)^```", body, re.MULTILINE | re.DOTALL)
        for document in (reviewed, documents[path]):
            for snippet in topic_snippets:
                require(snippet.rstrip() in {block.rstrip() for block in document.code_blocks},
                        f"A {topic} listing differs from its source")
        snippet_count += len(topic_snippets)
    guide_path = HERE.parent / "design-walkthroughs-2026-10-03.html"
    documents[guide_path] = Document(guide_path.read_text())
    guide_body = (HERE / "design-reading-guide.md").read_text().split("---", 2)[2]
    require(markdown_text(guide_body) in documents[guide_path].text, "Missing reading guide text")
    local_links = check_links(documents)
    check_counts(research, evidence)
    if args.check_baselines:
        check_baselines()
    print(f"PASS: {len(fields):,} original fields, {len(web_urls)} source links, {len(cards)} reviewed card bodies")
    print(f"PASS: corrected synthesis, summary counts, saved sweep, manifest, {local_links} local links and unique IDs")
    print(f"PASS: {1 + len(render_report.render_design_series.TOPICS)} standalone/embedded walkthroughs, {snippet_count} source-exact C++ listings per set, reading guide")


if __name__ == "__main__":
    main()
