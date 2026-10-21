# Minimum standard for visual/code design walkthroughs

The attention walkthrough establishes the minimum bar for explaining a proposed
Origami code change. The user accepted its combination of visuals, current code,
alternative code, and evidence, while asking for stronger prose throughout.
Use that structure for subsequent walkthroughs; continue improving the writing.
Acceptance of the format is not approval of the architecture it illustrates.

This standard applies when developing an idea into a code-level design
walkthrough. It does not require turning every speculative research card into an
implementation, or presenting one chosen solution before alternatives have been
explored. Add visuals where they explain a relationship, not merely to decorate
the page.

## The argument the reader must be able to follow

**Someone needs to do X. Today's code makes that difficult because of Y. This
alternative changes Y by doing Z. Here is evidence of the resulting capability,
and here is what remains unproved.**

Keep the same concrete task or extension scenario running through the document.
Do not open with an attention problem, switch to an unrelated generic design
example, and ask readers to infer how the latter solves the former.

## Required contents

| Part | Minimum evidence or explanation |
| --- | --- |
| Developer need | Name the user, the task or extension, and why it matters. Cite the meeting timestamp, source, or explicitly stated assumption. |
| Current behavior | Show the actual request/data/control flow and relevant ownership. Explain why the existing design was reasonable for its original use. |
| Current code | Include focused excerpts from an identified source version and location. Distinguish exact excerpts, abbreviated code, and pseudocode. |
| Concrete limitation | Walk through the requested change and identify the shared types, branches, policies, or assumptions it reaches. Define what “does not scale” means here. |
| Alternative | Show the changed responsibilities visually and in code. Explain what remains shared, what moves, and what the caller must now supply. |
| Observable capability | Demonstrate the original task or extension with a runnable example or an appropriate experiment. State exactly what that evidence establishes. |
| Trade-offs and migration | Identify changed behavior, compatibility requirements, new costs, failure handling, and evidence needed before adopting the design. |
| Reproduction | Preserve editable visuals, sample source, commands, results, and checks that the rendered listings match the source. |

Use these as content requirements, not mandatory heading names. Readers should
encounter an explanation, not a filled-out checklist.

## Prose requirements

- **State the problem before naming the abstraction.** “The ranker reads matrix
  fields even when selecting attention kernels” is more informative than
  “the interface violates separation of concerns.”
- **Give each listing a purpose.** Before it, say what to inspect. After it,
  explain the consequence for the running example. A listing is evidence, not a
  substitute for the argument.
- **Explain the change in responsibilities.** Name which code interprets the
  candidate, computes its cost, orders results, or handles failure. Do not use
  “generic,” “extensible,” or “decoupled” as the whole explanation.
- **Make transitions causal.** Explain why the first change is insufficient and
  why the next is needed. In the attention example, replacing dispatch alone
  leaves GEMM-specific preferences in the ranker.
- **Connect each benefit to an observed result.** “The reduction test adds a new
  configuration type without editing the ranker” is stronger than “supports
  arbitrary future workloads.”
- **Keep qualifications next to the claims they limit.** Distinguish invented
  fixture costs from measurements and API tests from model validation. Consolidate
  broader adoption limits in the migration section instead of repeating a
  disclaimer after every paragraph.
- **Explain terms before relying on them.** Use domain concepts and identifiers
  together; do not assume a reader already knows the codebase or the meeting.
- **Use pattern names to describe intent.** Follow Iglberger's modern framing:
  establish what varies and which dependency is separated before choosing
  templates, callable values, type erasure, variants, or inheritance.

For example, avoid stopping at:

> The existing configuration is not extensible. A generic ranker with Strategy
> solves the problem.

Instead, explain the mechanism and the evidence:

> Selecting the attention model changes the evaluator, but the caller still has
> to supply the shared configuration record, and ranking still reads its matrix
> tile fields. The alternative lets the workload owner supply a configuration
> type, evaluator, and ordering policy. The reduction test exercises that
> extension without changing the common ranking loop; it does not establish
> that either model predicts accurately.

## Visual and code requirements

Use consistent names across the diagram, prose, and code. Label current behavior
and proposals unmistakably. Explain arrows and colors, align corresponding parts
of comparisons, and show only the internals needed for the argument. State whether
arrows represent data flow, calls, or compile-time dependencies.

Keep diagrams legible in the HTML, with an accessible description and a mobile
layout that does not reduce labels to unreadable sizes. Prefer inline visuals
when that avoids dependencies on external rendering services or asset routing.
Retain an editable source for each visual.

Extract displayed code from pinned current source and the actual runnable
example where possible. Keep implementation detail proportional to the claim:
a fixture is appropriate for testing an interface, but cannot support a claim
about prediction accuracy, hardware capability, or performance. A performance
claim needs its own measured comparison and environment description.

## Acceptance questions

A reader who has not attended the meeting should be able to answer:

1. Who needs what change, and why does today's code make it difficult?
2. Which exact code and visual relationships establish that limitation?
3. What does the alternative change, and how does that address the original task?
4. What works in the example that required coordination or translation before?
5. Which benefits are demonstrated, which are hypotheses, and what are the costs?
6. What must remain compatible, and what evidence is still needed for adoption?

Passing compilation or rendering checks is necessary evidence, not a substitute
for these questions. The minimum bar includes the explanatory prose as well as
the diagram and code.
