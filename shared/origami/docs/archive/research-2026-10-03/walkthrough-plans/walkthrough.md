**Worked design example · proposed alternative, not a production patch.**
A developer comparing two kernel configurations needs each reported cost to
refer to the settings being compared. A caller asking Origami to *choose*
settings has a different need. Combining those requests can make an apparently
fixed candidate change meaning during prediction.

At **28:24** in the October 2 meeting, Ryan discussed backend-specific schedules
and hardware “what-if” analysis. To vary a setting and interpret the result, we
need to know whether evaluation honored that setting or chose another internally.

Workgroup mapping (WGM) provides a concrete example. It determines how groups of
GPU threads are assigned over output tiles, or blocks of matrix work. The current
analytical GEMM path predicts a mapping of its own. This discussion separates
fixed evaluation from automatic planning without claiming today's automatic
choice is wrong.

## 1. Two questions deserve different requests {#plans-boundary}

“What does this exact mapping cost?” and “Choose a mapping and estimate its cost”
can share an evaluator, but not an ambiguous input convention. The proposed
planner produces a resolved plan: a value recording the choices evaluation will
consume. A fixed request bypasses the planner's choice.

<figure>
@@DIAGRAM@@
<figcaption>The left column is specifically GEMM estimation. Formocast simulation
already consumes the supplied mapping. The proposal separates choosing settings
from evaluating settings; it does not supply a new mapping heuristic.</figcaption>
</figure>

## 2. The supplied and evaluated settings differ today {#plans-current}

These excerpts come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
The estimation context assigns its mapping from a prediction function:

@@CURRENT_WGM@@

`predict_workgroup_mapping` (`gemm.cpp:260`) derives a mapping without reading
`config.workgroup_mapping`. Downstream code reads `context.wgm`
(`gemm.cpp:1144`). Changing only the supplied WGM field therefore does not change
that analytical mapping. The returned result contains a copy of the input
configuration (`origami.cpp:702–707`), not a record of every internal model choice.

Contrast that with the Formocast wrapper, which assigns the supplied mapping
to simulator input:

@@CURRENT_SIMULATION@@

The simulator reads it at `formocast_simulator.cpp:521`. The distinction is not
“Origami ignores mapping”; these two modes obtain their mapping differently.
A fixed-plan interface would expose that difference without making callers read
each backend to discover it.

The [saved WGM evidence](origami-research-2026-10-03.html#measured-gemm-estimation-ignores-candidate-wgm-simulation-consumes-it)
reports 5,250,200 WGM-only candidate groups with identical estimation costs for
f16 using gfx942/gfx950 descriptions. Those are saved CPU model evaluations,
not GPU timings; no new sweep is claimed here. They illustrate why repeating
WGM variants need not add distinct analytical information to a ranking.

## 3. Resolve the request before evaluating it {#plans-alternative}

Fixed and automatic requests have different types. The fixed request carries
the mapping to honor; the automatic request asks a planner to supply one:

@@REQUEST_TYPES@@

The resolved value holds the tile and mapping privately and has no field setters.
It can be copied or replaced as a value, but prediction cannot quietly edit its
mapping. This small domain supports mappings 1, 4, and 8:

@@RESOLVED_PLAN@@

Real Origami also has negative mappings and more launch parameters. Rejecting
those values here is an example limitation, not a proposed library rule.
A production plan must represent all relevant supported settings, including
splitting, backend parameters, and other mapping dimensions.

Automatic preparation calls a supplied planner once, then uses the same validation
as a fixed request:

@@PREPARE_FUNCTION@@

The planner is a Strategy in Iglberger's sense: it varies how the requested choice
is made. The resulting plan is data, not a Command merely because it will be used
later. Recording a choice does not require inheritance or expression templates.

## 4. Evaluation and identity refer to the resolved choice {#plans-evaluation}

The test evaluator has no planner argument. It looks up invented costs for three
exact plans, using every field represented in this small example:

@@FIXTURE_EVALUATOR@@

This table is not an analytical model and does not show that mapping 8 is faster
on a GPU. Its purpose is to make loss of the mapping observable: two fixed requests
must reach different entries, and repeated evaluation of an automatic plan must
not invoke the planner again.

`execution_key()` includes mapping, so plans are not merged simply because their
tile dimensions match. It omits *how* the settings were selected: fixed and
automatic requests resolving to the same settings describe the same execution
within this domain.

This is **not a complete prediction-cache key**. Reuse also depends on the
problem, hardware/profile and model version, relevant candidate-set context,
and all execution parameters that affect the result. Execution identity,
prediction reuse, and “same tile for a tie-break” are different equivalence rules.

## 5. What the executable demonstrates {#plans-result}

```text
fixed: mapping=1 cost=120; mapping=8 cost=100
automatic: mapping=4 cost=110 planning_calls=1
plan identity retains mapping; unsupported fixture inputs are rejected
```

Fixed requests retain mappings 1 and 8, and their keys differ. The automatic
request records mapping 4; two evaluations leave the planning-call count at one.
Assertions also check equivalent fixed plans, zero tile dimensions, unsupported
mappings, and absent fixture entries.

This demonstrates a reproducible input to evaluation, not better prediction
accuracy. A real fixed-plan evaluator must consume mapping in its equations.
Storing a `ResolvedPlan` while still calling today's internal mapping-selection
function would leave the original issue intact.

## 6. A compatible path and unresolved choices {#plans-migration}

Keep automatic estimation under its existing behavior. Introduce a fixed-plan
experiment beside it, and have backend adapters declare which mode they support.
An unsupported fixed-plan request must not silently use automatic settings.

Before moving a caller, compare returned settings with those consumed by the
analytical and simulation paths. Test defaults, signed mappings, splitting,
backend conversions, and candidate identity. Check the actual launch too: a model
plan does not prove an executable backend implements those settings. Estimation
and simulation costs also need a units audit before comparison.

Automatic planning can depend on problem shape. If shape is unknown, the result
cannot yet be a fully fixed launch plan. Retain unresolved choices explicitly or
delay preparation; do not freeze shape-dependent mapping because hardware and
tile dimensions are already known.

The practical gain is an answer to “what did we evaluate?” The next discussion
asks [which work can be prepared once and which must remain dynamic](design-walkthrough-staging-2026-10-03.html).

## 7. Reproduce the example {#plans-reproduce}

The complete C++17 source and assertions are in
`archive/research-2026-10-03/walkthrough-plans/example.cpp`, alongside editable Excalidraw
and inline SVG diagrams. From the repository root:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

[Return to the design reading guide](design-walkthroughs-2026-10-03.html).
