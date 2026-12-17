# Reusing MachineCSE value numbers

Reusing a lookup result avoided 369–455 searches per gfx90a request.
The two MachineCSE passes showed zero paired-median change at the
timer's 0.1 ms resolution. Two full-generation cases improved with
device LTO on and BOLT off. With BOLT on, all eight timing intervals
included zero. The change remains an experiment.

## What changed

LLVM's MachineCSE pass checks whether it has already seen an
equivalent machine instruction. In this part of the pass, it can
retrieve the existing value number during that first lookup and carry
it forward. When operand commuting creates a temporary instruction
and replaces the original, the patch still looks up the final
instruction. An instrumented build checks the reused value number
against the original second lookup.

[Patch to MachineCSE.cpp](MachineCSE.patch) · [Lookup counts](lookup-counts.tsv)

The patch applies to ROCm LLVM `f58b06dce1f9`. Control and candidate
use the same register-analysis and wait adapter builds.

## What the checks proved

- Assembly, assembled ELF and linked HSACO matched stock LLVM in
  32 checks across control and candidate. Each repeated assembly
  also matched.
- The phase timing covers both occurrences of MachineCSE in the
  AMDGPU pipeline. It used 40 measurements per request and build.
- Full-generation timing used 56 interleaved pairs per case. With
  device LTO on and BOLT off, K0 prefetch 1 and K1 saved about
  0.95 ms and 0.91 ms by paired median, respectively. Those results
  did not extend to BOLT-enabled builds.

[Full parity](full-parity.tsv) · [MachineCSE timing](pass-summary.tsv) ·
[Full timing with BOLT](bolt-summary.tsv) · [Full timing without BOLT](plain-summary.tsv)
