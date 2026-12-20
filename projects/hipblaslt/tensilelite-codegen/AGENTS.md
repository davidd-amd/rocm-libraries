# Shared LLVM branch workflow

When asked to continue the LLVM kernel campaign, run this loop on the fork's
`codex/tensilelite-llvm-codegen` branch. Use the [coverage queue](bench/results/llvm-coverage-20261219/README.md#coverage-queue)
to resume and the [shared GPU report](bench/results/k0-k1-gpu-shortlists-20261218/README.md)
to find results published from other machines.

1. **Pull and review.** Pull the fork with `--ff-only` from a clean integration
   checkout. Review commits since the last reviewed revision and inspect GPU
   report changes. For a new result, identify the source revision, image hash,
   board, workload, original hipBLASLt solution, and correctness result before
   interpreting timings. Record the reviewed revision and update queue priorities
   when the evidence changes them.
2. **Work locally.** Take the next CPU-ready batch that adds a verified catalog
   case or tests a measured GPU bottleneck. Reuse the existing LLVM builders.
   Keep experiments and linked objects in local build directories. Run independent
   batches in separate build directories and integrate changes to shared
   interfaces in order. While a device result is pending, continue with the next
   independent CPU-ready batch.
3. **Verify the batch.** Use the pinned toolchain and CTest commands in the GPU
   report's linked runbook. For changed kernels, check deterministic generation,
   the original launch metadata, and rocJitsu replay against CPU GEMM and the
   pinned writer where available. Check affected routes, edge tiles, tails,
   workspace and output buffers. Run both device LTO modes for changes to the
   shared LLVM path. Keep timings tied to the exact correct images used on the GPU.
4. **Publish and repeat.** Commit the verified batch with its coverage or
   performance receipt and update the queue. Fetch before pushing. If the other
   checkout advanced, integrate its commits and rerun any affected checks before
   pushing. Push normally to the same fork branch and verify its new tip. Begin
   the next cycle after the push. Report meaningful results and blockers while
   work continues. End the active loop when the user stops it or the queue has no
   independent work that can proceed.

For a coverage change, name the catalog file and solution index, the existing
builders reused, and the launch or workload behavior added. For a tuning change,
name the baseline and candidate, the observed change, and a related holdout.
Use hardware measurements to decide which tuning options to promote.
