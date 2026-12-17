// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" int stock_opcode(std::uint16_t, unsigned)
    asm("__real__ZN4llvm6AMDGPU11getMCOpcodeEtj");

extern "C" int probe_opcode(std::uint16_t, unsigned)
    asm("__wrap__ZN4llvm6AMDGPU11getMCOpcodeEtj");

namespace {
const bool use_cache = std::getenv("TL_MC_OPCODE_CACHE") != nullptr;
const bool report_counts = std::getenv("TL_MC_OPCODE_COUNTS") != nullptr;

struct entry {
    std::uint64_t key = 0;
    int result = 0;
};

thread_local std::array<entry, 512> cache;

struct counts {
    unsigned queries = 0;
    unsigned hits = 0;
    ~counts() {
        if (report_counts)
            std::fprintf(stderr, "opcode table queries %u hits %u\n", queries, hits);
    }
};

thread_local counts statistics;
}

extern "C" int probe_opcode(std::uint16_t opcode, unsigned generation) {
    if (!use_cache)
        return stock_opcode(opcode, generation);
    const std::uint64_t key = ((std::uint64_t(generation) << 16) | opcode) + 1;
    auto& candidate = cache[(opcode ^ (generation * 31u)) & (cache.size() - 1)];
    if (candidate.key == key) {
        if (report_counts) {
            ++statistics.queries;
            ++statistics.hits;
        }
        return candidate.result;
    }
    if (report_counts)
        ++statistics.queries;
    candidate = {key, stock_opcode(opcode, generation)};
    return candidate.result;
}
