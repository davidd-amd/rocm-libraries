# Wayfinder prompt: Origami documentation

Use `$wayfinder` to chart and carry out a documentation effort for the Origami project in `shared/origami`.

## Destination

Produce a review-ready documentation set that lets a new user understand Origami, install it, choose the appropriate API, and use it correctly without reading the implementation.

The completed documentation should include:

- Conceptual documentation explaining:
  - what Origami does and when it should be used;
  - its analytical performance model and configuration-selection workflow;
  - the core domain concepts and how they relate;
  - GEMM, attention, Stream-K, and Formocast support where these are part of the public product;
  - supported hardware, assumptions, limitations, and important terminology.
- Reference documentation for the supported public C++ API.
- Reference documentation for the supported public Python API.
- Small, realistic examples for the principal workflows.
- Navigation and build-system integration consistent with documentation elsewhere in `rocm-libraries`.
- A focused README that introduces Origami and directs readers to the detailed documentation.

## Audiences

Prioritize these readers:

1. Developers evaluating whether Origami fits their workload.
2. C++ and Python users integrating Origami.
3. Contributors who need to understand its architecture and performance model.

## Evidence and scope

Treat the implementation, public headers, Python bindings, tests, build files, and existing README as the sources of truth. Inspect at least:

- `shared/origami/include/origami`
- `shared/origami/src`
- `shared/origami/python/src`
- `shared/origami/tests`
- `shared/origami/python/tests`
- `shared/origami/CMakeLists.txt`
- `shared/origami/python/pyproject.toml`
- `shared/origami/README.md`

Cross-check examples and behavioral claims against code and tests. Do not invent guarantees, supported configurations, or API stability. Identify discrepancies between the C++ API, Python API, README, implementation, and tests as decisions or follow-up work.

Document supported public interfaces. Clearly distinguish public API from implementation details. Do not change runtime behavior or public APIs as part of this effort unless a documentation blocker makes a code correction necessary and that change is separately identified and justified.

## Documentation tooling and structure

Origami does not currently have a project documentation site. Establish one using `shared/primbench` as the primary repository precedent. Treat newer ROCm documentation conventions as authoritative when they differ from older projects such as rocRoller.

The expected baseline is:

- Sphinx as the documentation generator.
- reStructuredText for authored documentation.
- `rocm-docs-core` and `rocm_docs_theme` for ROCm presentation and shared configuration.
- `sphinx-design` for landing-page cards and other structured presentation where useful.
- A YAML external table of contents under `docs/sphinx/`.
- Doxygen XML plus Breathe for the public C++ API reference.
- A `.readthedocs.yaml` file that installs the documentation dependencies, generates Doxygen XML, and builds the Sphinx site.
- Documentation dependencies under `docs/sphinx/`, following the `requirements.in` and pinned `requirements.txt` pattern used by Primbench.
- A documentation license page and the standard ROCm metadata, repository, contribution, support, and navigation links.

Expect the initial layout to resemble:

```text
shared/origami/
├── .readthedocs.yaml
└── docs/
    ├── conf.py
    ├── index.rst
    ├── license.rst
    ├── sphinx/
    │   ├── _toc.yml.in
    │   ├── requirements.in
    │   └── requirements.txt
    ├── doxygen/
    │   └── Doxyfile
    ├── install/
    ├── conceptual/
    ├── how-to/
    ├── tutorials/
    └── reference/
```

Confirm this structure against current ROCm documentation guidance and nearby maintained components before implementing it. Record any departure from the Primbench pattern as a Wayfinder decision.

Configure Doxygen to scan only Origami's supported public headers under `shared/origami/include/origami`. Use Breathe directives in the Sphinx reference pages rather than maintaining duplicate C++ declarations by hand. Add or improve Doxygen comments in public headers where necessary to produce useful API documentation, but do not alter runtime behavior.

Document the Python interface separately from the C++ reference. First determine whether the compiled nanobind module can be imported reliably in the documentation build environment:

- If it can, use Sphinx autodoc or another established ROCm mechanism for generated Python API reference.
- If it cannot, use source-backed reStructuredText reference pages and improve Python or nanobind docstrings where useful.
- Do not make the documentation build require a GPU or a working ROCm runtime merely to import the module.
- Clearly distinguish the low-level nanobind API from the higher-level `OrigamiMatmulSelector` interface.

Use Diátaxis-style categories where they fit the material:

- Tutorials: a first successful C++ and Python workflow.
- How-to guides: installation, configuration selection, ranking, hardware discovery, logging, and other concrete tasks supported by the code.
- Conceptual explanation: the analytical model, domain objects, selection flow, scheduling strategies, and supported workload models.
- Reference: C++ API, Python API, configuration fields, enums, supported hardware, environment variables, and build options.

Keep each page focused on one reader goal. Avoid copying long sections between the README and the documentation site. Reduce the README to a useful repository landing page with a short introduction, minimal quick start, and links into the detailed docs once those pages exist.

## Execution and verification

This effort explicitly overrides Wayfinder's planning-only default: after the documentation decisions are resolved, carry execution through the map and write the documentation in the working tree.

Keep each decision or implementation unit reviewable. The finished work should provide a documented, reproducible local build command. Validation should include:

- Run Doxygen and fail on unresolved configuration or parsing errors that affect the public API.
- Build Sphinx HTML with warnings treated as errors where repository tooling permits.
- Check the external table of contents and all internal references.
- Check that every Breathe directive resolves to a real public C++ declaration.
- Check Python names and signatures against `bindings.cpp`, `selector.py`, and `__init__.py`.
- Compile or run representative examples when the available ROCm environment permits.
- If GPU-dependent examples cannot run locally, perform source-level verification and record exactly what remains unexecuted.

Do not publish the site, change external Read the Docs settings, or modify remote documentation configuration. Produce the repository files needed for maintainers to enable publication.

Use the local-markdown issue tracker for the Wayfinder map and tickets. Do not create or modify remote GitHub issues.

Begin by reviewing the project and charting the map. Capture unresolved questions as decision tickets instead of silently choosing answers. Follow Wayfinder's one-ticket-per-session rule, except where it permits parallel research.
