# MI210 grouped GEMM carries one accumulator PHI per fragment

Splitting the loop-carried accumulator into two fragment values lowered issued wave instructions by **3.4–3.8% at K128** and **5.2–5.7% at K256** in the aligned CPU replay. The two named requests reuse the same library emitter that already builds fragment PHIs for gfx950. Actual MI210 timing is pending.

A PHI selects the value from the block that reached the next iteration. The original LLVM output carries one eight-float value. Each MFMA instruction consumes and produces the four floats for its own fragment. With the opt-in, LLVM receives a separate four-float PHI for each fragment at the start of the LDS reduction loop and at release after its final active MFMA step.

```llvm
; One accumulator value across the reduction backedge
%lds.accumulator = phi <8 x float> [ zeroinitializer, %lds.prefetch.ready.wide ], [ %1019, %lds.publish.wide ]

; Each MFMA fragment has its own value
%lds.accumulator.fragment = phi <4 x float> [ zeroinitializer, %lds.prefetch.ready.wide ], [ %988, %lds.publish.wide ]
%lds.accumulator.fragment79 = phi <4 x float> [ zeroinitializer, %lds.prefetch.ready.wide ], [ %989, %lds.publish.wide ]
```

On the matched aligned replay, each route issues 39,936 fewer VGPR-to-AGPR or AGPR-to-VGPR moves at K128 and 72,704 fewer at K256. The split uses eight fewer note VGPRs in all four builds. The 128×16 descriptor's next free VGPR changes from 132 to 129. The 16×128 descriptor reports 169 for both arms. Both arms use zero scratch and the same LDS allocation.

| Tile | Device LTO | K256 unrolled packed / external | K256 fragment PHI packed / external | Text bytes saved |
| --- | --- | ---: | ---: | ---: |
| 128×16 | Off | 1,410,560 / 1,416,704 | 1,330,688 / 1,336,832 | 448 |
| 128×16 | On | 1,445,376 / 1,449,472 | 1,368,576 / 1,372,672 | 320 |
| 16×128 | Off | 1,401,344 / 1,407,488 | 1,327,616 / 1,333,760 | 384 |
| 16×128 | On | 1,431,040 / 1,435,136 | 1,356,288 / 1,360,384 | 384 |

The [per-route instruction table](gfx90a-k1-fragment-phi-wave-issues.tsv) includes both aligned K sizes, both LTO settings and the pinned native row. All 80 matched replay launches agreed with native output and guards. Twenty additional dispatches passed with beta zero, a null C pointer and a clipped last column.

The same compact HHS packet and host routes run with both LTO modes. CPU replay checked 132 individual image/fixture combinations through both routes against the pinned native images, including K tails, misaligned inputs, active beta and an unlaunched record. Sixty additional address-form checks exercised the original wide fallback and the first tile of operands above the 32-bit span. The four barrier deletions in each assembly were rejected.

Use `FRAGMENT_PHI=1` for the [matched MI210 comparison](gfx90a-k1-single-bank-lds-device.md#compare-fragment-accumulator-phis) of native, default, unrolled offset32 and fragment PHI. The two LLVM arms share the same operand and epilogue code, so the matched difference concerns the accumulator representation and the code LLVM emits from it.
