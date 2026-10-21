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
@@DIAGRAM@@
<figcaption>Different reasons currently converge on one numeric sentinel. The
proposal retains model evidence separately from selection preference. Obtaining
extra diagnostic evidence can require work that ordinary selection skips.</figcaption>
</figure>

## 2. Where today's result loses the distinction {#outcomes-current}

The excerpts below come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
Resource-capacity checks return `kRejectedLatency`, defined at
`origami.cpp:624` as the maximum representable `double`:

@@CURRENT_CAPACITY@@

Compare that with these branches inside GEMM evaluation. A matched rejection
heuristic and a caller-forced tile preference also return the maximum `double`:

@@CURRENT_POLICY@@

The shared helper can log a reason, but that reason is not part of the numeric
result consumed by ranking. The second excerpt also shows why “rejected” cannot
uniformly mean “physically impossible to execute.” Preferring a particular tile
and failing a capacity model are different judgments.

The caller partitions results using the sentinel and applies its legacy
all-rejected fallback:

@@CURRENT_FALLBACK@@

That fallback preserves a selection path for existing callers. However, after
different reasons become the same number, a diagnostic tool cannot reconstruct
them from the returned cost. Wrapping that `double` in a new type would not
recover information already lost.

## 3. Return evidence; record selection policy separately {#outcomes-alternative}

The alternative refines the attention example's `optional<RelativeCost>`.
It returns either an estimate or a named reason that this model cannot estimate
the candidate. A separate field says whether the selection policy permits it:

@@RESULT_PROTOCOL@@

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

@@ESTIMATE_FACTORY@@

It is for a new evaluator that reports failures explicitly. It cannot blindly
reinterpret old returns: a maximum-`double` sentinel is finite, and its cause
has already been lost. A legacy adapter must recognize that sentinel and report
an explicitly unknown legacy reason unless the original branch is instrumented.

## 4. Select without rewriting the evidence {#outcomes-policy}

The selection function considers only available estimates that policy allows.
Changing the policy cannot create a missing estimate, and excluding a candidate
does not overwrite a cost already obtained:

@@SELECT_FUNCTION@@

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
