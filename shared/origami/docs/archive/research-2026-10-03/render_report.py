"""Render the reviewed report and a separately labeled historical research audit."""

import argparse
import hashlib
import json
import re
import subprocess
import tempfile
from pathlib import Path
from urllib.parse import quote

import render_walkthrough
import render_design_series

HERE = Path(__file__).parent
DOCS = HERE.parents[1]
OUT = DOCS / "origami-research-2026-10-03.md"

FAMILY_TITLES = {
    "F1-costmodels": "Compiler cost models, query optimizers, autotuning, algorithm selection",
    "F2-staging": "Staged programming, partial evaluation, expression representations",
    "F3-criticalpath": "Critical-path and resource-contention models, adaptive fidelity",
    "F4-uq": "Uncertainty quantification, sensitivity, active learning, risk-aware selection",
    "F5-cpp": "C++ extensibility and Python-to-C++ model authoring",
    "F6-crossfield": "Connections from other fields",
}

CONVERGENCE = [
    ("Cost kinds and a typed Invalid result, after LLVM TargetTransformInfo", ["F1-costmodels-1", "F5-cpp-3"]),
    ("One model source evaluated by several interpreters or binding-time divisions", ["F2-staging-1", "F5-cpp-2", "F5-cpp-5"]),
    ("Statistical critical path (SSTA canonical forms, Clark's max)", ["F3-criticalpath-4", "F4-uq-2", "F6-crossfield-1"]),
    ("Plan diagrams and anorexic candidate-set reduction", ["F2-staging-4", "F6-crossfield-5"]),
    ("Fidelity ladder or cascade triggered by ranking margin", ["F1-costmodels-2", "F3-criticalpath-7", "F4-uq-5"]),
    ("Naming the binding constraint and its slack", ["F2-staging-7", "F3-criticalpath-1"]),
    ("Calibrating around the analytical model instead of replacing it", ["F1-costmodels-4", "F6-crossfield-2", "F6-crossfield-3"]),
]

SUMMARY = """\
This report collects ideas that could shape Origami's future design. Origami is
AMD's library that predicts GPU kernel cost and ranks candidate kernel
configurations. The report is divergent on purpose: it keeps competing
approaches side by side and does not rank technologies or propose a roadmap.

All ideas are grounded in the project brief
(`archive/deep-research-brief-2026-10-03.md`). The brief separates four kinds of input:
(A) the current implementation at commit `413bdefb94a`, (B) developer statements
from the 2026-10-02 meeting with transcript timestamps, (C) earlier design
proposals, and (D) unknowns. Card fields cite these as, for example,
"B: 14:46".

**Contents**

- 42 idea cards in six families. Each card separates the proposal from its
  evidence, conditions and limits, and first experiment. Experiment durations
  and benefits have not been validated.
- 8 cross-family combinations, 7 tensions between competing approaches, 16
  questions for the developers, and 15 gaps this study did not cover.
- 10 corrected evidence summaries, with their original claims and votes retained
  in the separate historical audit.
- A saved measurement of GEMM estimation-mode behavior, in the next section.
- Four [connected visual/code walkthroughs](design-walkthroughs-2026-10-03.html):
  workload ownership, prediction outcomes, plan identity, and staged evaluation.
  Each includes current source, a compiled alternative, and migration limits.

**How the cards were checked**

The original run assigned a checker to each card's principal sources. Some checks
used previously extracted text or abstracts rather than fresh full-text fetches.

- The original checker statuses were 7 `ok` and 35 `corrected`; even some `ok`
  cards had qualifications. All 42 now have edited reading versions incorporating
  corrections, with doubtful details removed or explicitly limited.
- All ideas are retained. Full original arguments, numbers, citations, and
  checker notes remain in the [historical audit](archive/research-2026-10-03/research-audit.html).
  That archive contains known errors and is not the corrected reading version.
- Original authors marked 158 of 208 source entries as read and 50 as recalled.
  These are source-entry counts, not unique-source or full-text-verification counts.
- The original negative-result check recorded 19 supporting, 7 partial, and
  4 unreachable verdicts over 30 entries. Qualifications now appear with the ideas.
- The eight combinations were rewritten from the full corrected reading versions.
  Original mechanisms truncated to 600 characters are no longer their input.

**Limits**

- Models wrote and checked the original material. The correction pass used those
  saved checks and local source evidence; it is not a fresh verification of every
  external source. Agreement between agents is not a confidence calibration.
- No proposed architecture has been validated against Origami. The WGM sweep
  measures current estimation behavior, and an earlier evaluator pilot remains
  anecdotal; neither establishes the proposed designs' benefit.
- Ryan Swann's Python DSL prototype was not available to this study, so no
  card describes its internals.
"""

WGM = """\
## Measured: GEMM estimation ignores candidate WGM; simulation consumes it

Workgroup mapping (WGM) is a candidate configuration field that sets how
workgroups are laid out over output tiles. Origami's analytical GEMM estimation
path predicts its own mapping. The Formocast simulation path consumes the supplied
mapping, so the conclusion is specific to estimation mode.

**Mechanism (from the code at `413bdefb94a`)**

- `predict_workgroup_mapping` (`src/origami/gemm.cpp:260`) computes its own
  mapping and never reads `config.workgroup_mapping`.
- `gemm.cpp:110` stores that predicted mapping in the evaluation context, and
  the latency code reads the context value (`gemm.cpp:1144`).
- `gemm.cpp:2621` dispatches simulation requests to Formocast. The assignment at
  `gemm.cpp:2765` supplies `config.workgroup_mapping` as simulation input, which
  `src/simulator/tensilelite/formocast_simulator.cpp:521` reads. It is not merely
  returned metadata.
- The attention model (`attention.cpp`) does read the candidate's value.

**Measurement**

The saved measurement used f16 and hardware descriptions for gfx942 and gfx950,
with default estimation-mode configurations. Origami was built from develop at
`413bdefb94a` in a container. These are CPU model evaluations, not measured GPU
latencies. The correction pass inspected the saved results without rerunning the
container experiment. See the [script, logs, and reproduction instructions](archive/research-2026-10-03/README.md).

- Candidates that differ only in WGM got bit-identical predicted latency in all
  reported estimation cases:
  - 24 single-candidate cases, each run with WGM values 1, 4, 8, 2, 16, -4
    and 0;
  - a full sweep over 200 problems x 4 transposes x 2 architectures, which
    covered 5,250,200 (tile, MFMA instruction shape, occupancy)
    groups, with zero groups differing.
- For these WGM-only ties, reversing the input order to 8, 4, 1 reverses the top 3.
- Some exact ties between different MFMA instruction shapes are also broken
  by input order. One example is on gfx950: tile 512x512x32 with 16x16x32
  versus 32x32x16, both at occupancy 2.

**Consequence for the ranking-regression baselines**

The baselines in `python/tests/baselines/rankings/` are generated with WGM
values 1, 4 and 8. In all 18,400 entries across 7 architectures, the top 3
are the same tile repeated with WGM 1, 4 and 8. A recorded top-5 therefore
contains at most 3 distinct tiles by that observation alone; the full baseline
inspection found at most 2 distinct macrotiles in each recorded top-five row.
WGM variants are not distinguished by estimation cost in the measured cases.
Other dtypes and simulation behavior were not executed in this measurement.

The modes also need a units audit before any proposed fidelity cascade:
estimation returns cycles, while the current Formocast wrapper returns
`perf.microSeconds`. Scores cannot be pooled as interchangeable raw numbers.
"""

AUDIT_HEADER = """\
This is the **historical, uncorrected research output**, retained for provenance.
It contains known factual errors, misleading source attributions, and synthesis
that did not receive the original corrections. Do not use an original claim in
preference to the [corrected report](../../origami-research-2026-10-03.html).

All original card fields, source-check notes, cross-family material, and evidence
summaries are retained here. Their labels and confidence votes are historical.
The edited reading versions replace incorrect arguments in the main report;
the verifier notes below explain why original statements needed revision.
"""

METHOD = """\
## Method and reproducibility

- Original evidence run: `wf_45857152-cec`, with 104 saved agent results.
  Its verification stage contains 25 distinct claims with 3 verdicts each:
  75 verdicts, including 26 refutation votes. Eight claims received majority
  refutation and ten received at least one refutation. These counts describe votes,
  not 75 independent claims. The original exclusion rule was not preserved in
  these result files, so this report does not claim that every singly refuted
  assertion was excluded.
- Original idea run: `wf_c4f24152-8e0`, 97 results. Its combination input omitted
  correction bodies and truncated original mechanisms. The present synthesis was
  edited from the corrected cards, not reused as verified output.
- Reading sources: `archive/research-2026-10-03/reviewed-cards.md` and
  `archive/research-2026-10-03/reviewed-synthesis.md`. All 42 stable card IDs remain.
  Technique maturity labels come from the original run, not validated Origami use.
- Original JSON results remain unchanged. A manifest binds this correction pass
  to their hashes and records the archived evidence hashes.
- The historical audit preserves original content, including known errors.
  It is not a second set of current recommendations.
- Rebuild, verification, measurement scope, and environment limitations are
  documented in [the research README](archive/research-2026-10-03/README.md).
  Rendering verification checks normalized text presence, local links, and
  reproducible output; it does not prove literal character identity or source truth.
"""


SPECIAL = re.compile(r"([\\*_~^$<>\[\]#|@])")
LIST_START = re.compile(r"^\s*(?:[-+*]|\(?\d+[.)]|\(?(?:[a-zA-Z]|[ivxlcIVXLC]{1,5})[.)])\s")


def esc(s):
    text = (s or "").strip()
    parts = text.split("`")
    if len(parts) % 2 == 0:
        out = SPECIAL.sub(r"\\\1", text).replace("`", "\\`")
    else:
        out = "`".join(p if i % 2 else SPECIAL.sub(r"\\\1", p) for i, p in enumerate(parts))
    lines = out.split("\n")
    fixed = []
    for i, line in enumerate(lines):
        if i and LIST_START.match(line) and lines[i - 1].strip() and not LIST_START.match(lines[i - 1]):
            fixed.append("")
        fixed.append(line)
    return "\n".join(fixed)


def url(u):
    return quote(u.strip(), safe=":/?#[]@!$&'*+,;=%~-._")


def link(u):
    u = (u or "").strip()
    if re.match(r"https?://\S+$", u):
        return f"<{url(u)}>"
    return f"`{u}`" if "`" not in u else esc(u)


def field(label, text):
    body = esc(text)
    if LIST_START.match(body.split("\n")[0]):
        return [f"**{label}.**", "", body]
    return [f"**{label}.** {body}"]


def cardref(card_id):
    return f"[{card_id}](#{card_id})"


def quoted(text):
    return [f"> {line}" if line else ">" for line in text.split("\n")]


def source_line(s):
    flag = "read in-session" if s.get("fetched") else "cited from memory"
    if re.match(r"https?://\S+$", s["url"].strip()):
        head = f"[{esc(s['title'])}]({url(s['url'])})"
    else:
        head = f"{esc(s['title'])} ({link(s['url'])})"
    return f"- {head} ({esc(s['kind'])}, {flag}): {esc(s['supports'])}"


def render_card(c, v):
    lines = [
        f"#### {c['id']}: {esc(c['title'])} {{#{c['id']}}}",
        "",
        f"*Maturity:* {esc(c['maturity'])} \\| *Uses:* {esc(', '.join(c.get('uses') or [])) or 'none stated'} \\| *Citation check:* **{v['status'] if v else 'unchecked'}**",
        "",
    ]
    for key, label in [
        ("mechanism", "Mechanism"), ("need", "Need (brief items)"),
        ("published_results", "Published results"), ("extrapolation", "Extrapolation for Origami (not established by sources)"),
        ("assumptions", "Assumptions"), ("limitations", "Limitations"), ("negative_results", "Negative results"),
        ("experiment", "Experiment"), ("transfers", "What transfers"), ("new_research", "What would be new research"),
    ]:
        lines += [*field(label, c.get(key)), ""]
    lines += ["**Sources.**", "", *[source_line(s) for s in c["sources"]], ""]
    if v:
        if esc(v.get("corrections")):
            lines += [*quoted("\n".join(field("Verifier corrections (override the card where they conflict)", v["corrections"]))), ""]
        if esc(v.get("labeling_issue")):
            lines += [*quoted("\n".join(field("Labeling issue", v["labeling_issue"]))), ""]
        checks = [f"`{k['verdict']}` {link(k['url'])}: {esc(k['note'])}" for k in v.get("source_checks", [])]
        if checks:
            lines += ["<details><summary>Source checks</summary>", "", *[f"- {x}" for x in checks], "", "</details>", ""]
    return lines


def build_audit(r, ev):
    fams, comb = r["families"], r["combined"]

    L = ["---", 'title: "Origami research: historical uncorrected audit"', 'date: "2026-10-03"', "lang: en", "---", "", AUDIT_HEADER]

    L += ["## Ideas that came up in more than one family", "",
          "Agents in separate families proposed these ideas independently. Repetition is not a ranking: it shows "
          "where the fields overlap, and the cards differ in mechanism and in which experiment they propose.", ""]
    L += [f"- {t}: {', '.join(cardref(i) for i in ids)}" for t, ids in CONVERGENCE] + [""]

    L += ["## Evidence base (convergent run)", "",
          "These findings come from a separate run that checked claims rather than generating ideas. Three "
          "independent agents voted on each claim; the vote and the confidence follow each finding.", "", esc(ev["summary"]), ""]
    for i, f in enumerate(ev["findings"], 1):
        L += [f"**E{i}** ({f['confidence']} confidence, vote {f['vote']}). {esc(f['claim'])}", "",
              "Sources: " + ", ".join(link(u) for u in f["sources"]), ""]

    L += ["## Idea families", ""]
    for fam in fams:
        L += [f"### {fam['family']}: {FAMILY_TITLES[fam['family']]}", "", "**Cards.**", ""]
        L += [f"- {cardref(it['card']['id'])} {esc(it['card']['title'])} ({esc(it['card']['maturity'])}; check: "
              f"{it['verify']['status'] if it.get('verify') else 'unchecked'})" for it in fam["cards"]] + [""]
        comp = fam["shortlist"].get("competing", [])
        if comp:
            L += ["**Tensions within this family.**", ""]
            L += [f"- {esc(t['tension'])} Sides: {'; '.join(esc(x) for x in t['sides'])}. What would decide it: {esc(t['what_would_decide'])}" for t in comp] + [""]
        for item in fam["cards"]:
            L += render_card(item["card"], item.get("verify"))
        neg = (fam.get("negatives") or {}).get("negative_results", [])
        if neg:
            L += [f"**Negative results for {fam['family']}.**", ""]
            L += [f"- `{n['verdict']}` {esc(n['finding'])} ({link(n['source_url'])}{'' if n['fetched'] else ', not fetched'}). Lesson: {esc(n['lesson'])}" for n in neg] + [""]

    L += ["## Cross-family combinations", "",
          "Each combination is speculative unless it names a published precedent.", ""]
    for x in comb["combinations"]:
        L += [f"### {esc(x['title'])}", "",
              f"*Cards:* {', '.join(cardref(i) for i in x['card_ids'])} \\| *Speculative:* {'yes' if x['speculative'] else 'no'}", "",
              *field("Mechanism", x["mechanism"]), "", *field("Why together", x["why_together"]), "",
              *field("Risks", x["risks"]), "", *field("Experiment", x["experiment"]), ""]

    L += ["## Cross-family tensions", "", "Alternatives are preserved; none is picked as the winner.", ""]
    for t in comb["tensions"]:
        L += [f"### {esc(t['tension'])}", "", *[f"- {esc(p)}" for p in t["positions"]], "",
              *field("Evidence that would decide it", t["evidence_that_would_decide"]), ""]

    L += ["## Questions for the developers", ""]
    for i, q in enumerate(comb["questions"], 1):
        L += [f"{i}. **{esc(q['question'])}** {esc(q['why_it_matters'])} *Ask or measure:* {esc(q['ask'])}"]
    L += ["", "## Gaps in this study", "", *[f"- {esc(g)}" for g in comb["gaps"]], ""]

    L += ["## Preserved inputs", "",
          "The original [idea results](divergent-v2-results.json) and "
          "[evidence results](deep-research-results.json) are unchanged. "
          "See [reproduction instructions](README.md) for the correction manifest and checks.", ""]
    return "\n".join(L)


def load_reviewed_cards():
    source = (HERE / "reviewed-cards.md").read_text()
    headings = list(re.finditer(r"^### (F[1-6]-[a-z0-9]+-\d+): (.+)$", source, re.MULTILINE))
    cards = {}
    for position, heading in enumerate(headings):
        card_id, title = heading.groups()
        if card_id in cards:
            raise ValueError(f"Duplicate reviewed card: {card_id}")
        end = headings[position + 1].start() if position + 1 < len(headings) else len(source)
        body = source[heading.end():end].strip()
        for label in ("Proposal", "Evidence", "Conditions and limits", "Experiment", "Sources"):
            if f"**{label}.**" not in body:
                raise ValueError(f"Missing {label} in {card_id}")
        cards[card_id] = {"title": title, "body": body}
    return cards


def validate_manifest():
    manifest = json.loads((HERE / "review-manifest.json").read_text())
    for relative, expected in manifest["preserved_files"].items():
        actual = hashlib.sha256((HERE / relative).read_bytes()).hexdigest()
        if actual != expected:
            raise ValueError(f"Preserved input changed: {relative}; review before regenerating")


def build_reviewed(research, cards, walkthrough, series):
    originals = [entry["card"] for family in research["families"] for entry in family["cards"]]
    if set(cards) != {card["id"] for card in originals}:
        raise ValueError("Reviewed and original card IDs differ")
    synthesis = (HERE / "reviewed-synthesis.md").read_text()
    evidence, combinations = synthesis.split("## Cross-family combinations", 1)
    lines = ["---", 'title: "Origami future design: corrected divergent research"',
             'date: "2026-10-03"', "lang: en", "---", "", SUMMARY, WGM,
             "## Ideas that connect families", "",
             "These connections organize the ideas; repetition is not evidence of correctness.", ""]
    lines.extend(f"- {title}: {', '.join(cardref(card_id) for card_id in ids)}"
                 for title, ids in CONVERGENCE)
    lines.extend(["", evidence, "## Idea families", ""])
    for family in research["families"]:
        lines.extend([f"### {family['family']}: {FAMILY_TITLES[family['family']]}", "", "**Cards.**", ""])
        for entry in family["cards"]:
            card_id = entry["card"]["id"]
            lines.append(f"- {cardref(card_id)} {cards[card_id]['title']}")
        lines.append("")
        for entry in family["cards"]:
            original = entry["card"]
            card_id = original["id"]
            reviewed = cards[card_id]
            lines.extend([
                f"#### {card_id}: {reviewed['title']} {{#{card_id}}}", "",
                f"*Underlying technique label from original run:* {original['maturity']} | "
                f"*Proposed uses:* {', '.join(original['uses'])}", "",
                f"[Original card, sources, and verification history]"
                f"(archive/research-2026-10-03/research-audit.html#{card_id}) "
                "(historical text contains known errors).", "", reviewed["body"], ""])
            if card_id == "F5-cpp-1":
                lines.extend([
                    "[Read the visual/code pilot as a separate page](design-walkthrough-attention-2026-10-03.html).",
                    "", render_walkthrough.embedded(walkthrough), ""])
            for topic, body in series.items():
                if card_id == render_design_series.TOPICS[topic]["card"]:
                    lines.extend([
                        f"[Read this worked design as a separate page]({render_design_series.filename(topic, 'html')}).",
                        "", render_design_series.embedded(topic, body), ""])
    lines.extend(["## Cross-family combinations" + combinations, METHOD])
    return "\n".join(lines).rstrip() + "\n"


def build_documents():
    validate_manifest()
    research = json.loads((HERE / "divergent-v2-results.json").read_text())
    evidence = json.loads((HERE / "deep-research-results.json").read_text())["Synthesize"][0]["result"]
    cards = load_reviewed_cards()
    walkthrough = render_walkthrough.build_walkthrough()
    series = render_design_series.build_series()
    digest = ["# Reviewed synthesis input", "",
              "Generated from the complete corrected cards. Read conditions, evidence limits, "
              "and experiments together with each proposal. All Origami combinations remain speculative.", ""]
    for card_id, card in cards.items():
        digest.extend([f"## {card_id}: {card['title']}", "", card["body"], ""])
    documents = {
        OUT: build_reviewed(research, cards, walkthrough, series),
        DOCS / "design-walkthrough-attention-2026-10-03.md": render_walkthrough.standalone(walkthrough),
        DOCS / "design-walkthroughs-2026-10-03.md": (HERE / "design-reading-guide.md").read_text(),
        HERE / "research-audit.md": build_audit(research, evidence),
        HERE / "reviewed-synthesis-input.md": "\n".join(digest),
    }
    documents.update({DOCS / render_design_series.filename(topic): render_design_series.standalone(topic, body)
                      for topic, body in series.items()})
    return documents


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Check generated files without changing them")
    args = parser.parse_args()
    documents = build_documents()
    with tempfile.TemporaryDirectory(prefix="origami-report-") as temporary:
        for destination, markdown in documents.items():
            temporary_md = Path(temporary) / destination.name
            temporary_md.write_text(markdown)
            if args.check:
                if not destination.exists() or destination.read_text() != markdown:
                    raise SystemExit(f"Stale Markdown: {destination}")
            else:
                destination.write_text(markdown)
            if destination.name == "reviewed-synthesis-input.md":
                continue
            temporary_html = temporary_md.with_suffix(".html")
            subprocess.run([
                "pandoc", "-f", "markdown-smart", str(temporary_md), "-s", "--toc", "--toc-depth=3",
                "-H", str(DOCS / "archive/design-followup-style.html"), "-o", str(temporary_html),
            ], check=True)
            html = destination.with_suffix(".html")
            if args.check:
                if not html.exists() or html.read_bytes() != temporary_html.read_bytes():
                    raise SystemExit(f"Stale HTML: {html}")
            else:
                html.write_bytes(temporary_html.read_bytes())
    print("Generated artifacts match their sources" if args.check else "Rendered research report, five walkthroughs, reading guide, audit, and synthesis input")


if __name__ == "__main__":
    main()
