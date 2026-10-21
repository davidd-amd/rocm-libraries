---
title: "Plan identity: separate choosing settings from evaluating them"
date: "2026-10-03"
lang: en
---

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
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="plans-flow-title plans-flow-desc">
<title id="plans-flow-title">Choose a plan explicitly before predicting its cost</title>
<desc id="plans-flow-desc">GEMM estimation predicts its own workgroup mapping. The proposed fixed and automatic request paths produce an explicit plan that evaluation reads without replanning.</desc>
<defs><marker id="plans-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466"/></marker></defs>
<rect width="1040" height="950" fill="white"/>
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<text x="20" y="40" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="25" font-weight="bold"><tspan x="20" dy="0">Choose a plan explicitly before predicting its cost</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — worked example</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Caller supplies a mapping</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">GEMM estimation context</tspan><tspan x="260" dy="28.75">predicts its own mapping</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Analytical model evaluates</tspan><tspan x="260" dy="28.75">context-selected mapping</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Result keeps config_t</tspan><tspan x="260" dy="28.75">including requested fields</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Fixed versus automatic intent</tspan><tspan x="260" dy="28.75">not explicit in this call</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Fixed or automatic request</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Honor a fixed mapping</tspan><tspan x="780" dy="28.75">or call a planner once</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">ResolvedPlan</tspan><tspan x="780" dy="28.75">records the chosen mapping</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Prediction reads the plan</tspan><tspan x="780" dy="28.75">no planner argument</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Plan identity + cost</tspan><tspan x="780" dy="28.75">refer to the same settings</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">This left path is estimation, not simulation.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">The example supports three mapping values.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2"/>
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show evaluation flow, not compile-time dependencies.</tspan></text>
</svg>
<figcaption>The left column is specifically GEMM estimation. Formocast simulation
already consumes the supplied mapping. The proposal separates choosing settings
from evaluating settings; it does not supply a new mapping heuristic.</figcaption>
</figure>

## 2. The supplied and evaluated settings differ today {#plans-current}

These excerpts come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
The estimation context assigns its mapping from a prediction function:

`src/origami/gemm.cpp:108–110` — exact excerpt:

```cpp

  // Workgroup mapping
  wgm = predict_workgroup_mapping(problem, hardware, config, grid_m, grid_n, splitting_factor);
```

`predict_workgroup_mapping` (`gemm.cpp:260`) derives a mapping without reading
`config.workgroup_mapping`. Downstream code reads `context.wgm`
(`gemm.cpp:1144`). Changing only the supplied WGM field therefore does not change
that analytical mapping. The returned result contains a copy of the input
configuration (`origami.cpp:702–707`), not a record of every internal model choice.

Contrast that with the Formocast wrapper, which assigns the supplied mapping
to simulator input:

`src/origami/gemm.cpp:2765–2769` — exact excerpt:

```cpp
  size_mapping.workGroupMapping         = config.workgroup_mapping;
  size_mapping.workGroupMappingXCC      = tparams(config).workgroup_mapping_xcc;
  size_mapping.workGroupMappingXCCGroup = tparams(config).workgroup_mapping_xcc_group;
  size_mapping.globalSplitUCoalesced    = tparams(config).global_split_u_coalesced;
  size_mapping.globalSplitUWorkGroupMappingRoundRobin =
```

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

```cpp
struct Tile {
    std::size_t rows;
    std::size_t columns;
    std::size_t depth;
};

struct FixedRequest {
    Tile tile;
    int mapping;
};

struct AutomaticRequest {
    Tile tile;
};
```

The resolved value holds the tile and mapping privately and has no field setters.
It can be copied or replaced as a value, but prediction cannot quietly edit its
mapping. This small domain supports mappings 1, 4, and 8:

```cpp
class ResolvedPlan {
public:
    static ResolvedPlan fixed(FixedRequest request) {
        if (request.tile.rows == 0 || request.tile.columns == 0 || request.tile.depth == 0) {
            throw std::invalid_argument("zero tile dimension");
        }
        if (request.mapping != 1 && request.mapping != 4 && request.mapping != 8) {
            throw std::invalid_argument("mapping outside this example's domain");
        }
        return ResolvedPlan(request.tile, request.mapping);
    }

    int mapping() const { return mapping_; }

    auto execution_key() const {
        return std::make_tuple(tile_.rows, tile_.columns, tile_.depth, mapping_);
    }

private:
    ResolvedPlan(Tile tile, int mapping) : tile_(tile), mapping_(mapping) {}
    Tile tile_;
    int mapping_;
};
```

Real Origami also has negative mappings and more launch parameters. Rejecting
those values here is an example limitation, not a proposed library rule.
A production plan must represent all relevant supported settings, including
splitting, backend parameters, and other mapping dimensions.

Automatic preparation calls a supplied planner once, then uses the same validation
as a fixed request:

```cpp
template<class ChooseMapping>
ResolvedPlan prepare(AutomaticRequest request, ChooseMapping choose_mapping) {
    return ResolvedPlan::fixed({request.tile, choose_mapping(request.tile)});
}
```

The planner is a Strategy in Iglberger's sense: it varies how the requested choice
is made. The resulting plan is data, not a Command merely because it will be used
later. Recording a choice does not require inheritance or expression templates.

## 4. Evaluation and identity refer to the resolved choice {#plans-evaluation}

The test evaluator has no planner argument. It looks up invented costs for three
exact plans, using every field represented in this small example:

```cpp
double fixture_prediction(const ResolvedPlan& plan) {
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 1)) return 120.0;
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 4)) return 110.0;
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 8)) return 100.0;
    throw std::invalid_argument("plan absent from fixture");
}
```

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
