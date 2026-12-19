// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <pthread.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>

enum { wavefront = 64, max_workgroup = 512, output_fragment = 4, max_input_fragment = 8 };

extern "C" void cpu_kernel_lane(const void* kernarg);

namespace {

static pthread_barrier_t barrier;
static float a_fragments[max_workgroup][max_input_fragment];
static float b_fragments[max_workgroup][max_input_fragment];
static std::array<std::uint16_t, 4> transpose_loads[max_workgroup];
std::atomic<unsigned> wide_loads{0};
thread_local const void* kernarg;
thread_local std::uint32_t group;
thread_local std::uint32_t lane;
}

extern "C" {

const void* cpu_kernarg(void) { return kernarg; }
std::uint32_t cpu_workgroup_x(void) { return group; }
std::uint32_t cpu_workitem_x(void) { return lane; }
std::uint32_t cpu_workgroup_y(void) { return 0; }
std::uint32_t cpu_workgroup_z(void) { return 0; }
void cpu_barrier(void) { pthread_barrier_wait(&barrier); }
void cpu_sched_barrier(std::uint32_t) {}
void cpu_record_wide_load(void) { wide_loads.fetch_add(1, std::memory_order_relaxed); }
unsigned cpu_wide_load_count(void) { return wide_loads.load(std::memory_order_relaxed); }

void cpu_lds_copy(const void* source, void* wave_base, unsigned bytes, unsigned offset) {
    auto* destination = static_cast<char*>(wave_base) + (lane % wavefront) * bytes;
    std::memcpy(destination, static_cast<const char*>(source) + offset, bytes);
    cpu_record_wide_load();
}

void cpu_mfma(const void* b, const void* a, float accumulator[output_fragment],
              unsigned k_elements_per_lane, unsigned bf16) {
    const auto decode = [bf16](const void* input, unsigned index) {
        std::uint16_t bits;
        std::memcpy(&bits, static_cast<const char*>(input) + index * sizeof(bits), sizeof(bits));
        if (bf16)
            return std::bit_cast<float>(std::uint32_t{bits} << 16);
        return static_cast<float>(std::bit_cast<_Float16>(bits));
    };
    // Four source lanes supply the K elements of each dot product.
    for (unsigned i = 0; i < k_elements_per_lane; ++i) {
        a_fragments[lane][i] = decode(a, i);
        b_fragments[lane][i] = decode(b, i);
    }
    cpu_barrier();
    const unsigned wave = lane / wavefront * wavefront;
    const unsigned row = lane % 16;
    const unsigned column = lane % wavefront / 16 * output_fragment;
    for (unsigned i = 0; i < output_fragment; ++i) {
        float product = 0;
        for (unsigned group_k = 0; group_k < 4; ++group_k) {
            for (unsigned inner = 0; inner < k_elements_per_lane; ++inner)
                product += a_fragments[wave + group_k * 16 + row][inner] *
                           b_fragments[wave + group_k * 16 + column + i][inner];
        }
        accumulator[i] += product;
    }
    cpu_barrier();
}

std::uint64_t cpu_lds_transpose(const void* lds) {
    auto& source = transpose_loads[lane];
    std::memcpy(source.data(), lds, source.size() * sizeof(source[0]));
    cpu_barrier();
    const unsigned column = lane % 16;
    const unsigned group_base = lane - column;
    std::uint64_t result = 0;
    for (unsigned k = 0; k < 4; ++k) {
        const auto source_lane = group_base + column / 4 + 4 * k;
        result |= std::uint64_t{transpose_loads[source_lane][column % 4]} << (16 * k);
    }
    cpu_barrier();
    return result;
}

struct invocation {
    const void* args;
    std::uint32_t group, lane;
};

static void* run_lane(void* context) {
    const auto* input = static_cast<const invocation*>(context);
    kernarg = input->args;
    group = input->group;
    lane = input->lane;
    cpu_kernel_lane(kernarg);
    return nullptr;
}

void cpu_launch_group(const void* args, std::uint32_t group_id, std::uint32_t workgroup) {
    if (workgroup == 0 || workgroup > max_workgroup || workgroup % wavefront != 0)
        std::abort();
    pthread_t threads[max_workgroup];
    invocation input[max_workgroup];
    pthread_attr_t thread_options;
    if (pthread_attr_init(&thread_options) ||
        pthread_attr_setstacksize(&thread_options, 64 * 1024) ||
        pthread_barrier_init(&barrier, nullptr, workgroup))
        std::abort();
    for (std::uint32_t i = 0; i < workgroup; ++i) {
        input[i] = {args, group_id, i};
        if (pthread_create(&threads[i], &thread_options, run_lane, &input[i]))
            std::abort();
    }
    for (unsigned i = 0; i < workgroup; ++i)
        if (pthread_join(threads[i], nullptr))
            std::abort();
    pthread_barrier_destroy(&barrier);
    pthread_attr_destroy(&thread_options);
}

}
