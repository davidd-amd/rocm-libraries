# TensileLite build artifact retention

Apply this policy to TensileLite builds, experiments, benchmarks, verification and handoffs. Several sessions may use the same filesystem concurrently. Each session manages the artifacts it owns.

## Before building

1. Create a uniquely named temporary workspace with `mktemp -d`. Record its path, session identifier, creation time and purpose. Inventory the generated files and any dependencies whose paths you share.
2. Check `df -h /` and `du -sh "$SESSION_WORKSPACE"` before substantial builds and periodically during long runs. Check the build filesystem too if it is mounted separately. Use the most restrictive applicable row.

| Free space | Action |
| --- | --- |
| 100 GiB or more | Build normally and clean up as work progresses. |
| Below 100 GiB | Aggressively clean superseded artifacts you own. |
| Below 60 GiB | Reduce concurrent builds and reuse compatible build directories. |
| Below 40 GiB | Pause new disk-intensive work until owned cleanup recovers enough space. |
| Below 20 GiB | Stop initiating disk-intensive work and notify the user immediately. |

Aim for less than 5 GiB of temporary storage per session. Exceed 10 GiB only with a specific technical justification.

## After each experiment, validation cycle or ticket

1. Preserve source and patches, commit and toolchain identifiers, configure and build commands, relevant environment and compiler flags, correctness and performance results, checksums, and minimal reproductions of unresolved failures. Keep baseline and candidate code objects or executables only while a test, benchmark or handoff needs them.
2. Before removing a specific artifact, establish that it was created and is exclusively owned by the current session. Check for processes that have it open or mapped, active or queued jobs that reference it, shared paths already given to another session, links and shared dependencies. Confirm it is reproducible with the preserved inputs. Keep anything whose ownership or use is uncertain.
3. Remove verified superseded executables, redundant objects and build trees, obsolete LTO/BOLT/profiling artifacts, and unneeded generated kernels. Pay particular attention to duplicate generator, model, probe, routing, benchmark and replay executables and large `.o`, `.a`, `.fdata`, `.profraw` and `.profdata` files. Reuse a compatible build directory when practical.
4. Protect source and uncommitted work, Git repositories and worktrees, shared toolchains and caches, other sessions’ build directories and paths, active CMake configurations, containers, services and other project data. Never run global temporary-directory cleanup or broad deletion wildcards. Age and apparent inactivity do not establish ownership.

## Archive only when retention is useful

Check that `/media/david/Lexar` is mounted, writable and has room. Create a unique session-specific folder under `/media/david/Lexar/tensilelite-artifacts/` without overwriting any archive. Use tar and zstd to preserve paths and permissions. Record a SHA-256 checksum, test decompression and compare the archived contents with the originals before removing any eligible local copy. Keep active development independent of the external drive. If the drive is unavailable, preserve necessary evidence locally and continue under the disk thresholds.

## Handoff

Audit existing scratch before proceeding if this policy is new to the session. Audit again before completing a ticket, handing off or ending the session. Report starting and ending owned storage, removed or archived artifacts, recovered space, shared filesystem free space and any dependencies intentionally retained with the reason. Include this policy in the handoff. Continue authorized work after the audit within the disk thresholds.
