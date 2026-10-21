# Attention visual/code pilot: validation

Completed on 2026-10-03. This is a documentation and API-design experiment;
no production Origami code changed and no GPU performance was measured.

- `verify_walkthrough.py` passes with `g++`, C++17, `-O2`, and warnings as errors.
  The example's actual standard output exactly matches the documented fixture
  output. The separate test executable covers owner-defined attention and
  reduction types, policy replacement, stable ties, one evaluation per candidate,
  owned result values, empty/all-rejected inputs, invalid numeric scores, the
  1% boundary, zero cost, and an unsupported fixture problem. Compile-time checks
  reject applying the attention fixture to a reduction configuration.
- Diagram checks pass: unique IDs, reciprocal arrow/text bindings, node text
  bounds, consistent SVG/Excalidraw labels, and accessible SVG description.
- `verify_report.py --check-baselines` passes, including the existing research
  checks and all eight source-exact C++ listings in both the standalone and
  embedded pilot. Research/audit/pilot local-link checking covers 586 links;
  a separate follow-up-page check covers 72.
- `render_report.py --check` reproduces the generated Markdown and HTML.
  The old-code snippets come from commit
  `413bdefb94ab43c65c944a345c7fdae123f53827`; proposed snippets come from the C++
  files compiled by the pilot check, not separately maintained code blocks.
- A local headless Chromium render shows one inline diagram and ten code/output
  blocks on the standalone page. At 1280-pixel desktop and 390-pixel mobile
  viewports, the page has no horizontal overflow. On mobile, the diagram scrolls
  inside its figure instead of shrinking its labels to unreadable sizes.
  The desktop diagram was visually inspected for clipped text and overlapping
  arrows. External network requests were blocked during the browser check.

The fixture costs are invented. These checks do not establish cost-model
accuracy, attention-variant coverage, legacy ranking parity, a binary plugin
interface, reduced compile time, or improved runtime performance. Following user
review, the explanation structure is the accepted minimum for later walkthroughs;
the architecture remains a proposal. The subsequent prose revision changes the
narrative, not the diagram, C++ examples, or their expected results.
