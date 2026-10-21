---
title: "Origami visual/code pilot: attention without a GEMM-shaped boundary"
date: "2026-10-03"
lang: en
---

**Worked design example · proposed alternative, not a production patch.**
This is the first of [four connected design walkthroughs](design-walkthroughs-2026-10-03.html).

An attention developer and a GEMM developer both need to choose among candidate
GPU kernels. They can share the machinery that collects costs and orders candidates
without necessarily sharing the fields that describe those candidates. Today's
Origami interface couples these two choices: it accepts a common set of records,
and its ranker interprets some of their fields as GEMM tile geometry. GEMM means
general matrix-matrix multiplication; a tile is a block of matrix work.

The consequence appears when adding a workload, not when adding more candidates.
An attention developer may need separately named query and key/value head counts.
A reduction developer may have a block size but no matrix tile at all. Through
the current interface, they must extend the shared representation or translate
their concepts into the fields it already understands. Selecting a different cost
model does not remove that requirement.

This example tests a narrower alternative: **let each workload define its
candidates and cost evaluator, and let the common ranker operate on their results**.
It demonstrates reuse without a shared workload enumeration. It does not attempt
to improve the attention equations or make selection faster.

At **37:52** in the October 2 developer meeting, Ryan described `config_t` as
“really just a GEMM config.” At **39:41**, he clarified that the attention
implementation itself was fine; expressing its configuration through that
interface was the issue. Keeping the existing interface also avoided breaking
hipBLASLt. At **44:15**, he described a future in which the library that owns an
algorithm also owns its heuristic. Those statements define the design problem:
allow that ownership to grow without making every new workload a change to the
shared selection code.

## 1. Keep ranking shared; let workload descriptions differ {#attention-boundary}

Follow an attention request down each column. On the left, it enters records
defined by Origami, passes through a central model choice, and reaches a ranking
policy that reads matrix-tile fields. On the right, the attention owner retains
its own records and supplies the evaluator and policy. The shared code still
collects results and invokes the ordering operation.

<figure>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="attention-flow-title attention-flow-desc">
<title id="attention-flow-title">Current and proposed attention selection boundaries</title>
<desc id="attention-flow-desc">Today, attention passes through shared GEMM-shaped records, central model dispatch, and a tile-specific ranking policy. The pilot keeps attention types and evaluation with their owner and supplies a policy to a generic typed ranker.</desc>
<defs><marker id="attention-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466"/></marker></defs>
<rect width="1040" height="950" fill="white"/>
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<text x="20" y="42" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="27" font-weight="bold"><tspan x="20" dy="0">One ranking operation; different workload vocabularies</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — isolated pilot</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Caller: attention settings</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">problem_t + config_t</tspan><tspan x="260" dy="28.75">GEMM-shaped vocabulary</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Central model_t dispatch</tspan><tspan x="260" dy="28.75">capacity checks + evaluation</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Shared ranking policy</tspan><tspan x="260" dy="28.75">reads mt + GEMM intensity</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">prediction_result_t</tspan><tspan x="260" dy="28.75">contains config_t</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Caller: attention settings</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Owner-defined request</tspan><tspan x="780" dy="28.75">AttentionProblem / Config</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Bound evaluator</tspan><tspan x="780" dy="28.75">Config → optional cost</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Generic rank_candidates</tspan><tspan x="780" dy="28.75">caller-chosen ordering</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Ranking&lt;AttentionConfig&gt;</tspan><tspan x="780" dy="28.75">accepted + rejected</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">Adding a workload reaches shared code.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">Add owner types without a central model enum.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2"/>
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show request/result flow, not compile-time dependencies.</tspan></text>
</svg>
<figcaption>The important change is who defines the candidate and interprets its
fields—not the number of stages. Gray identifies caller/workload-owner code;
teal identifies Origami library code, existing or proposed.</figcaption>
</figure>

The model equations are deliberately outside this diagram. Changing which code
owns an interface does not establish that the model behind it predicts accurately.

## 2. Here is the code today {#attention-current-code}

**Observed source, not pseudocode.** The following excerpts are extracted during
rendering from commit `413bdefb94ab43c65c944a345c7fdae123f53827`. Local edits to the
current implementation cannot silently change these historical examples.

Start with the helper's signature, then its two branches. Choosing attention
changes the checks and the function called; it does not change the argument types:

`src/origami/origami.cpp:632–656` — complete helper:

```cpp
double compute_ranked_latency(const problem_t& problem,
                              const hardware_t& hardware,
                              const config_t& config,
                              model_t model,
                              bool non_temporal_a_available = true,
                              bool non_temporal_b_available = true) {
  if (model == model_t::attention) {
    if (!attention::check_rf_capacity(hardware, config.mt, problem.a_dtype)) {
      log_config_rejection(config, "Register File (RF) capacity exceeded");
      return kRejectedLatency;
    }
    if (!attention::check_lds_capacity(hardware, config.mt, problem.a_dtype)) {
      log_config_rejection(config, "LDS capacity exceeded");
      return kRejectedLatency;
    }
    return attention::compute_total_latency(problem, hardware, config);
  }

  if (!gemm::check_lds_capacity(hardware, config.mt, problem.a_dtype, problem.b_dtype)) {
    log_config_rejection(config, "LDS capacity exceeded");
    return kRejectedLatency;
  }
  return gemm::compute_total_latency(
      problem, hardware, config, non_temporal_a_available, non_temporal_b_available);
}
```

Both branches accept the same `problem_t` and `config_t`. That lets the existing
caller use one interface, but also makes the shared types the limit of what it can
express directly. A new evaluator with its own request and configuration types
cannot participate through this function without a conversion or interface change.
`model_t` is a central enumeration in `include/origami/types.hpp:223`. The current
request has `q_heads` (`types.hpp:700`) but no independently named `kv_heads` or
`head_dimension` fields. An attention-specific type could name those quantities
separately; adding an enum value alone cannot do that.

That is only half the dependency. After evaluation, `rank_configs` itself defines
this tie-breaking calculation; it is not inside the GEMM branch:

`src/origami/origami.cpp:711–721` — lambda inside `rank_configs`:

```cpp
  auto compute_arithmetic_intensity = [](const config_t& config) -> double {
    const auto MT_M = config.mt.m;
    const auto MT_N = config.mt.n;
    const auto MT_K = config.mt.k;

    const double flops          = static_cast<double>(2ull * MT_M * MT_N * MT_K);
    const double memory_traffic = static_cast<double>(MT_M * MT_K + MT_N * MT_K + MT_M * MT_N);

    if (memory_traffic == 0.0) return 0.0;
    return flops / memory_traffic;
  };
```

The formula estimates GEMM arithmetic intensity: arithmetic work divided by an
estimate of memory traffic. The subsequent near-best sorting uses it, followed
by tile/occupancy preferences (`origami.cpp:760–835`). Thus, **changing only the
dispatch function does not make selection workload-independent**. The public
result also contains `config_t`, so input and output both retain that vocabulary.

Suppose we add a reduction evaluator next. Even if we add a dispatch branch,
the surrounding path still expects `config_t` and computes preferences from its
matrix-tile fields. We have added a model, but we have not separated the shared
ranking task from one workload's representation and selection preferences.

| Requested extension | Shared code or convention that must accommodate it |
| --- | --- |
| Independently meaningful attention parameters | Shared request/configuration representation or an encoding convention |
| A new workload evaluator | The central model choice, dispatch, and workload-specific acceptance checks |
| Workload-specific near-best preferences | The shared ranker's geometry-dependent policy |
| Preserve the original candidate type in the result | The result representation, which currently contains `config_t` |

This is the sense in which the design has trouble scaling to independently owned
workloads: an owner cannot always confine an extension to its own model and types.
The source identifies where coordination is needed; it does not measure the time
that coordination costs or show a runtime slowdown.

## 3. Alternative: share an operation, not a record {#attention-alternative}

**Proposed, compiled C++17 example.** Keep the operation common—evaluate these
candidates, separate rejected results, then order the accepted results—but stop
requiring the ranker to understand what a candidate means.

The first change is at the input. The attention owner defines the fields its
evaluator understands instead of placing them in a shared GEMM-oriented record.
These small example types omit data types, masking, layout, device details, and
kernel scheduling parameters; they illustrate ownership, not a complete attention API.

```cpp
struct AttentionProblem {
    std::size_t query_length;
    std::size_t kv_length;
    std::size_t query_heads;
    std::size_t kv_heads;
    std::size_t head_dimension;
};

struct AttentionConfig {
    std::size_t query_tile;
    std::size_t kv_tile;
};
```

The second change is at the output. `Scored<Config>` keeps the original
configuration type, so the caller gets its own candidate back rather than a
`config_t` it must decode. The common information is small: the candidate's cost
and input position, or a reason that no usable cost was returned.

```cpp
struct RelativeCost {
    double value;
};

template<class Config>
struct Scored {
    Config config;
    RelativeCost cost;
    std::size_t input_index;
};

enum class Rejection { unsupported, invalid_score };

struct Rejected {
    std::size_t input_index;
    Rejection reason;
};

template<class Config>
struct Ranking {
    std::vector<Scored<Config>> accepted;
    std::vector<Rejected> rejected;
};
```

`RelativeCost` means a finite, nonnegative score for which lower is better.
All scores in a call must use one coherent scale. This name does not convert
cycles to microseconds or make different models comparable. Input positions
identify candidates only within that call.

The third change removes workload decisions from the loop. `Evaluate` supplies
the meaning of a candidate; `Order` supplies the selection preference. The loop
itself never reads a matrix dimension or attention field:

```cpp
template<class Config, class Evaluate, class Order>
Ranking<Config> rank_candidates(const std::vector<Config>& configs,
                                Evaluate evaluate, Order order) {
    static_assert(std::is_same_v<std::invoke_result_t<Evaluate&, const Config&>,
                                 std::optional<RelativeCost>>);
    Ranking<Config> result;
    result.accepted.reserve(configs.size());
    result.rejected.reserve(configs.size());
    for (std::size_t index = 0; index < configs.size(); ++index) {
        const auto cost = std::invoke(evaluate, configs[index]);
        if (!cost) {
            result.rejected.push_back({index, Rejection::unsupported});
        } else if (!std::isfinite(cost->value) || cost->value < 0.0) {
            result.rejected.push_back({index, Rejection::invalid_score});
        } else {
            result.accepted.push_back({configs[index], *cost, index});
        }
    }
    std::invoke(order, result.accepted);
    return result;
}
```

There is no missing global model switch here. The caller provides an evaluator
that already holds the relevant problem, hardware description, and calibration.
It can also hold context derived from the **whole candidate set**. Today's GEMM
path needs such context: it scans all candidates for cache hints before prediction
(`origami.cpp:676–685`). A real adapter must carry that information into its
evaluator rather than silently change the model's behavior.

The example copies configuration values and invokes each evaluator once per
candidate per call. It does not mutate the input vector. It is not optimized for
large configurations; owning handles or indices could be evaluated later if
copying is expensive. Evaluator and policy exceptions propagate to the caller.

## 4. Change the policy, not the model {#attention-policy}

Moving evaluation out of the ranker is not enough; the old ranker also owns
GEMM-specific preferences. The proposed `Order` argument addresses that second
dependency. One caller can ask for the lowest score, while another can apply a
defined preference among nearly equal scores. Neither needs to change the evaluator.

The lowest-cost policy delegates to the standard library. Invalid/non-finite
scores have already been separated, and exact equal scores retain their input order:

```cpp
struct LowestCost {
    template<class Config>
    void operator()(std::vector<Scored<Config>>& rows) const {
        std::stable_sort(rows.begin(), rows.end(), [](const auto& left, const auto& right) {
            return left.cost.value < right.cost.value;
        });
    }
};
```

A second, **illustrative attention-owner policy** first sorts by cost, then
prefers a larger query tile among candidates strictly less than 1% above the
global best. If the best cost is zero, only zero-cost candidates enter the group.
This is not a claim that larger query tiles are better on a GPU.

```cpp
struct NearBestLargerQueryTile {
    void operator()(std::vector<design_pilot::Scored<AttentionConfig>>& rows) const {
        design_pilot::LowestCost{}(rows);
        if (rows.empty()) return;
        const double best = rows.front().cost.value;
        const auto end = std::find_if(rows.begin(), rows.end(), [best](const auto& row) {
            return best == 0.0 ? row.cost.value != 0.0
                               : (row.cost.value - best) / best >= 0.01;
        });
        std::stable_sort(rows.begin(), end, [](const auto& left, const auto& right) {
            return left.config.query_tile > right.config.query_tile;
        });
    }
};
```

The code makes two separate decisions: first which candidates are close enough
to consider, then which of those candidates to prefer. The first decision is
anchored to the global best; the second uses an exact comparison of query-tile
sizes. Pairwise “within 1%” is never used as an equality rule inside `std::sort`.
No multidimensional sorting library is needed for this policy.

This follows Iglberger's **Strategy intent**: vary *how* evaluation or ordering
is done while keeping the operation defined. Callable values are the mechanism;
inheritance, virtual dispatch, and a Command abstraction are not prerequisites.
An owner can introduce new configuration and callable types without extending
a central enum: those are the open sets in this source-level design. Cost and
rejection results still have shared definitions that all participants must honor.
Independent binary plugins would require additional compatibility rules.

## 5. A concrete result—and exactly what it proves {#attention-result}

To check that the responsibilities really are separate, keep the problem,
candidates, and costs fixed and change only the policy. The executable uses a
**fixture evaluator**: a small lookup table of invented costs for testing, not
measurements or an attention formula. It supplies costs for three configurations
and reports the fourth as unsupported.

```cpp
    const AttentionProblem problem{2048, 2048, 32, 8, 128};
    const std::vector<AttentionConfig> candidates{{64, 64}, {128, 64}, {256, 64}, {32, 32}};
    const FixtureAttentionEvaluator evaluate{
        problem, {{{64, 64}, {100.0}}, {{128, 64}, {100.5}}, {{256, 64}, {103.0}}}};

    const auto cheapest = rank_candidates(candidates, evaluate, LowestCost{});
    const auto near_best = rank_candidates(candidates, evaluate, NearBestLargerQueryTile{});
```

| Query tile / key-value tile | Fixture relative cost | Lowest-cost position | Near-best position |
| --- | --- | --- | --- |
| 64 / 64 | 100.0 | 1 | 2 |
| 128 / 64 | 100.5 | 2 | 1 |
| 256 / 64 | 103.0 | 3 | 3 |
| 32 / 32 | Unsupported by fixture | Rejected | Rejected |

```text
lowest cost: 64@100 128@100.5 256@103 | rejected=1
near-best larger query tile: 128@100.5 64@100 256@103 | rejected=1
```

The policies answer different questions. “Which has the lowest cost?” selects
64. “Which has the largest query tile within the allowed cost increase?” selects
128. Both retain the same costs. The 256 tile stays outside the near-best group
despite being larger, which shows that the preference does not override its limit.

The extension test addresses the original design problem more directly. It adds
a `ReductionConfig` with no matrix or attention fields, supplies a separate
evaluator, and ranks it without editing `ranking.hpp`. The attention evaluator
cannot accidentally accept that configuration: it is not a valid C++ invocation.

**What the example establishes:** the shared ranker no longer needs a new branch
or field interpretation to accept that new workload. Its owner supplies the
configuration and evaluator, and can supply a policy if lowest cost is not the
desired rule. Candidate types survive from input to output, while shared ordering
and rejection behavior can be tested without a GPU. That is the demonstrated
payoff—not a predicted speedup.

**What it does not unlock yet:** a production attention model using the new
fields, an unchanged hipBLASLt adapter, graph-fusion cost composition, stable
binary plugins, or lower build/runtime cost. Templates instantiate the generic
loop for each type combination and may increase code size. No expression-template
layer is justified by this example: it moves ownership boundaries, not arithmetic
evaluation or binding time.

## 6. Migration boundary: do not silently replace today's policy {#attention-migration}

The experiment answers whether ranking can be shared across different candidate
types. It does not answer whether an existing caller can switch without observing
a behavior change. In particular, the pilot is **not a drop-in replacement** for
`rank_configs`:

| Behavior | Current public path | Pilot |
| --- | --- | --- |
| Empty input | Throws | Returns empty accepted/rejected lists |
| Every candidate rejected | Ranks the rejected list as a legacy fallback | Returns no accepted candidates; caller decides what to do |
| Selection preferences | Existing near-best intensity/tile/occupancy sequence | Explicit supplied policy; examples are alternatives, not parity implementations |
| Workload capability | Current model checks and equations | Fixture checks and table lookup only |

Keep the current entry point and its tests unchanged during a first integration.
Add a typed experimental path alongside it. A later compatibility adapter would
need to preserve the legacy error/fallback rules, configuration identity, candidate
context, and the complete ordering sequence—not only the initial latency sort.

Before moving a production caller, require:

1. **Behavior parity:** identical full ordering and rejection/fallback behavior
   on the existing GEMM baselines, including empty and all-rejected cases.
2. **Real attention support:** owner-approved field meanings, capability checks,
   equations, and representative inputs. New field names alone are insufficient.
3. **Cost of abstraction:** measured selection time, allocations, object size,
   and build time against the current path. No benefit is assumed.

The unchanged legacy path can remain while the attention path is evaluated or
discarded. No production header, binding, or model was changed for this document.

## 7. Inspect and reproduce this pilot {#attention-reproduce}

Files live under `shared/origami/docs/archive/research-2026-10-03/walkthrough-attention/`:

- `ranking.hpp`: reusable ranking operation and lowest-cost policy.
- `attention_fixture.hpp`: owner-defined types, invented-cost evaluator, and alternative policy.
- `example.cpp`: the four-candidate example printed above.
- `test.cpp`: extension, policy, ordering, rejection, ownership, and boundary checks.
- `boundary.excalidraw`: editable diagram; `boundary.svg`: inline HTML rendition.

From the repository root, using a C++17 compiler, without ROCm or a GPU:

```sh
pilot=shared/origami/docs/archive/research-2026-10-03/walkthrough-attention
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -O2 "$pilot/example.cpp" -o /tmp/origami-attention-example
/tmp/origami-attention-example
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -O2 "$pilot/test.cpp" -o /tmp/origami-attention-test
/tmp/origami-attention-test
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py
```

The renderer inserts the actual sample source into this explanation. It never
executes the C++ program during a documentation rebuild. The fixture's printed
output is checked separately against the document.

## 8. The minimum standard for the next example {#attention-review-format}

This walkthrough establishes the minimum presentation standard for subsequent
examples: **developer need → current flow → exact code → concrete limitation →
alternative code → demonstrated capability → limits and migration evidence**.
The prose must connect those steps, not leave readers to infer the argument from
a diagram or a listing. The reusable requirements are recorded in
[the visual/code walkthrough standard](archive/visual-code-walkthrough-standard.md).

For this example, the argument is specific: today's selection path shares both
the ranking task and GEMM-shaped assumptions; the alternative shares the task
while letting owners define candidates, evaluation, and preference. The tests
demonstrate that separation. A real attention adapter and compatibility evidence
are still needed before adopting it.

Accepting this explanation format does not select this architecture. The research
remains divergent, and the same standard applies to competing designs.

Continue with [prediction outcomes](design-walkthrough-outcomes-2026-10-03.html):
an optional cost makes the evaluator replaceable, but does not yet explain why
a candidate has no estimate or distinguish that from a selection preference.
