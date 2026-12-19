# Next catalog coverage

| Candidate | Existing proof | Next check |
| --- | --- | --- |
| gfx942 split-K, HHS row 327 in the `Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs` catalog | The packet matches the existing 176-byte layout. The 96×128 DepthU64 staging and FP32 workspace plane builders already exist. | Resolve the converter the host selects, then check both workspace planes and final D. The captured helper build emits `PostGSU16`. The pinned host name formula gives `PostGSU2` for two active splits at the observed cap. |
| gfx950 Stream-K four partials, HSS Origami row 162 | The writer uses the same 216-byte layout as the two- and three-part schedules and passes ordered cancellation cases. | Carry a validated part count through the shared partition, workspace and ordered fold. Verify four-part replay and preserve the existing two- and three-part assembly bytes. |

[Verified grouped A-free HHS rows](gfx90a-k1-a-free-hhs.md) ·
[Original writer ABI and artifact hashes](next-catalog-writer-abi.tsv) ·
[Four-part queue and reduction proof](gfx950-stream-k-four-parts.md)
