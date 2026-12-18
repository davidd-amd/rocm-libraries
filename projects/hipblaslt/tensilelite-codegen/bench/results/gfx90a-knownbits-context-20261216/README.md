# Known-bit analysis with branch context

K0 prefetch 2 with device LTO on showed the largest CPU-time saving with BOLT. The same change had mixed medians in the other
requests. The tested code stays in the experimental patch.

| Change | What it avoids |
| --- | --- |
| Stop after the first dominating edge | A second edge test when the use is reachable and the first edge dominates it |
| Reuse the use block’s dominator node | Looking up the same node for each branch edge |
| Skip comparison analysis for a nonconstant right operand | Matching constant patterns when there is no constant operand to inspect |
| Apply all three | The combined work above |

Positive numbers are savings. The six timing cases are K0 prefetch 0,
K0 prefetch 2 and K1, each with device LTO on and off. The BOLT runs
used 32 rounds per case on CPU 4 and trained the same executable on
all five timed modes. The plain host runs used 20 rounds. Every plain
host 95% paired interval included zero. The BOLT intervals support a
gain in one case for the nonconstant guard and one for the combined
mode, and a slowdown in one case for the first-edge shortcut.

## What the counters showed

The analysis performed 213,262–284,082 known-bit queries per
generation. A 128-slot direct-mapped cache scoped to one recursive query
would have reused at most 2.53% of the eligible subqueries in this
sample. The counter compared the operand, mask, recursion depth and
analysis context. It excluded queries with injected context or masks
wider than 64 bits. The prototype only measured opportunities to reuse
a result.

Across the same eight requests, 4,732–8,491 first-edge dominance checks
succeeded per request. The test inputs exercised reachable blocks
and distinct successor edges. The independent IR tests also exercised
duplicate edges, unreachable blocks, loop backedges, and comparisons
between two pointers. [Operation counts](operation-counts.tsv) · [IR cases](dominance-edges.ll)

## Correctness

- All 48 initial mode checks matched the full stock LLVM assembly for
  K0 prefetch 0, 1, 2 and K1 with device LTO on and off. The dominance
  audit also called the original LLVM edge test for each replacement
  result. [Assembly hashes](assembly-audit.tsv)
- The five timed BOLT modes passed 40 comparisons of complete
  assembly, assembled ELF, linked HSACO, and repeated generation.
  Each mode preserved the launch ABI and wait decisions.
- Direct known-bit testing matched the zero and one masks from stock
  LLVM for 2,034 value and use-block pairs across two IR corpora.
  Each pair was queried with several combinations of dominance,
  assumptions, and injected conditions. [Direct comparison hashes](direct-query.tsv)

The experiment uses ROCm LLVM `f58b06dce1f9` and TensileLite
`b5606623d94`. The probe patch is linked into the same standalone
generator using the final wait adapter and register patches.
[Probe patch](dominance-probes.patch)
