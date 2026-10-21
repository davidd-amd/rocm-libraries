**Worked design example · proposed alternative, not a production patch.**
A caller may evaluate many problems using the same hardware facts and kernel
configuration. A model developer may also want to see the expression that produced
a cost. These are related but different needs: reuse known work, and interpret
one formula in more than one way.

The meeting's **39:41** discussion separates when hardware, configuration, and
problem information become known. At **45:38**, Ryan describes cost equations
using multiplication, modulo, addition, and maxima. This example tests a small
part of that design space: prepare a few fixed values and evaluate one existing
phase formula numerically or with an expression trace.

It does not build a new model-authoring language, prove a faster binary, or
convert all of Origami to templates. It deliberately starts below that level.

## 1. Separate when values are known from how formulas are represented {#staging-boundary}

There are two independent choices. A prepared value can hold reusable inputs
without using templates at all. Separately, a formula can delegate its arithmetic
operations to a numeric or explanatory evaluator. The diagram shows both; neither
requires generating machine code at runtime.

<figure>
@@DIAGRAM@@
<figcaption>Current code already caches intermediate values inside a prediction
context. The proposal tests reuse across calls and a second interpretation of one
phase formula. It does not assume that every intermediate is independent of shape.</figcaption>
</figure>

## 2. What is already explicit in the current code {#staging-current}

These excerpts come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
The compute cost for a matrix tile multiplies the number of matrix instructions
by the latency supplied by the hardware description:

@@CURRENT_COMPUTE@@

Once configuration, instruction data type, and the relevant hardware facts are
fixed, this particular term can be prepared. That does not make the entire
prediction independent of problem shape. Today's `context_t` already computes
grid dimensions, launch parameters, traffic, and other intermediates once per
evaluation (`gemm.cpp:51–113`). We are not proposing to fix an absence of local
caching.

The second excerpt combines memory and compute costs for the steady-state
portion of the main loop. The prefetch setting `pgr` determines whether the
terms add or overlap; the latter is modeled with a maximum:

@@CURRENT_PHASE@@

This is a real, bounded place to try another representation. The surrounding
function also models prologue, drain, terminal, tail, and other effects. Replacing
the whole model with this short expression would discard those costs.

Two limitations are visible here. The reusable numeric calculation is embedded
in per-call evaluation, and the formula directly produces a `double`. A separate
explanation function could describe it, but would duplicate the formula unless
both evaluations shared a source.

## 3. Prepare only what the caller actually knows {#staging-prepare}

The proposed preparation step accepts already resolved instruction cost/count,
overlap mode, and conversion cost. These are example inputs, not a replacement
for Origami's hardware lookup or launch planning:

@@PREPARED_INPUTS@@

`PreparedPhase` is a value the caller owns. Preparation computes the fixed
compute term once; repeated evaluations can reuse that value. The example's
public structs illustrate the split, not a sealed production validation API.

Memory cost, iteration count, tile penalty, and efficiency scale remain dynamic.
Keeping those arguments explicit prevents a hardware-only preparation step from
silently freezing a shape-dependent term. A real adapter must establish the
dependencies before deciding what can move into preparation.

| Input or decision | When this example treats it as known | What can invalidate reuse |
| --- | --- | --- |
| Instruction count and latency | Preparation | Configuration, data type, hardware facts or calibration change |
| Overlap choice and conversion cost | Preparation | Model/backend schedule or coefficient changes |
| Memory cost, main iterations, penalty and scale | Evaluation | Problem shape and launch/model context |
| Numeric versus explanatory evaluator type | C++ compilation of its call site | A newly supported evaluator implementation |

This is not a complete cache design. A retained value needs an ownership/lifetime
policy; any shared cache also needs keys covering all relevant model and request
context. The earlier [plan discussion](design-walkthrough-plans-2026-10-03.html)
explains why recording a tile alone is insufficient.

## 4. Write the phase formula once {#staging-formula}

The formula delegates constant construction, addition, multiplication, and maximum
to an `Algebra` object. Here “algebra” means that small set of operations, not
an assumption that floating-point rewrites obey all real-number identities:

@@PHASE_FORMULA@@

The numeric interpretation is ordinary scalar arithmetic:

@@NUMERIC_ALGEBRA@@

The explanation interpretation performs the same operations while recording a
string expression. Its concrete value makes parity with numeric evaluation
testable:

@@EXPLANATION_ALGEBRA@@

The important reuse is the formula, not just a common function name. Adding the
explanation evaluator does not require copying the phase-composition code.
This follows Iglberger's emphasis on the intended separation: the operation's
interpretation can vary without requiring a public virtual hierarchy.

This explanation records the concrete branch chosen by `fixed.overlap`.
It is not a symbolic graph of every possible path. A graph-building or interval
evaluator would need explicit treatment of uncertain branches, valid domains,
rounding, and operations such as integer ceil/modulo. Derivatives of `max` at
ties are another separate obligation.

## 5. A bounded experiment, not a full-model proof {#staging-result}

With invented inputs, compute costs 80 cycles per iteration, memory costs 100,
and four main iterations are evaluated. Overlap gives 400 phase cycles; adding
the two streams gives 720. Keeping the prepared compute term but changing memory
to 60 gives 320 under the overlapping model.

```text
overlap=400 serial=720 changed_memory=320
trace=((max((100*4),((80*4)*1))*1)+((0*4)*1))
parity_cases=432; numeric and explanation follow the same phase formula
```

The test checks 432 combinations of memory cost, compute cost, iteration count,
penalty, scale, overlap mode, and conversion cost. Both interpretations agree
exactly with a direct reference expression on that bounded grid, including zero
iterations. It also tests rejection of a negative dynamic input.

The reference follows the arithmetic order of the extracted steady-state formula,
using supplied terms. It does not invoke the full Origami model, validate those
terms against hardware, or prove equivalence over every floating-point input.
The trace is a debugging expression, not a serialization format or a sensitivity
analysis. Extremely large valid inputs can still overflow intermediate arithmetic;
a production result boundary must detect non-finite results.

What is established is modest and useful: one prepared input can serve changing
dynamic requests, and one phase formula serves numeric and explanatory evaluation.

## 6. Where expression templates and specialization fit {#staging-templates}

The follow-on [input-binding walkthrough](design-walkthrough-binding-2026-10-03.html)
compares all eight compile/runtime combinations for three reduced input groups,
including runtime-prepared and cached-result baselines. It measures a small host
phase and traces why real dependencies cannot be inferred from record names.

This example does **not** need expression templates. It evaluates a small scalar
formula immediately, rather than retaining an expression's structure in nested
C++ types for later execution. It avoids copying that formula by supplying
operations, not by inventing a full language.

| Requirement | Candidate mechanism | What it does not imply |
| --- | --- | --- |
| Reuse known values across calls | Prepared value or callable with captured state | No new machine code or proven speedup |
| Numeric evaluation and a concrete trace | The small operation interface shown here | No arbitrary symbolic control flow |
| Fixed formula structure with useful compile-time rewrites or fused evaluation | Evaluate expression templates experimentally | No automatic win over ordinary optimized C++ |
| Formula structure supplied at runtime | An explicit graph/tape and interpreter or code generator | Ordinary templates cannot instantiate from runtime values |
| Avoid repeated runtime dispatch for known combinations | Instantiate concrete combinations at a factory/call site; consider type erasure outside | No guaranteed inlining through an erased call; possible code-size growth |

In this program, C++ instantiates `evaluate<Numeric>` and `evaluate<Explain>`
when compiling. `prepare` merely computes runtime data. Deferring preparation
until a graph compiler knows the problem does not instantiate new C++ types in
an already compiled host library. Creating new machine code then requires a
compiler or JIT, not an expression-template feature.

Preparation, specialization, and a model language can therefore be evaluated
separately. Measure preparation cost, number of reuses, selection latency,
compilation time, and object size before claiming a better CPU binary. Improving
a generated GPU kernel requires the kernel compiler to participate.

## 7. Migration and next evidence {#staging-migration}

Keep the current concrete formula as the reference while experimenting with one
phase. Preserve arithmetic order and the source of every term; exercise both
overlap choices and boundary cases. Extend testing beyond the bounded grid to
representative model-generated terms before attempting integration.

Only after parity and useful diagnostics are demonstrated should a second phase
be considered. A whole-model port must also preserve shape-dependent ceil/modulo
counts, launch choices, tail behavior, validity checks, and candidate-set context.
An explanation interpreter must not silently become a different cost model.

The new capability is reuse of values and formula structure with explicit limits.
The evidence does not choose between a larger algebra interface, generated code,
a runtime expression tape, or leaving most of the existing model concrete.

## 8. Reproduce the example {#staging-reproduce}

The complete C++17 program and reference checks are in
`archive/research-2026-10-03/walkthrough-staging/example.cpp`, with editable Excalidraw
and inline SVG diagrams in the same directory. From the repository root:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

[Return to the design reading guide](design-walkthroughs-2026-10-03.html).
