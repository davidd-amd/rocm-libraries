# Expanded design discussions: validation — 2026-10-03

The expansion adds prediction outcomes, fixed/automatic planning, and staged
evaluation to the existing attention walkthrough. A reading guide connects the
four discussions and distinguishes their independent experimental interfaces.
No production Origami code was modified.

## Completed checks

- Python syntax checks passed for the changed rendering and verification scripts.
- `verify_walkthrough.py` passed for the original attention example and tests.
- `verify_design_series.py` compiled all three additional examples using C++17,
  `-O2`, `-Wall -Wextra -Werror -pedantic`, then ran their assertions and compared
  their exact standard output with the documented output blocks.
- The outcomes example preserves a policy-excluded cost, distinguishes capacity
  and unsupported outcomes, and checks empty/all-unavailable input, zero-cost ties,
  and invalid numeric input.
- The planning example preserves fixed mapping values and execution identity,
  calls the automatic planner once, and checks invalid tiles, unsupported mappings,
  and missing fixture entries.
- The staging example checks numeric and explanation results against a direct
  reference over 432 bounded combinations of supplied phase inputs. It checks
  zero iterations, both overlap choices, reuse with changed memory cost, and
  rejection of a negative dynamic input. This is not full-model parity.
- Diagram checks passed for SVG/Excalidraw label consistency, IDs, arrow/text
  bindings, node text bounds, and accessible descriptions.
- `verify_report.py` passed: 1,535 original research fields remain in the audit,
  181 original web-source links remain links, all 42 reviewed cards remain,
  1,148 local links resolve, and all 26 C++ listings are source-exact in both the
  standalone and embedded sets. Reading-guide and walkthrough prose is present
  in the generated HTML after normalization.
- `render_report.py --check` reproduces the generated Markdown and HTML.
- A local headless Chromium check found one inline figure and eight code/output
  blocks on each new standalone page, with unique IDs and no page-level horizontal
  overflow at 1280-pixel desktop or 390-pixel mobile widths. Diagrams scroll within
  their figures on mobile. The reading guide also fits the mobile viewport.
  All three diagrams were visually inspected. External HTTP requests were blocked.

## Evidence limits

Current-code excerpts come from source version
`413bdefb94ab43c65c944a345c7fdae123f53827`. The old research JSON and archived
measurement evidence remain unchanged and pass their hash checks. The saved WGM
sweep was not rerun. Outcome and plan costs are invented fixtures; staging inputs
are an arithmetic experiment, not measurements from a device.

These checks do not establish GPU performance, model accuracy, legacy ranking
parity, a complete execution-plan schema, a production-safe result protocol, or a
faster binary. Browser checks used local files, not the artifact viewer's routing.
The documentation records the remaining compatibility, model, and measurement
requirements before adoption.
