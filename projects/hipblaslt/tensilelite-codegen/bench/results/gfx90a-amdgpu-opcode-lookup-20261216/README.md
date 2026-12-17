# AMDGPU opcode lookup on gfx90a

Caching opcode lookups saved **0.34–0.45 ms** in isolated replay with
BOLT. The full C++ generation benchmark showed mixed results and all
four paired timing intervals included zero. The cache remains an
experiment.

The AMDGPU backend uses a generated table to translate its internal
opcodes into encoding opcodes. The probe wraps LLVM's
`llvm::AMDGPU::getMCOpcode(uint16_t, unsigned)` and caches results in 512
entries indexed by opcode and hardware generation. It reuses the stock
lookup on every miss. The cache avoided **93.6–95.9%** of the table
lookups across the eight gfx90a kernel and device-LTO combinations.

| Request | Device LTO | BOLT replay saving | Full BOLT command saving |
| --- | --- | ---: | ---: |
| K0 prefetch 2 | On | 0.43 ms | −0.79 ms |
| K0 prefetch 2 | Off | 0.34 ms | 0.69 ms |
| K1 | On | 0.45 ms | 0.33 ms |
| K1 | Off | 0.37 ms | 1.17 ms |

Positive values are median paired CPU savings. Replay used 40 pairs
per configuration and averaged 20 executions of each captured lookup
sequence per sample. Full generation used 48 BOLT pairs and 40 plain
pairs per configuration. The same executable ran both modes for
each LTO build. The BOLT profile was trained on K0 prefetch 2 and K1
with the cache both enabled and disabled.

The [direct check](opcode-table-check.cpp) compared every 16-bit opcode
at generation IDs 0–23 and checked both first and repeated calls.
The plain and BOLT builds each passed 16 full comparisons against
independent stock LLVM for gfx90a K0 prefetch 0, 1 and 2 and K1 with
device LTO on and off. Full assembly, assembled ELF, and linked HSACO
matched, and reruns repeated exactly.

Build `opcode-table-probe.cpp` with the host compiler and add its object
to the wait adapter link with
`-Wl,--wrap=_ZN4llvm6AMDGPU11getMCOpcodeEtj`. Start the adapter with
`TL_MC_OPCODE_CACHE=1` to enable caching and `TL_MC_OPCODE_COUNTS=1`
to count lookups and hits. Compile the direct check and the replay
driver with the same object and the pinned static AMDGPU LLVM libraries.
Apply [the trace patch](capture-opcodes.patch) to the probe to capture
a sequence with `TL_MC_OPCODE_TRACE=/path/to/trace.bin`. Replay takes
that file and the number of iterations as arguments.

[Pinned LLVM source](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/Target/AMDGPU/Utils/AMDGPUBaseInfo.cpp#L793) ·
[BOLT lookup timing](opcode-replay-bolt-summary.tsv) ·
[Full BOLT timing](opcode-bolt-summary.tsv) ·
[Full non-BOLT timing](opcode-plain-summary.tsv) ·
[BOLT parity and lookup counts](opcode-bolt-verify.tsv)
