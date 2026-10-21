// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT
// Safe host-only observations of the current library; see the example catalog.
#ifdef ORIGAMI_TYPES_ONLY
#include <iostream>
#include "origami/types.hpp"
int main() {
    using namespace origami;
    config_t a;
    std::cout << std::boolalpha << "default_config_valid=" << a.is_valid() << '\n';
    std::cout << "none_bytes=" << data_type_to_bytes(data_type_t::None) << '\n';
    a.mt = {64, 64, 64};
    a.mi = {32, 32, 8};
    a.occupancy = 6;
    auto b = a;
    b.occupancy = 1;
    b.workspace_size = 1024;
    b.grid_selection = grid_selection_t::analytical;
    std::cout << "different_model_fields_equal=" << (a == b) << '\n';
    std::cout << "different_model_fields_hash_equal=" << (a.hash() == b.hash()) << '\n';
}
#else
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <vector>
#include "origami/hardware.hpp"
#include "origami/heuristics.hpp"
#include "origami/origami.hpp"
#include "origami/types.hpp"

int main() {
    using namespace origami;
    auto& options = runtime_options::get();
    options.debug_enabled = false;
    options.heuristics_enabled = true;
    options.heuristics_variance = 0.0;
    options.gemm_pick = {0, 0, 0};
    hardware_t hardware(hardware_t::architecture_t::gfx942, 304, 65536,
                        512 * 1024, 8, 1.0, 1.0, 1.0, 4000000, 1.0, 1,
                        std::make_tuple(0.0, 0.015, 0.0));
    problem_t problem;
    problem.size = {1024, 1024, 4096};
    problem.a_transpose = transpose_t::T;
    problem.b_transpose = transpose_t::N;
    problem.a_dtype = problem.b_dtype = problem.c_dtype = problem.d_dtype
        = problem.mi_dtype = data_type_t::BFloat16;
    std::vector<config_t> configs;
    for (const dim3_t tile : {dim3_t{256, 256, 32}, {128, 128, 64}, {64, 64, 64}}) {
        config_t c;
        c.mt = tile;
        c.mi = {32, 32, 8};
        c.occupancy = 6;
        c.workgroup_mapping = 1;
        c.stream_k = 0;
        c.index = configs.size() + 10;
        configs.push_back(c);
    }
    std::cout << std::boolalpha << std::fixed << std::setprecision(3);
    for (const auto& result : rank_configs(problem, hardware, configs)) {
        std::cout << "ranked id=" << result.config.index << " tile="
                  << result.config.mt.m << 'x' << result.config.mt.n << 'x'
                  << result.config.mt.k << " cycles=" << result.latency << '\n';
    }
    const config_t defaults;
    std::cout << "default_config_valid=" << defaults.is_valid() << '\n';
    std::cout << "none_bytes=" << data_type_to_bytes(data_type_t::None) << '\n';
    auto changed = configs.back();
    changed.occupancy = 1;
    changed.workspace_size = 1024;
    changed.grid_selection = grid_selection_t::analytical;
    std::cout << "different_model_fields_equal=" << (changed == configs.back()) << '\n';
    std::cout << "different_model_fields_hash_equal="
              << (changed.hash() == configs.back().hash()) << '\n';
    heuristic_params_t base, patch;
    base.weight_tile_total = 2.0;
    patch.tail_loop_overhead = 10.0;
    base.merge_with(patch);
    std::cout << "merged weight=" << base.weight_tile_total
              << " tail=" << base.tail_loop_overhead << '\n';
    for (const int requested : {0, 80, 999}) {
        std::cout << "cu_budget requested=" << requested << " resolved="
                  << resolve_num_cus(requested, 304) << '\n';
    }
    auto tiny = problem;
    tiny.size = {10, 10, 10};
    tiny.batch = 4;
    std::cout << "batch4_fixed_1000_cycles_gflops="
              << compute_perf_gflops(hardware, tiny, 1000.0) << '\n';
    auto no_local_memory = hardware;
    no_local_memory.lds_capacity = 1;
    const auto rejected = rank_configs(problem, no_local_memory, configs);
    bool all_sentinel = true;
    for (const auto& result : rejected)
        all_sentinel &= result.latency == std::numeric_limits<double>::max();
    std::cout << "all_rejected returned=" << rejected.size()
              << " all_max_double=" << all_sentinel << '\n';
    try {
        (void)rank_configs(problem, hardware, {});
    } catch (const std::runtime_error& e) {
        std::cout << "empty_rank error=" << e.what() << '\n';
    }
    std::cout << "topk_zero_nonempty size="
              << select_topk_configs(problem, hardware, configs, 0).size() << '\n';
    try {
        (void)select_topk_configs(problem, hardware, {}, 0);
    } catch (const std::runtime_error& e) {
        std::cout << "topk_zero_empty error=" << e.what() << '\n';
    }
}
#endif
