---
title: "Prediction outcomes: preserve evidence before applying policy"
date: "2026-10-03"
lang: en
---

**Worked design example · proposed alternative, not a production patch.**
The [attention walkthrough](design-walkthrough-attention-2026-10-03.html) lets a
workload supply its own evaluator. Its optional cost answers whether a usable
number was returned, but not why one was missing. A developer comparing
candidates needs that distinction: did a capacity check fail, does the model not
support the case, or did a selection preference exclude an interesting candidate?

At **9:04** in the October 2 meeting, Ryan separated cost from cycles. At
**14:46**, he discussed confidence and the cost of more detailed modeling.
Those uses need more evidence than a selected candidate alone. This example
preserves the model's outcome separately from the caller's selection decision.
It does not establish uncertainty estimates or replace capacity modeling.

## 1. A missing estimate is not a slow estimate {#outcomes-boundary}

Suppose candidate 20 has a useful estimate but a caller's preference excludes it.
A diagnostic tool still wants to inspect that estimate. Conversely, a capacity
failure must not acquire a numerical cost because a caller relaxes a preference.
The following separation makes both cases representable.

<figure>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="outcomes-flow-title outcomes-flow-desc">
<title id="outcomes-flow-title">Separate an unavailable estimate from a selection decision</title>
<desc id="outcomes-flow-desc">Current rejection causes share a maximum double sentinel. The proposal retains costs or failure reasons and records policy exclusion separately.</desc>
<defs><marker id="outcomes-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466"/></marker></defs>
<rect width="1040" height="950" fill="white"/>
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<text x="20" y="40" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="25" font-weight="bold"><tspan x="20" dy="0">Separate an unavailable estimate from a selection decision</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — worked example</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Caller: compare candidates</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Capacity / model / policy</tspan><tspan x="260" dy="28.75">checks inside evaluation</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">double latency</tspan><tspan x="260" dy="28.75">or maximum-value sentinel</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Ranker tests the sentinel</tspan><tspan x="260" dy="28.75">all-rejected fallback</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Candidate ordering</tspan><tspan x="260" dy="28.75">reason not in the score</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Caller: compare candidates</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Evaluator reports</tspan><tspan x="780" dy="28.75">cost or CannotEstimate</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Structured result</tspan><tspan x="780" dy="28.75">reason retained</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Caller policy decides</tspan><tspan x="780" dy="28.75">allow or exclude</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Selection + evidence</tspan><tspan x="780" dy="28.75">no fabricated cost</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">Different causes converge on one number.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">Keep model evidence separate from preference.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2"/>
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show evaluation flow, not compile-time dependencies.</tspan></text>
</svg>
<figcaption>Different reasons currently converge on one numeric sentinel. The
proposal retains model evidence separately from selection preference. Obtaining
extra diagnostic evidence can require work that ordinary selection skips.</figcaption>
</figure>

## 2. Where today's result loses the distinction {#outcomes-current}

The excerpts below come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
Resource-capacity checks return `kRejectedLatency`, defined at
`origami.cpp:624` as the maximum representable `double`:

`src/origami/origami.cpp:632–656` — exact excerpt:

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

Compare that with these branches inside GEMM evaluation. A matched rejection
heuristic and a caller-forced tile preference also return the maximum `double`:

`src/origami/gemm.cpp:2604–2617` — exact excerpt:

```cpp
  // Heuristic-driven kernel rejection (e.g. subtile kernels with small K).
  // When a matching heuristic marks the config as rejected, report the maximum
  // latency so rank_configs() drops the kernel from selection entirely.
  if (get_heuristic_params(problem, hardware, config).reject) {
    return std::numeric_limits<double>::max();
  }

  // ANALYTICAL_GEMM_PICK: force a specific MT size for solution selection.
  {
    const auto& pick = runtime_options::get().gemm_pick;
    if (pick.m > 0 && (config.mt.m != pick.m || config.mt.n != pick.n || config.mt.k != pick.k)) {
      return std::numeric_limits<double>::max();
    }
  }
```

The shared helper can log a reason, but that reason is not part of the numeric
result consumed by ranking. The second excerpt also shows why “rejected” cannot
uniformly mean “physically impossible to execute.” Preferring a particular tile
and failing a capacity model are different judgments.

The caller partitions results using the sentinel and applies its legacy
all-rejected fallback:

`src/origami/origami.cpp:683–700` — exact excerpt:

```cpp
  for (auto& config : configs) {
    const double latency = compute_ranked_latency(
        problem, hardware, config, model, non_temporal_a_available, non_temporal_b_available);

    if (latency != kRejectedLatency) {
      valid_configs.push_back({latency, std::cref(config)});
    } else {
      invalid_configs.push_back({latency, std::cref(config)});
    }
  }

  // Fallback: when the analytical model rejected every candidate, rank the
  // invalid configs so the caller still gets a usable kernel rather than failing.
  if (valid_configs.empty()) { valid_configs = std::move(invalid_configs); }

  std::stable_sort(valid_configs.begin(), valid_configs.end(), [](const auto& a, const auto& b) {
    return a.latency < b.latency;
  });
```

That fallback preserves a selection path for existing callers. However, after
different reasons become the same number, a diagnostic tool cannot reconstruct
them from the returned cost. Wrapping that `double` in a new type would not
recover information already lost.

## 3. Return evidence; record selection policy separately {#outcomes-alternative}

The alternative refines the attention example's `optional<RelativeCost>`.
It returns either an estimate or a named reason that this model cannot estimate
the candidate. A separate field says whether the selection policy permits it:

```cpp
struct Cycles {
    double value;
};

struct Estimate {
    Cycles cost;
};

enum class CannotEstimate { capacity, unsupported, invalid_number };
using Evaluation = std::variant<Estimate, CannotEstimate>;

enum class SelectionRule { allow, exclude_by_policy };

struct CandidateReport {
    std::size_t id;
    Evaluation evaluation;
    SelectionRule selection;
};
```

`CannotEstimate::capacity` means this model's capacity check failed; it is not a
universal proof about every possible kernel implementation. `unsupported` is
not a claim that a candidate is slow. Outcome kinds form a closed set with shared
meanings, while evaluator implementations can remain open.

`Cycles` makes the intended unit explicit. This matters because current
estimation uses cycles while the Formocast wrapper returns `perf.microSeconds`
(`gemm.cpp:2785`). This example does not convert units. A production interface
needs a declared cost kind and model context; types alone cannot make
independently calibrated models comparable.

This factory validates numeric input when creating an estimate:

```cpp
Evaluation estimate_cycles(double value) {
    if (!std::isfinite(value) || value < 0.0) {
        return CannotEstimate::invalid_number;
    }
    return Estimate{Cycles{value}};
}
```

It is for a new evaluator that reports failures explicitly. It cannot blindly
reinterpret old returns: a maximum-`double` sentinel is finite, and its cause
has already been lost. A legacy adapter must recognize that sentinel and report
an explicitly unknown legacy reason unless the original branch is instrumented.

## 4. Select without rewriting the evidence {#outcomes-policy}

The selection function considers only available estimates that policy allows.
Changing the policy cannot create a missing estimate, and excluding a candidate
does not overwrite a cost already obtained:

```cpp
std::optional<std::size_t> choose_lowest(const std::vector<CandidateReport>& reports) {
    const CandidateReport* best = nullptr;
    for (const auto& report : reports) {
        const auto* estimate = std::get_if<Estimate>(&report.evaluation);
        if (!estimate || report.selection != SelectionRule::allow) continue;
        if (!best || estimate->cost.value < std::get<Estimate>(best->evaluation).cost.value) {
            best = &report;
        }
    }
    return best ? std::optional<std::size_t>{best->id} : std::nullopt;
}
```

This is a lowest-cost example, not Origami's full near-best ordering sequence.
Numeric input in the example passes through `estimate_cycles`; a production
interface would also prevent or validate direct construction of malformed
estimates. Candidate IDs must be unambiguous within the request.

In Iglberger's terms, a replaceable policy varies how selection is performed;
the evaluator supplies evidence rather than that preference. The
`std::variant` represents closed outcome alternatives, not a requirement that
all model implementations belong to a central enumeration.

## 5. Change a preference and keep the explanation {#outcomes-result}

The executable supplies four **invented diagnostic results**, not measurements:

| Candidate | Model result | Initial selection rule |
| --- | --- | --- |
| 10 | 100 cycles | Allow |
| 20 | 90 cycles | Exclude by policy |
| 30 | Capacity check failed | Allow, but no estimate |
| 40 | Unsupported by the model | Allow, but no estimate |

With the preference enabled, candidate 10 wins and 20's cost remains inspectable.
Relaxing the preference selects 20 without rerunning the model. Candidates 30
and 40 remain unavailable and retain different explanations.

```text
policy enabled: selected=10 excluded_cost=90
policy disabled: selected=20
all unavailable: no selection; capacity and unsupported remain distinct
```

Assertions also cover empty input, equal zero costs, and invalid numeric values.
The demonstrated capability is an explainable change of selection rule over
preserved results. It does not prove every legacy policy can move after evaluation
without affecting behavior or overhead. Some current policies avoid expensive
work; diagnostic requests may need to pay for evidence normal selection skips.

## 6. Migration and choices still open {#outcomes-migration}

Keep the existing numeric API and all-rejected fallback for existing consumers
while adding diagnostic results alongside it. Instrument rejection branches
before claiming their reasons are recoverable. Determine whether each branch
means capacity failure, unsupported modeling, invalid input, or preference;
do not infer its meaning solely from the shared sentinel.

The new example returns no selection when no permitted estimate exists. It must
not replace the legacy fallback without a compatibility adapter and tests.
Whether the caller may still launch a candidate is a backend capability question,
not answered by the absence of a model estimate.

A larger result may need model/profile identity, validity domains, uncertainty,
or component costs. Add each with defined semantics. A calibrated confidence
interval is not a deterministic bound on true cost.

The payoff is specific: a model can say what happened without forcing that
statement to double as selection policy. The next walkthrough asks
[which plan was actually evaluated](design-walkthrough-plans-2026-10-03.html).

## 7. Reproduce the example {#outcomes-reproduce}

The complete C++17 program and assertions are in
`archive/research-2026-10-03/walkthrough-outcomes/example.cpp`. Displayed fragments are
extracted from that source. The same directory contains editable Excalidraw and
inline SVG diagrams. From the repository root:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

[Return to the design reading guide](design-walkthroughs-2026-10-03.html).
