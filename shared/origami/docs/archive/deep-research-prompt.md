# Origami: divergent deep research prompt

## Context to provide

Supply the developer-meeting transcript and a concise project brief with this
prompt. A separate research session should not be assumed to have access to local
paths or the originating conversation.

- Meeting transcript: private background supplied separately; do not commit or
  reproduce the transcript in reports or the research archive.
- Existing design discussion: `shared/origami/docs/design-followup-2026-10-02.md`
- Project brief: prepare from the transcript and source, distinguishing current
  behavior, developer aspirations, and proposed designs. The existing design
  discussion predates the transcript analysis and is not a substitute for that
  distinction.

## Prompt

We are conducting divergent research for the future design of Origami, a GPU
kernel cost-modeling and selection library. This is an idea-generation phase,
not an architecture-selection exercise.

Today, Origami uses workload, kernel configuration, and hardware descriptions to
estimate costs and rank caller-supplied candidates. Its developers want to explore
independently authored models, symbolic cost expressions, configurable modeling
detail, specialization when inputs become known, and applications involving fused
kernels and graph compilers.

Use the attached developer-meeting transcript and project brief as primary
context. Distinguish current implementation, developer aspirations, and your own
proposals.

Research broadly across:

- Compiler cost models, query optimizers, autotuning, and algorithm-selection
  systems.
- Staged programming, partial evaluation, expression representations, and
  generating specialized decision procedures.
- Critical-path and resource-contention models, hierarchical modeling, and
  adaptive fidelity.
- Uncertainty quantification, sensitivity analysis, active learning, and
  experimental design.
- Modern C++ extensibility, using Klaus Iglberger's interpretation of patterns:
  design intent and dependency management, with implementation choices considered
  separately.
- Unexpected connections from other fields that could suggest useful mechanisms.

Seek both established techniques and speculative combinations. Do not reject an
idea solely because it is expensive, unconventional, or unsuitable for the current
runtime path; consider offline, development-time, library-build-time, and
graph-compilation uses.

For each substantive idea, explain the mechanism, the need it addresses,
supporting sources, assumptions, limitations, and a small experiment that could
teach us something. Identify what transfers from the cited work and what would
require new research.

Prefer original papers, official documentation, and implementation sources.
Separate published results from extrapolation. Include unsuccessful approaches
or negative results where informative.

Organize findings into idea families, competing approaches, and promising
combinations. Preserve alternatives rather than converging on one architecture.
List unresolved questions for the developers. Avoid a popularity-ranked list of
technologies or an early implementation roadmap.
